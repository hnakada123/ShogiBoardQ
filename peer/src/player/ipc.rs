//! 対局・UI側との IPC（protocol/ipc.md）
//!
//! 4バイトのネットワークバイト順の長さ＋UTF-8 の JSON。外枠（版・世代・知らないメソッド・上限）の違反は
//! 終了コード 2 で終わる。引数の形の違いはエラーの応答（invalid_request）で返す。
//! 入力は `RawValue` で 1 パス・ゼロ DOM 復号し、出力は `Serialize` で 4 バイト長付きバッファへ直接書き出す。

use std::collections::VecDeque;

use sbq_protocol::invite::InviteError;
use sbq_protocol::schema_generated::ipc as schema;
use serde::{Deserialize, Serialize};
use serde_json::value::RawValue;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::sync::mpsc;

pub use super::ipc_types_generated::{
    parse_command, CloseConnectionParams, CloseReason, Command, ConnectInviteParams, ConnectPeerParams,
    ConnectPresenceParams, Direction, ErrorCode, InspectInviteParams, InviteKind, MeetGetParams, MeetPutParams, Method,
    NetworkState, NetworkStatus, Notification, Origin, Reachability, Response, Route, SendFrameParams,
    SetGamePeerParams, StartParams,
};
use crate::limits::PendingBytesGuard;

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

/// 任意の `Serialize` 値を先頭 4 バイト長付きフレームへ 1 パスで直接書き出す（Value DOM 不要）
pub fn frame_serialize<T: Serialize>(value: &T) -> Option<Vec<u8>> {
    let mut out = vec![0u8; 4];
    serde_json::to_writer(&mut out, value).ok()?;
    let body_len = out.len().saturating_sub(4);
    if !(2..=MAX_MESSAGE_BYTES).contains(&body_len) {
        return None;
    }
    let len = u32::try_from(body_len).ok()?;
    out.get_mut(..4)?.copy_from_slice(&len.to_be_bytes());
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

/// 受けた要求の外枠（params を RawValue として借用し、中間 Value DOM を作らない）
#[derive(Deserialize)]
#[serde(deny_unknown_fields, rename_all = "camelCase")]
struct RawEnvelope<'a> {
    protocol_version: u64,
    process_generation: String,
    request_id: String,
    method: &'a str,
    #[serde(borrow)]
    params: &'a RawValue,
}

/// 外枠と引数を 1 パスで検証済みの要求
#[derive(Debug)]
pub struct Request {
    pub generation: String,
    pub request_id: String,
    pub method: Method,
    /// 引数の型検証結果（外枠は正しいため、不正引数は invalid_request 応答として返す）
    pub command: Result<Command, IpcError>,
}

/// 要求の外枠と引数を 1 パスで確かめる。外枠の違反なら Err（呼び出し側は終了コード 2 で終わる）
pub fn parse_request(body: &[u8], expected_generation: Option<&str>) -> Result<Request, String> {
    let raw: RawEnvelope<'_> = serde_json::from_slice(body).map_err(|e| format!("invalid request envelope: {e}"))?;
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
    let method = Method::parse(raw.method).ok_or_else(|| format!("unknown method {}", raw.method))?;
    let raw_params = raw.params.get().trim_start();
    if !raw_params.starts_with('{') {
        return Err("params is not an object".into());
    }
    let command = parse_command(method, raw_params).map_err(|e| IpcError::invalid_request(format!("invalid params: {e}")));
    Ok(Request {
        generation: raw.process_generation,
        request_id: raw.request_id,
        method,
        command,
    })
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

/// 要求の処理の結果（エラーでないとき）
#[derive(Debug)]
pub enum Reply {
    /// 応答をすぐ返す
    Now(Response),
    /// 応答は、主ループの外の処理（鍵の導出・協力ノードとのやり取り）を終えてから返す
    Later,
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

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ResultEnvelope<'a> {
    protocol_version: u64,
    process_generation: &'a str,
    request_id: &'a str,
    result: &'a Response,
}

#[derive(Serialize)]
struct ErrorBody<'a> {
    code: ErrorCode,
    message: &'a str,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ErrorEnvelope<'a> {
    protocol_version: u64,
    process_generation: &'a str,
    request_id: &'a str,
    error: ErrorBody<'a>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct NotificationEnvelope<'a> {
    protocol_version: u64,
    process_generation: &'a str,
    notification: &'static str,
    params: &'a Notification<'a>,
}

/// 標準出力への書き手（プレイヤー通信プロセスの主ループ専用）
pub struct Out {
    generation: String,
    tx: mpsc::Sender<OutMessage>,
    /// 同期ハンドラ内で tx が満杯になった際の退避列（ループ末尾の drain().await で必ず書き出す）
    overflow: VecDeque<OutMessage>,
    /// 満杯・未送出の networkStatus は最新値1件にコアレスする
    pending_status: Option<NetworkStatus>,
    closed: bool,
}

/// IPC エラー文を C++ 側（PeerIpc::parse の印字可能 ASCII かつ 512 文字以内）の契約へ正規化する
pub fn sanitize_error_message(message: &str) -> String {
    const MAX_ERROR_MESSAGE_LEN: usize = 512;
    let mut out = String::with_capacity(message.len().min(MAX_ERROR_MESSAGE_LEN));
    for ch in message.chars() {
        if out.len() >= MAX_ERROR_MESSAGE_LEN {
            break;
        }
        let ascii = if ch.is_ascii() && (0x20u8..=0x7Eu8).contains(&(ch as u8)) {
            ch
        } else {
            ' '
        };
        out.push(ascii);
    }
    if out.is_empty() {
        out.push_str("internal error");
    }
    out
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

    fn send_framed(&mut self, bytes: Option<Vec<u8>>, guard: Option<PendingBytesGuard>) {
        if self.closed {
            return;
        }
        let Some(bytes) = bytes else {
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

    fn encode_notification(&self, notification: &Notification<'_>) -> Option<Vec<u8>> {
        let env = NotificationEnvelope {
            protocol_version: IPC_VERSION,
            process_generation: &self.generation,
            notification: notification.name(),
            params: notification,
        };
        frame_serialize(&env)
    }

    pub fn result(&mut self, request_id: &str, result: Response) {
        let env = ResultEnvelope {
            protocol_version: IPC_VERSION,
            process_generation: &self.generation,
            request_id,
            result: &result,
        };
        let bytes = frame_serialize(&env);
        self.send_framed(bytes, None);
    }

    pub fn error(&mut self, request_id: &str, error: &IpcError) {
        let message = sanitize_error_message(&error.message);
        let env = ErrorEnvelope {
            protocol_version: IPC_VERSION,
            process_generation: &self.generation,
            request_id,
            error: ErrorBody {
                code: error.code,
                message: &message,
            },
        };
        let bytes = frame_serialize(&env);
        self.send_framed(bytes, None);
    }

    pub fn notify(&mut self, notification: Notification<'_>) {
        self.notify_with_guard(notification, None);
    }

    /// 書き出した後に guard の Drop で受信キューの保留量を戻す（frameReceived）
    pub fn notify_with_guard(&mut self, notification: Notification<'_>, guard: Option<PendingBytesGuard>) {
        let bytes = self.encode_notification(&notification);
        self.send_framed(bytes, guard);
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
            let notification = Notification::NetworkStatus(status);
            if let Some(bytes) = self.encode_notification(&notification) {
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
    use serde_json::{json, Value};

    fn req(json_text: &str) -> Vec<u8> {
        json_text.as_bytes().to_vec()
    }

    fn to_value<T: Serialize>(v: &T) -> Value {
        serde_json::to_value(v).unwrap()
    }

    /// 通知の名前とフィールドは ipc.md 4章のとおり（対局・UI側の PeerIpc::readNotification が検査する形）
    #[test]
    fn notifications_have_the_documented_names_and_fields() {
        let closed = Notification::ConnectionClosed {
            connection: 7,
            reason: CloseReason::NoRelayRoute,
        };
        assert_eq!(closed.name(), "connectionClosed");
        assert_eq!(
            to_value(&closed),
            json!({ "connection": "7", "reason": "no_relay_route" })
        );
        let frame = Notification::FrameReceived {
            connection: 3,
            frame: b"ab",
        };
        assert_eq!(frame.name(), "frameReceived");
        assert_eq!(to_value(&frame), json!({ "connection": "3", "frame": "YWI=" }));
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
            to_value(&opened),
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
            to_value(&status),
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
    fn parses_valid_request_in_one_pass() {
        let r = parse_request(
            &req(r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"hello","params":{"uiVersion":"x"}}"#),
            None,
        )
        .unwrap();
        assert_eq!(r.method, Method::Hello);
        assert!(matches!(r.command, Ok(Command::Hello(p)) if p.ui_version == "x"));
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
        assert_eq!(r.command.err().map(|e| e.code), Some(ErrorCode::InvalidRequest));
        let r = parse_request(
            &req(r#"{"protocolVersion":6,"processGeneration":"3","requestId":"1","method":"cancelInvites","params":{"a":1}}"#),
            None,
        )
        .unwrap();
        assert_eq!(r.command.err().map(|e| e.code), Some(ErrorCode::InvalidRequest));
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

    #[test]
    fn error_message_is_sanitized_to_printable_ascii_within_limit() {
        let dirty = format!("bad\n\t日本語{}", "a".repeat(600));
        let clean = sanitize_error_message(&dirty);
        assert!(clean.len() <= 512);
        assert!(clean.bytes().all(|b| (0x20..=0x7E).contains(&b)));
        assert_eq!(sanitize_error_message(""), "internal error");
    }
}
