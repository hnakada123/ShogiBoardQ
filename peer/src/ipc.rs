//! 対局・UI側との IPC（protocol/ipc.md）
//!
//! 4バイトのネットワークバイト順の長さ＋UTF-8 の JSON。外枠（版・世代・知らないメソッド・上限）の違反は
//! 終了コード 2 で終わる。引数の形の違いはエラーの応答（invalid_request）で返す。

use std::collections::VecDeque;

use base64::engine::general_purpose::STANDARD as B64;
use base64::Engine;
use sbq_protocol::invite::InviteError;
use sbq_protocol::schema_generated::ipc as schema;
use serde::de::DeserializeOwned;
use serde::Deserialize;
use serde_json::{json, Value};
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::sync::mpsc;

use crate::game::PendingBytesGuard;

/// 1メッセージの上限（バイト）
pub const MAX_MESSAGE_BYTES: usize = schema::MAX_MESSAGE_BYTES;
/// IPC の版
pub const IPC_VERSION: u64 = schema::VERSION;
/// start の bootstrap（利用者が指定した協力ノード）の上限（ipc.md 3章）
pub const MAX_BOOTSTRAP: usize = schema::MAX_BOOTSTRAP;

/// 読み取りの失敗
#[derive(Debug, PartialEq, Eq)]
pub enum ReadError {
    /// 標準入力の終端（親の終了）
    Eof,
    /// IPC の違反
    Violation(String),
}

/// 長さ付きのメッセージを1つ読む
pub async fn read_message<R: AsyncRead + Unpin>(reader: &mut R) -> Result<Vec<u8>, ReadError> {
    let mut len_buf = [0u8; 4];
    match reader.read_exact(&mut len_buf).await {
        Ok(_) => {}
        Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => return Err(ReadError::Eof),
        Err(e) => return Err(ReadError::Violation(format!("read error: {e}"))),
    }
    let len = usize::try_from(u32::from_be_bytes(len_buf)).map_err(|_| ReadError::Violation("length".into()))?;
    if !(2..=MAX_MESSAGE_BYTES).contains(&len) {
        return Err(ReadError::Violation(format!("message length {len} out of range")));
    }
    let mut body = vec![0u8; len];
    match reader.read_exact(&mut body).await {
        Ok(_) => Ok(body),
        Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => Err(ReadError::Eof),
        Err(e) => Err(ReadError::Violation(format!("read error: {e}"))),
    }
}

/// 長さを前に付けたバイト列（上限を超えれば None）
pub fn frame_message(value: &Value) -> Option<Vec<u8>> {
    let body = serde_json::to_vec(value).ok()?;
    if body.len() > MAX_MESSAGE_BYTES || body.len() < 2 {
        return None;
    }
    let len = u32::try_from(body.len()).ok()?;
    let mut out = Vec::with_capacity(body.len().saturating_add(4));
    out.extend_from_slice(&len.to_be_bytes());
    out.extend_from_slice(&body);
    Some(out)
}

/// 64ビットの整数の10進の文字列を読む
pub fn parse_u64(s: &str) -> Option<u64> {
    if s.is_empty() || s.len() > 20 || !s.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    if s.len() > 1 && s.starts_with('0') {
        return None;
    }
    s.parse().ok()
}

/// 受けた要求の外枠
#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
struct RawRequest {
    protocol_version: u64,
    process_generation: String,
    request_id: String,
    method: String,
    params: Value,
}

/// 外枠を確かめた要求
#[derive(Debug, Clone)]
pub struct Request {
    pub generation: String,
    pub request_id: String,
    pub method: Method,
    pub params: Value,
}

/// 要求のメソッド
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Method {
    Hello,
    Start,
    CreateInvite,
    CancelInvites,
    InspectInvite,
    ConnectInvite,
    SetGamePeer,
    ConnectPeer,
    SendFrame,
    CloseConnection,
    CreatePresence,
    CancelPresence,
    ConnectPresence,
    MeetPut,
    MeetGet,
    Shutdown,
}

impl Method {
    fn parse(name: &str) -> Option<Method> {
        use schema::methods as m;
        Some(match name {
            m::HELLO => Method::Hello,
            m::START => Method::Start,
            m::CREATE_INVITE => Method::CreateInvite,
            m::CANCEL_INVITES => Method::CancelInvites,
            m::INSPECT_INVITE => Method::InspectInvite,
            m::CONNECT_INVITE => Method::ConnectInvite,
            m::SET_GAME_PEER => Method::SetGamePeer,
            m::CONNECT_PEER => Method::ConnectPeer,
            m::SEND_FRAME => Method::SendFrame,
            m::CLOSE_CONNECTION => Method::CloseConnection,
            m::CREATE_PRESENCE => Method::CreatePresence,
            m::CANCEL_PRESENCE => Method::CancelPresence,
            m::CONNECT_PRESENCE => Method::ConnectPresence,
            m::MEET_PUT => Method::MeetPut,
            m::MEET_GET => Method::MeetGet,
            m::SHUTDOWN => Method::Shutdown,
            _ => return None,
        })
    }
}

/// 要求の外枠を確かめる。違反なら理由（呼び出し側は終了コード 2 で終わる）
pub fn parse_request(body: &[u8], expected_generation: Option<&str>) -> Result<Request, String> {
    let raw: RawRequest = serde_json::from_slice(body).map_err(|e| format!("invalid request envelope: {e}"))?;
    if raw.protocol_version != IPC_VERSION {
        return Err(format!("unsupported protocolVersion {}", raw.protocol_version));
    }
    if parse_u64(&raw.process_generation).is_none() {
        return Err("invalid processGeneration".into());
    }
    if let Some(expected) = expected_generation {
        if raw.process_generation != expected {
            return Err("processGeneration mismatch".into());
        }
    }
    if parse_u64(&raw.request_id).is_none() {
        return Err("invalid requestId".into());
    }
    let method = Method::parse(&raw.method).ok_or_else(|| format!("unknown method {}", raw.method))?;
    if !raw.params.is_object() {
        return Err("params is not an object".into());
    }
    Ok(Request {
        generation: raw.process_generation,
        request_id: raw.request_id,
        method,
        params: raw.params,
    })
}

/// 引数を型に読む（知らないフィールドは拒否する型を使う）。形が違えば invalid_request
pub fn params<T: DeserializeOwned>(request: &Request) -> Result<T, IpcError> {
    serde_json::from_value(request.params.clone())
        .map_err(|e| IpcError::invalid_request(format!("invalid params: {e}")))
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Empty {}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct HelloParams {
    #[allow(dead_code)]
    pub ui_version: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct StartParams {
    pub network_name: String,
    pub bootstrap: Vec<String>,
    pub relay_only: bool,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct InviteParams {
    pub invite: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct ConnectInviteParams {
    pub invite: String,
    pub allow_private: bool,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct PeerIdParams {
    pub peer_id: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct SendFrameParams {
    pub connection: String,
    pub frame: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct ConnectionParams {
    pub connection: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct ConnectPresenceParams {
    /// createPresence が返した在席の知らせ（base64。相手が協力ノードから引き取って復号したもの）
    pub presence: String,
    pub allow_private: bool,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct MeetPutParams {
    /// 番号（16進 64 文字）
    pub slot: String,
    /// 預けるもの（base64）
    pub blob: String,
    pub ttl_seconds: u64,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
pub struct MeetGetParams {
    pub slot: String,
}

// ---------------------------------------------------------------- 通知（ipc.md 4章）

/// 語の値（ipc.md の語はこの enum の as_str だけが決める）
macro_rules! words {
    ($(#[$doc:meta])* $name:ident { $($variant:ident => $word:expr),+ $(,)? }) => {
        $(#[$doc])*
        #[derive(Clone, Copy, Debug, PartialEq, Eq)]
        pub enum $name {
            $($variant),+
        }

        impl $name {
            pub fn as_str(self) -> &'static str {
                match self {
                    $($name::$variant => $word),+
                }
            }
        }
    };
}

words! {
    /// 対局ストリームの経路
    Route { Direct => schema::routes::DIRECT, Relay => schema::routes::RELAY }
}

words! {
    /// 接続を開いた向き
    Direction { Inbound => schema::directions::INBOUND, Outbound => schema::directions::OUTBOUND }
}

words! {
    /// 接続の由来（招待か、友だちの申し込み（在席の知らせのトークン）か、対局の相手のつなぎ直しか）
    Origin { Invite => schema::origins::INVITE, Friend => schema::origins::FRIEND, Game => schema::origins::GAME }
}

words! {
    /// 接続が閉じた理由
    CloseReason {
        Closed => schema::close_reasons::CLOSED,
        Reset => schema::close_reasons::RESET,
        Timeout => schema::close_reasons::TIMEOUT,
        Unreachable => schema::close_reasons::UNREACHABLE,
        NoRelayRoute => schema::close_reasons::NO_RELAY_ROUTE,
        InvalidFrame => schema::close_reasons::INVALID_FRAME,
        RateLimited => schema::close_reasons::RATE_LIMITED,
        Limit => schema::close_reasons::LIMIT,
        Refused => schema::close_reasons::REFUSED,
    }
}

words! {
    /// ネットワークの状態
    NetworkState {
        Connecting => schema::network_states::CONNECTING,
        Online => schema::network_states::ONLINE,
        Offline => schema::network_states::OFFLINE,
    }
}

words! {
    /// インターネットから届くか（AutoNAT）
    Reachability {
        Unknown => schema::reachabilities::UNKNOWN,
        Public => schema::reachabilities::PUBLIC,
        Private => schema::reachabilities::PRIVATE,
    }
}

words! {
    /// 招待の種類（inspectInvite の応答の kind）
    InviteKind {
        Invite => schema::invite_kinds::INVITE,
        LanCode => schema::invite_kinds::LAN_CODE,
        NodeCode => schema::invite_kinds::NODE_CODE,
    }
}

words! {
    /// エラーの応答の code（ipc.md 2章の表）
    ErrorCode {
        InvalidRequest => schema::error_codes::INVALID_REQUEST,
        InvalidState => schema::error_codes::INVALID_STATE,
        NetworkNotAllowed => schema::error_codes::NETWORK_NOT_ALLOWED,
        BuildExpired => schema::error_codes::BUILD_EXPIRED,
        InviteInvalid => schema::error_codes::INVITE_INVALID,
        InviteExpired => schema::error_codes::INVITE_EXPIRED,
        InviteWrongNetwork => schema::error_codes::INVITE_WRONG_NETWORK,
        InviteOwn => schema::error_codes::INVITE_OWN,
        InviteNotFound => schema::error_codes::INVITE_NOT_FOUND,
        InviteNoNode => schema::error_codes::INVITE_NO_NODE,
        UnknownConnection => schema::error_codes::UNKNOWN_CONNECTION,
        InvalidFrame => schema::error_codes::INVALID_FRAME,
        RateLimited => schema::error_codes::RATE_LIMITED,
        Limit => schema::error_codes::LIMIT,
        Internal => schema::error_codes::INTERNAL,
    }
}

/// エラーの応答（code は対局・UI側が見分ける語、message は記録に残す文）
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct IpcError {
    pub code: ErrorCode,
    pub message: String,
}

impl IpcError {
    pub fn new(code: ErrorCode, message: impl Into<String>) -> IpcError {
        IpcError {
            code,
            message: message.into(),
        }
    }

    /// 引数の形が違う
    pub fn invalid_request(message: impl Into<String>) -> IpcError {
        IpcError::new(ErrorCode::InvalidRequest, message)
    }
}

impl From<InviteError> for IpcError {
    fn from(e: InviteError) -> IpcError {
        let code = match e {
            InviteError::Invalid => ErrorCode::InviteInvalid,
            InviteError::Expired => ErrorCode::InviteExpired,
            InviteError::WrongNetwork => ErrorCode::InviteWrongNetwork,
            InviteError::Own => ErrorCode::InviteOwn,
        };
        IpcError::new(code, e.to_string())
    }
}

/// 要求の成功応答（フィールド名と JSON 化はここだけ）
#[derive(Clone, Debug)]
pub enum Response {
    Empty,
    Hello {
        peer_version: &'static str,
        ipc_version: u64,
        sandbox: Value,
    },
    Start {
        peer_id: String,
        peer_id_bytes: Vec<u8>,
        network_id: [u8; 32],
        profile: &'static str,
    },
    InviteCreated {
        invite: String,
        code: String,
        expires_at: u64,
        address_count: usize,
    },
    InviteInspected {
        kind: InviteKind,
        peer_id: String,
        expires_at: u64,
        address_count: usize,
        usable_address_count: usize,
        private_addresses: Vec<String>,
    },
    Connection(u64),
    PresenceCreated {
        presence: Vec<u8>,
        id: u64,
        expires_at: u64,
        address_count: usize,
    },
    MeetStored {
        stored: usize,
    },
    MeetBlobs {
        blobs: Vec<Vec<u8>>,
    },
}

impl Response {
    pub fn to_json(&self) -> Value {
        match self {
            Response::Empty => json!({}),
            Response::Hello {
                peer_version,
                ipc_version,
                sandbox,
            } => json!({
                "peerVersion": peer_version,
                "ipcVersion": ipc_version,
                "sandbox": sandbox,
            }),
            Response::Start {
                peer_id,
                peer_id_bytes,
                network_id,
                profile,
            } => json!({
                "peerId": peer_id,
                "peerIdBytes": B64.encode(peer_id_bytes),
                "networkId": sbq_protocol::hash::hex(network_id),
                "profile": profile,
            }),
            Response::InviteCreated {
                invite,
                code,
                expires_at,
                address_count,
            } => json!({
                "invite": invite,
                "code": code,
                "expiresAt": expires_at.to_string(),
                "addressCount": address_count,
            }),
            Response::InviteInspected {
                kind,
                peer_id,
                expires_at,
                address_count,
                usable_address_count,
                private_addresses,
            } => json!({
                "kind": kind.as_str(),
                "peerId": peer_id,
                "expiresAt": expires_at.to_string(),
                "addressCount": address_count,
                "usableAddressCount": usable_address_count,
                "privateAddresses": private_addresses,
            }),
            Response::Connection(conn) => json!({ "connection": conn.to_string() }),
            Response::PresenceCreated {
                presence,
                id,
                expires_at,
                address_count,
            } => json!({
                "presence": B64.encode(presence),
                "id": id.to_string(),
                "expiresAt": expires_at.to_string(),
                "addressCount": address_count,
            }),
            Response::MeetStored { stored } => json!({ "stored": stored }),
            Response::MeetBlobs { blobs } => {
                let encoded: Vec<String> = blobs.iter().map(|b| B64.encode(b)).collect();
                json!({ "blobs": encoded })
            }
        }
    }
}

/// 要求の処理の結果（エラーでないとき）
#[derive(Debug)]
pub enum Reply {
    /// 応答をすぐ返す
    Now(Response),
    /// 応答は、主ループの外の処理（鍵の導出・協力ノードとのやり取り）を終えてから返す
    Later,
}

/// networkStatus の中身（変わったときにだけ知らせるので比べられる）
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct NetworkStatus {
    pub state: NetworkState,
    pub connected_peers: usize,
    pub reachability: Reachability,
    pub relay_reservations: usize,
    /// つながっている、待ち合わせに対応した協力ノードの数（0 なら、協力ノードを使う合言葉と友だち一覧は使えない）
    pub meet_nodes: usize,
}

/// 通知（名前とフィールドの名前はここだけ）
pub enum Notification<'a> {
    NetworkStatus(NetworkStatus),
    ConnectionOpened {
        connection: u64,
        peer_id: &'a str,
        peer_id_bytes: &'a [u8],
        route: Route,
        direction: Direction,
        origin: Origin,
        /// 友だちの申し込みで使われた在席の知らせの番号（createPresence の id。ほかは 0）
        presence: u64,
    },
    ConnectionRoute {
        connection: u64,
        route: Route,
    },
    FrameReceived {
        connection: u64,
        frame: &'a [u8],
    },
    ConnectionClosed {
        connection: u64,
        reason: CloseReason,
    },
}

impl Notification<'_> {
    fn name(&self) -> &'static str {
        use schema::notifications as n;
        match self {
            Notification::NetworkStatus(_) => n::NETWORK_STATUS,
            Notification::ConnectionOpened { .. } => n::CONNECTION_OPENED,
            Notification::ConnectionRoute { .. } => n::CONNECTION_ROUTE,
            Notification::FrameReceived { .. } => n::FRAME_RECEIVED,
            Notification::ConnectionClosed { .. } => n::CONNECTION_CLOSED,
        }
    }

    fn params(&self) -> Value {
        match self {
            Notification::NetworkStatus(s) => json!({
                "state": s.state.as_str(),
                "connectedPeers": s.connected_peers,
                "reachability": s.reachability.as_str(),
                "relayReservations": s.relay_reservations,
                "meetNodes": s.meet_nodes,
            }),
            Notification::ConnectionOpened {
                connection,
                peer_id,
                peer_id_bytes,
                route,
                direction,
                origin,
                presence,
            } => json!({
                "connection": connection.to_string(),
                "peerId": peer_id,
                "peerIdBytes": B64.encode(peer_id_bytes),
                "route": route.as_str(),
                "direction": direction.as_str(),
                "origin": origin.as_str(),
                "presence": presence.to_string(),
            }),
            Notification::ConnectionRoute { connection, route } => {
                json!({ "connection": connection.to_string(), "route": route.as_str() })
            }
            Notification::FrameReceived { connection, frame } => {
                json!({ "connection": connection.to_string(), "frame": B64.encode(frame) })
            }
            Notification::ConnectionClosed { connection, reason } => {
                json!({ "connection": connection.to_string(), "reason": reason.as_str() })
            }
        }
    }
}

/// 標準入力読み取りタスクから主ループへ送る出来事（タスク内で std::process::exit しない）
#[derive(Debug)]
pub enum StdinEvent {
    Request(Request),
    /// 標準入力の終端（それ以前に受信した全 Request が順序通りに処理された後に届く）
    Eof,
    /// IPC 外枠違反（終了コード 2）
    Violation,
}

/// 標準出力キューの容量
pub const OUT_CHANNEL_CAPACITY: usize = 256;
/// frameReceived 受信前に空けておく制御応答用の余裕枠
const OUT_CONTROL_RESERVE: usize = 32;

/// 標準出力へ書くメッセージ（Drop で受信保留バイト数を自動解放する）
pub struct OutMessage {
    pub bytes: Vec<u8>,
    pub _guard: Option<PendingBytesGuard>,
}

/// 標準出力への書き手（プレイヤー通信プロセスの主ループ専用。Out::discard() を持たない）
pub struct Out {
    generation: String,
    tx: mpsc::Sender<OutMessage>,
    /// 同期ハンドラ内で tx が満杯になった際の退避列（ループ末尾の drain().await で必ず書き出す）
    overflow: VecDeque<OutMessage>,
    /// 満杯・未送出の networkStatus は最新値1件にコアレスする
    pending_status: Option<NetworkStatus>,
    closed: bool,
}

impl Out {
    pub fn new(tx: mpsc::Sender<OutMessage>) -> Out {
        Out {
            generation: "0".to_owned(),
            tx,
            overflow: VecDeque::new(),
            pending_status: None,
            closed: false,
        }
    }

    pub fn set_generation(&mut self, generation: &str) {
        self.generation = generation.to_owned();
    }

    /// 出力側が閉じられた（標準出力の書き込み先が消えた）
    pub fn is_closed(&self) -> bool {
        self.closed
    }

    /// 受信フレームを受け入れてよい余裕があるか（バックプレッシャー用）
    pub fn has_frame_capacity(&self) -> bool {
        !self.closed && self.overflow.is_empty() && self.tx.capacity() > OUT_CONTROL_RESERVE
    }

    fn send_value(&mut self, value: &Value, guard: Option<PendingBytesGuard>) {
        if self.closed {
            return;
        }
        let Some(bytes) = frame_message(value) else {
            // guard はここで Drop され pending が自動減算される
            eprintln!("shogiboardq-peer: dropped an oversized IPC message");
            return;
        };
        let msg = OutMessage { bytes, _guard: guard };
        if !self.overflow.is_empty() {
            self.overflow.push_back(msg);
            return;
        }
        match self.tx.try_send(msg) {
            Ok(()) => {}
            Err(mpsc::error::TrySendError::Full(msg)) => self.overflow.push_back(msg),
            Err(mpsc::error::TrySendError::Closed(_)) => self.closed = true,
        }
    }

    pub fn result(&mut self, request_id: &str, result: Response) {
        let v = json!({
            "protocolVersion": IPC_VERSION,
            "processGeneration": &self.generation,
            "requestId": request_id,
            "result": result.to_json(),
        });
        self.send_value(&v, None);
    }

    pub fn error(&mut self, request_id: &str, error: &IpcError) {
        let v = json!({
            "protocolVersion": IPC_VERSION,
            "processGeneration": &self.generation,
            "requestId": request_id,
            "error": { "code": error.code.as_str(), "message": error.message },
        });
        self.send_value(&v, None);
    }

    pub fn notify(&mut self, notification: Notification<'_>) {
        self.notify_with_guard(notification, None);
    }

    /// 書き出した後に guard の Drop で受信キューの保留量を戻す（frameReceived）
    pub fn notify_with_guard(&mut self, notification: Notification<'_>, guard: Option<PendingBytesGuard>) {
        let v = json!({
            "protocolVersion": IPC_VERSION,
            "processGeneration": &self.generation,
            "notification": notification.name(),
            "params": notification.params(),
        });
        self.send_value(&v, guard);
    }

    /// networkStatus は高負荷時に最新1件へコアレスする
    pub fn notify_status(&mut self, status: NetworkStatus) {
        if self.closed {
            return;
        }
        if !self.overflow.is_empty() || self.tx.capacity() == 0 {
            self.pending_status = Some(status);
            return;
        }
        self.pending_status = None;
        self.notify(Notification::NetworkStatus(status));
    }

    /// 退避中のメッセージとコアレスされた networkStatus を bounded チャンネルへ流し切る。
    /// 出力側が閉じていれば false を返す
    pub async fn drain(&mut self) -> bool {
        while let Some(msg) = self.overflow.pop_front() {
            if self.tx.send(msg).await.is_err() {
                self.overflow.clear();
                self.pending_status = None;
                self.closed = true;
                return false;
            }
        }
        if let Some(status) = self.pending_status.take() {
            let v = json!({
                "protocolVersion": IPC_VERSION,
                "processGeneration": &self.generation,
                "notification": Notification::NetworkStatus(status).name(),
                "params": Notification::NetworkStatus(status).params(),
            });
            if let Some(bytes) = frame_message(&v) {
                if self.tx.send(OutMessage { bytes, _guard: None }).await.is_err() {
                    self.closed = true;
                    return false;
                }
            }
        }
        !self.closed
    }
}

/// 標準出力へ書き続けるタスク（書き込み失敗時は panic/exit せず終了し、主ループへチャンネル閉鎖で伝える）
pub async fn writer_task<W: AsyncWrite + Unpin>(mut writer: W, mut rx: mpsc::Receiver<OutMessage>) {
    while let Some(msg) = rx.recv().await {
        let ok = writer.write_all(&msg.bytes).await.is_ok() && writer.flush().await.is_ok();
        drop(msg);
        if !ok {
            return;
        }
    }
}

#[cfg(test)]
#[allow(clippy::unwrap_used, clippy::indexing_slicing)]
mod tests {
    use super::*;

    fn req(json: &str) -> Vec<u8> {
        json.as_bytes().to_vec()
    }

    /// 通知の名前とフィールドは ipc.md 4章のとおり（対局・UI側の PeerIpc::checkNotification が検査する形）
    #[test]
    fn notifications_have_the_documented_names_and_fields() {
        let closed = Notification::ConnectionClosed {
            connection: 7,
            reason: CloseReason::NoRelayRoute,
        };
        assert_eq!(closed.name(), "connectionClosed");
        assert_eq!(
            closed.params(),
            json!({ "connection": "7", "reason": "no_relay_route" })
        );
        let frame = Notification::FrameReceived {
            connection: 3,
            frame: b"ab",
        };
        assert_eq!(frame.name(), "frameReceived");
        assert_eq!(frame.params(), json!({ "connection": "3", "frame": "YWI=" }));
        let opened = Notification::ConnectionOpened {
            connection: 5,
            peer_id: "12D3KooWabc",
            peer_id_bytes: &[0, 1, 2],
            route: Route::Relay,
            direction: Direction::Inbound,
            origin: Origin::Friend,
            presence: 7,
        };
        assert_eq!(
            opened.params(),
            json!({ "connection": "5", "peerId": "12D3KooWabc", "peerIdBytes": "AAEC", "route": "relay",
                    "direction": "inbound", "origin": "friend", "presence": "7" })
        );
        let status = Notification::NetworkStatus(NetworkStatus {
            state: NetworkState::Online,
            connected_peers: 2,
            reachability: Reachability::Private,
            relay_reservations: 1,
            meet_nodes: 1,
        });
        assert_eq!(status.name(), "networkStatus");
        assert_eq!(
            status.params(),
            json!({ "state": "online", "connectedPeers": 2, "reachability": "private", "relayReservations": 1,
                    "meetNodes": 1 })
        );
        let reasons: Vec<&str> = [
            CloseReason::Closed,
            CloseReason::Reset,
            CloseReason::Timeout,
            CloseReason::Unreachable,
            CloseReason::NoRelayRoute,
            CloseReason::InvalidFrame,
            CloseReason::RateLimited,
            CloseReason::Limit,
            CloseReason::Refused,
        ]
        .iter()
        .map(|r| r.as_str())
        .collect();
        assert_eq!(
            reasons,
            [
                "closed",
                "reset",
                "timeout",
                "unreachable",
                "no_relay_route",
                "invalid_frame",
                "rate_limited",
                "limit",
                "refused"
            ]
        );
    }

    /// エラーの code の語は ipc.md 2章の表のとおり（対局・UI側と結合試験は、この語で見分ける）
    #[test]
    fn error_codes_have_the_documented_words() {
        let words: Vec<&str> = [
            ErrorCode::InvalidRequest,
            ErrorCode::InvalidState,
            ErrorCode::NetworkNotAllowed,
            ErrorCode::BuildExpired,
            ErrorCode::InviteInvalid,
            ErrorCode::InviteExpired,
            ErrorCode::InviteWrongNetwork,
            ErrorCode::InviteOwn,
            ErrorCode::InviteNotFound,
            ErrorCode::InviteNoNode,
            ErrorCode::UnknownConnection,
            ErrorCode::InvalidFrame,
            ErrorCode::RateLimited,
            ErrorCode::Limit,
            ErrorCode::Internal,
        ]
        .iter()
        .map(|c| c.as_str())
        .collect();
        assert_eq!(
            words,
            [
                "invalid_request",
                "invalid_state",
                "network_not_allowed",
                "build_expired",
                "invite_invalid",
                "invite_expired",
                "invite_wrong_network",
                "invite_own",
                "invite_not_found",
                "invite_no_node",
                "unknown_connection",
                "invalid_frame",
                "rate_limited",
                "limit",
                "internal"
            ]
        );
        // 招待の誤りは、種類ごとの語になる。文は招待の誤りの文のまま
        for (invite, code) in [
            (InviteError::Invalid, ErrorCode::InviteInvalid),
            (InviteError::Expired, ErrorCode::InviteExpired),
            (InviteError::WrongNetwork, ErrorCode::InviteWrongNetwork),
            (InviteError::Own, ErrorCode::InviteOwn),
        ] {
            let error = IpcError::from(invite);
            assert_eq!((error.code, error.message), (code, invite.to_string()));
        }
    }

    #[test]
    fn parses_valid_request() {
        let r = parse_request(
            &req(r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"hello","params":{"uiVersion":"x"}}"#),
            None,
        )
        .unwrap();
        assert_eq!(r.method, Method::Hello);
        let p: HelloParams = params(&r).unwrap();
        assert_eq!(p.ui_version, "x");
    }

    #[test]
    fn rejects_envelope_violations() {
        for bad in [
            r#"{"protocolVersion":5,"processGeneration":"3","requestId":"1","method":"hello","params":{}}"#,
            r#"{"protocolVersion":4,"processGeneration":"3","requestId":"1","method":"hello","params":{}}"#,
            r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"evil","params":{}}"#,
            r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"hello","params":{},"extra":1}"#,
            r#"{"protocolVersion":6,"processGeneration":"03","requestId":"1","method":"hello","params":{}}"#,
            r#"{"protocolVersion":6,"processGeneration":"3","requestId":"x","method":"hello","params":{}}"#,
            r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"hello","params":[]}"#,
            r#"{"protocolVersion":6,"processGeneration":3,"requestId":"1","method":"hello","params":{}}"#,
            r#"[]"#,
            r#"not json"#,
        ] {
            assert!(parse_request(&req(bad), None).is_err(), "{bad}");
        }
        assert!(parse_request(
            &req(r#"{"protocolVersion":6,"processGeneration":"4","requestId":"1","method":"hello","params":{}}"#),
            Some("3")
        )
        .is_err());
    }

    #[test]
    fn rejects_unknown_params() {
        let r = parse_request(
            &req(r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"hello","params":{"uiVersion":"x","x":1}}"#),
            None,
        )
        .unwrap();
        assert_eq!(
            params::<HelloParams>(&r).err().map(|e| e.code),
            Some(ErrorCode::InvalidRequest)
        );
        let r = parse_request(
            &req(r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"cancelInvites","params":{"a":1}}"#),
            None,
        )
        .unwrap();
        assert!(params::<Empty>(&r).is_err());
    }

    #[tokio::test]
    async fn rejects_oversized_messages() {
        let mut data: &[u8] = &[0, 2, 0, 1];
        assert!(matches!(read_message(&mut data).await, Err(ReadError::Violation(_))));
        let mut data: &[u8] = &[0, 0, 0, 1, b'x'];
        assert!(matches!(read_message(&mut data).await, Err(ReadError::Violation(_))));
        let mut data: &[u8] = &[];
        assert_eq!(read_message(&mut data).await, Err(ReadError::Eof));
        let mut data: &[u8] = &[0, 0, 0, 2, b'{', b'}'];
        assert_eq!(read_message(&mut data).await.unwrap(), b"{}".to_vec());
    }

    #[test]
    fn u64_strings() {
        assert_eq!(parse_u64("0"), Some(0));
        assert_eq!(parse_u64("18446744073709551615"), Some(u64::MAX));
        assert_eq!(parse_u64("18446744073709551616"), None);
        assert_eq!(parse_u64("01"), None);
        assert_eq!(parse_u64("-1"), None);
        assert_eq!(parse_u64(""), None);
    }
}
