//! IPC の要求の処理（protocol/ipc.md 3章）

use std::time::Instant;

use base64::engine::general_purpose::STANDARD as B64;
use base64::Engine;
use libp2p::{Multiaddr, PeerId};
use rand::RngCore;
use sbq_protocol::code::Code;
use sbq_protocol::frame;
use sbq_protocol::invite::{self, Invite, InviteError};
use sbq_protocol::meet::{MeetCode, Request as MeetRequest};
use sbq_protocol::network::Profile;

use super::codes;
use super::conns::{NotOpen, Outbound};
use super::internal::{Internal, ReadyInvite};
use super::meets::{no_node, Purpose};
use super::presences::PRESENCE_LIFETIME_SECS;
use super::{unix_now, PlayerRuntime};
use crate::addr::{self, AddrPolicy};
use crate::ipc::{self, ErrorCode, InviteKind, IpcError, Method, Reply, Request, Response};

/// 要求の処理
type Handler = fn(&mut PlayerRuntime, &Request) -> Result<Reply, IpcError>;

/// メソッドごとの処理（hello・start は、始めた後には受け付けない）
fn handler(method: Method) -> Handler {
    match method {
        Method::Hello | Method::Start => PlayerRuntime::already_started,
        Method::CreateInvite => PlayerRuntime::create_invite,
        Method::CancelInvites => PlayerRuntime::cancel_invites,
        Method::InspectInvite => PlayerRuntime::inspect_invite,
        Method::ConnectInvite => PlayerRuntime::connect_invite,
        Method::SetGamePeer => PlayerRuntime::set_game_peer,
        Method::ConnectPeer => PlayerRuntime::connect_peer,
        Method::SendFrame => PlayerRuntime::send_frame,
        Method::CloseConnection => PlayerRuntime::close_connection,
        Method::CreatePresence => PlayerRuntime::create_presence,
        Method::CancelPresence => PlayerRuntime::cancel_presence,
        Method::ConnectPresence => PlayerRuntime::connect_presence,
        Method::MeetPut => PlayerRuntime::meet_put,
        Method::MeetGet => PlayerRuntime::meet_get,
        Method::Shutdown => PlayerRuntime::shutdown,
    }
}

/// 引数のない要求の引数を確かめる
fn empty(request: &Request) -> Result<(), IpcError> {
    ipc::params::<ipc::Empty>(request).map(|_| ())
}

/// 接続の番号
fn connection(conn: u64) -> Reply {
    Reply::Now(Response::Connection(conn))
}

/// 招待の要求（inspectInvite・connectInvite）の文字列を読んだもの
enum Target {
    Invite {
        inv: Invite,
        peer: PeerId,
        addrs: Vec<Multiaddr>,
    },
    Code { code: Code, addrs: Vec<Multiaddr> },
    Meet { code: MeetCode },
}

/// 要求の引数の PeerId を表記から読む（Ed25519 の identity multihash に限る）
fn parse_peer_id(text: &str) -> Option<PeerId> {
    let peer: PeerId = text.parse().ok()?;
    if sbq_protocol::peerid::is_ed25519(&peer.to_bytes()) {
        Some(peer)
    } else {
        None
    }
}

/// 要求の引数の番号（16進 64 文字）を読む
fn parse_slot(text: &str) -> Result<[u8; 32], IpcError> {
    sbq_protocol::hash::from_hex(text)
        .and_then(|bytes| <[u8; 32]>::try_from(bytes).ok())
        .ok_or_else(|| IpcError::invalid_request("invalid slot"))
}

fn parse_conn(text: &str) -> Result<u64, IpcError> {
    ipc::parse_u64(text).ok_or_else(|| IpcError::invalid_request("invalid connection"))
}

/// IPC の privateAddresses に載せて安全な印字可能 ASCII・長さ上限内か（C++ 側 readInspectedInvite と整合）
fn is_safe_ipc_addr_text(text: &str) -> bool {
    !text.is_empty() && text.len() <= 256 && text.bytes().all(|b| (0x20..=0x7e).contains(&b))
}

fn format_inspect_result(
    profile: Profile,
    policy: &AddrPolicy,
    kind: InviteKind,
    peer_id: &str,
    expires_at: u64,
    addrs: &[Multiaddr],
) -> Response {
    let target_peer = parse_peer_id(peer_id);
    let usable = addrs
        .iter()
        .filter(|a| policy.usable_for(target_peer, a))
        .count();
    let private: Vec<String> = if profile == Profile::Internet && !policy.relay_only() {
        addrs
            .iter()
            .filter(|a| AddrPolicy::is_private(a))
            .map(ToString::to_string)
            .filter(|text| is_safe_ipc_addr_text(text))
            .collect()
    } else {
        Vec::new()
    };
    Response::InviteInspected {
        kind,
        peer_id: peer_id.to_owned(),
        expires_at,
        address_count: addrs.len(),
        usable_address_count: usable,
        private_addresses: private,
    }
}

impl PlayerRuntime {
    pub(super) fn on_request(&mut self, request: Request) {
        match handler(request.method)(self, &request) {
            Ok(Reply::Now(value)) => self.out.result(&request.request_id, value),
            Ok(Reply::Later) => {}
            Err(e) => self.out.error(&request.request_id, &e),
        }
    }

    fn already_started(&mut self, _request: &Request) -> Result<Reply, IpcError> {
        Err(IpcError::new(ErrorCode::InvalidState, "already started"))
    }

    fn invite_addrs(&self) -> Vec<Vec<u8>> {
        let mut candidates: Vec<Multiaddr> = Vec::new();
        match self.core.spec().profile {
            Profile::Local => {
                candidates.extend(codes::lan_invite_addrs(self.core.listen_addrs(), &codes::idle_addrs()))
            }
            Profile::Internet => {
                candidates.extend(self.swarm.external_addresses().cloned());
                candidates.extend(self.core.listen_addrs().iter().filter(|a| addr::is_circuit(a)).cloned());
            }
        }
        self.core.policy().invite_addrs(candidates)
    }

    /// すべての招待を無効にする（鍵を作っている途中の招待も足さない）
    pub(super) fn invalidate_invites(&mut self) {
        self.invites.clear();
        self.invite_epoch = self.invite_epoch.wrapping_add(1);
        self.release_meets();
    }

    fn cancel_invites(&mut self, request: &Request) -> Result<Reply, IpcError> {
        empty(request)?;
        self.invalidate_invites();
        Ok(Reply::Now(Response::Empty))
    }

    fn create_invite(&mut self, request: &Request) -> Result<Reply, IpcError> {
        empty(request)?;
        let mut token = [0u8; 32];
        rand::rngs::OsRng.fill_bytes(&mut token);
        let expires_at = unix_now().saturating_add(invite::MAX_LIFETIME_SECS);
        let addrs = self.invite_addrs();
        let address_count = addrs.len();
        let inv = Invite {
            network_id: self.core.network_id(),
            peer_id: self.core.local_peer().to_bytes(),
            addrs,
            token,
            expires_at,
        };
        let text = inv
            .encode()
            .ok_or_else(|| IpcError::new(ErrorCode::Internal, "could not encode the invite"))?;
        let mut ready = ReadyInvite {
            request_id: request.request_id.clone(),
            epoch: self.invite_epoch,
            invite: text,
            token,
            expires_at,
            address_count,
            code: String::new(),
            code_key: None,
            meet_slot: None,
        };
        let Some(code) = self.code_for_invite() else {
            return match inv.to_body() {
                Some(body) if address_count > 0 && self.can_meet() => {
                    self.start_meet_invite(ready, body);
                    Ok(Reply::Later)
                }
                _ => self.finish_invite(ready).map(Reply::Now),
            };
        };
        // Argon2id 鍵導出は同時実行数を Semaphore で制限しつつ blocking プールで行う
        let internal = self.internal.clone();
        let network_id = self.core.network_id();
        let kdf_limit = self.kdf_limit.clone();
        self.tasks.spawn(async move {
            let Ok(_permit) = kdf_limit.acquire_owned().await else {
                return;
            };
            let derived = tokio::task::spawn_blocking(move || code.encode().zip(code.derive_key(&network_id)))
                .await
                .ok()
                .flatten();
            if let Some((text, key)) = derived {
                ready.code = text;
                ready.code_key = Some(key);
            }
            let _ = internal.send(Internal::InviteReady(ready)).await;
        });
        Ok(Reply::Later)
    }

    fn finish_invite(&mut self, mut ready: ReadyInvite) -> Result<Response, IpcError> {
        if ready.epoch != self.invite_epoch {
            self.delete_meets(ready.meet_slot.into_iter().collect());
            return Err(IpcError::new(ErrorCode::InvalidState, "invites were cancelled"));
        }
        self.invites
            .add(ready.token, ready.code_key, ready.meet_slot, ready.expires_at);
        self.release_meets();
        Ok(Response::InviteCreated {
            invite: std::mem::take(&mut ready.invite),
            code: std::mem::take(&mut ready.code),
            expires_at: ready.expires_at,
            address_count: ready.address_count,
        })
    }

    pub(super) fn on_invite_ready(&mut self, ready: ReadyInvite) {
        let request_id = ready.request_id.clone();
        match self.finish_invite(ready) {
            Ok(value) => self.out.result(&request_id, value),
            Err(e) => self.out.error(&request_id, &e),
        }
    }

    fn check_invite(&self, inv: Invite) -> Result<(Invite, PeerId, Vec<Multiaddr>), IpcError> {
        inv.check(unix_now(), &self.core.network_id(), &self.core.local_peer().to_bytes())?;
        let peer = PeerId::from_bytes(&inv.peer_id).map_err(|_| IpcError::from(InviteError::Invalid))?;
        let mut addrs = Vec::new();
        for bytes in &inv.addrs {
            let a = Multiaddr::try_from(bytes.clone()).map_err(|_| IpcError::from(InviteError::Invalid))?;
            let normalized = addr::without_peer_id(&a);
            if addr::has_known_shape(&normalized) {
                addrs.push(normalized);
            }
        }
        Ok((inv, peer, addrs))
    }

    fn read_invite(&self, text: &str) -> Result<Target, IpcError> {
        let inv = Invite::decode(text)?;
        let (inv, peer, addrs) = self.check_invite(inv)?;
        Ok(Target::Invite { inv, peer, addrs })
    }

    pub(super) fn read_invite_body(&self, body: &[u8]) -> Result<(Invite, PeerId, Vec<Multiaddr>), IpcError> {
        let inv = Invite::from_body(body)?;
        self.check_invite(inv)
    }

    fn read_code(&self, text: &str) -> Result<Target, IpcError> {
        let code = Code::decode(text).ok_or(InviteError::Invalid)?;
        if self.core.spec().profile != Profile::Local {
            return Err(InviteError::WrongNetwork.into());
        }
        let addrs = self.code_addrs(&code);
        if addrs.is_empty() {
            return Err(InviteError::Own.into());
        }
        Ok(Target::Code { code, addrs })
    }

    fn read_target(&self, text: &str) -> Result<Target, IpcError> {
        if text.trim_start().starts_with(invite::PREFIX) {
            self.read_invite(text)
        } else if let Some(code) = MeetCode::decode(text) {
            Ok(Target::Meet { code })
        } else {
            self.read_code(text)
        }
    }

    fn inspect_invite(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::InviteParams = ipc::params(request)?;
        let (kind, peer_id, expires_at, addrs) = match self.read_target(&p.invite)? {
            Target::Invite { inv, peer, addrs } => (InviteKind::Invite, peer.to_base58(), inv.expires_at, addrs),
            Target::Code { addrs, .. } => (InviteKind::LanCode, String::new(), 0, addrs),
            Target::Meet { code } => match self.cached_meet(&code) {
                Some(f) => (InviteKind::NodeCode, f.peer.to_base58(), f.inv.expires_at, f.addrs.clone()),
                None => {
                    let purpose = Purpose::Inspect {
                        request_id: request.request_id.clone(),
                    };
                    self.start_meet_fetch(code, purpose)?;
                    return Ok(Reply::Later);
                }
            },
        };
        Ok(Reply::Now(self.inspect_result(kind, &peer_id, expires_at, &addrs)))
    }

    pub(super) fn inspect_result(
        &self,
        kind: InviteKind,
        peer_id: &str,
        expires_at: u64,
        addrs: &[Multiaddr],
    ) -> Response {
        format_inspect_result(
            self.core.spec().profile,
            self.core.policy(),
            kind,
            peer_id,
            expires_at,
            addrs,
        )
    }

    fn check_capacity(&self) -> Result<(), IpcError> {
        if !self.conns.has_room() {
            return Err(IpcError::new(ErrorCode::Limit, "too many game connections"));
        }
        Ok(())
    }

    fn connect_invite(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::ConnectInviteParams = ipc::params(request)?;
        let conn = match self.read_target(&p.invite)? {
            Target::Invite { inv, peer, addrs } => {
                self.check_capacity()?;
                let start = self.invite_outbound(inv.token, peer, addrs, p.allow_private);
                self.connect_new(start)
            }
            Target::Code { code, addrs } => {
                self.check_capacity()?;
                let usable = self.core.policy().filter_addrs(addrs);
                self.start_code_connect(code, usable)
            }
            Target::Meet { code } => {
                self.check_capacity()?;
                match self.take_cached_meet(&code) {
                    Some(f) => {
                        let start = self.invite_outbound(f.inv.token, f.peer, f.addrs, p.allow_private);
                        self.connect_new(start)
                    }
                    None => {
                        if !self.can_meet() {
                            return Err(no_node());
                        }
                        let conn = self.conns.fetch(Instant::now());
                        let purpose = Purpose::Connect {
                            conn,
                            allow_private: p.allow_private,
                        };
                        if let Err(e) = self.start_meet_fetch(code, purpose) {
                            self.conns.cancel(conn);
                            return Err(e);
                        }
                        conn
                    }
                }
            }
        };
        Ok(connection(conn))
    }

    pub(super) fn invite_outbound(
        &mut self,
        token: [u8; 32],
        peer: PeerId,
        addrs: Vec<Multiaddr>,
        allow_private: bool,
    ) -> Result<Outbound, ipc::CloseReason> {
        if allow_private && self.core.spec().profile == Profile::Internet && !self.core.policy().relay_only() {
            for a in addrs.iter().filter(|a| AddrPolicy::is_private(a)) {
                self.core.policy().allow_private_for(Some(peer), a);
            }
        }
        let had_addrs = !addrs.is_empty();
        let usable = self.core.policy().filter_addrs_for(peer, addrs);
        if usable.is_empty() && !self.swarm.is_connected(&peer) {
            return Err(if self.core.policy().relay_only() && had_addrs {
                ipc::CloseReason::NoRelayRoute
            } else {
                ipc::CloseReason::Unreachable
            });
        }
        self.begin_outbound(peer, usable, Some(token), None, ipc::Origin::Invite)
    }

    fn create_presence(&mut self, request: &Request) -> Result<Reply, IpcError> {
        empty(request)?;
        let mut token = [0u8; 32];
        rand::rngs::OsRng.fill_bytes(&mut token);
        let expires_at = unix_now().saturating_add(PRESENCE_LIFETIME_SECS);
        let addrs = self.invite_addrs();
        let address_count = addrs.len();
        let inv = Invite {
            network_id: self.core.network_id(),
            peer_id: self.core.local_peer().to_bytes(),
            addrs,
            token,
            expires_at,
        };
        let body = inv
            .to_body()
            .ok_or_else(|| IpcError::new(ErrorCode::Internal, "could not encode the presence"))?;
        let id = self.presences.add(token, expires_at);
        Ok(Reply::Now(Response::PresenceCreated {
            presence: body,
            id,
            expires_at,
            address_count,
        }))
    }

    fn cancel_presence(&mut self, request: &Request) -> Result<Reply, IpcError> {
        empty(request)?;
        self.presences.clear();
        Ok(Reply::Now(Response::Empty))
    }

    fn connect_presence(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::ConnectPresenceParams = ipc::params(request)?;
        if p.presence.len() > invite::MAX_STRING_BYTES.saturating_mul(2) {
            return Err(IpcError::invalid_request("presence is too long"));
        }
        let body = B64
            .decode(p.presence.as_bytes())
            .map_err(|_| IpcError::invalid_request("presence is not base64"))?;
        let (inv, peer, addrs) = self.read_invite_body(&body)?;
        self.check_capacity()?;
        let start = self.invite_outbound(inv.token, peer, addrs, p.allow_private);
        Ok(connection(self.connect_new(start)))
    }

    fn meet_put(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::MeetPutParams = ipc::params(request)?;
        let slot = parse_slot(&p.slot)?;
        let blob = B64
            .decode(p.blob.as_bytes())
            .map_err(|_| IpcError::invalid_request("blob is not base64"))?;
        let put = MeetRequest::Put {
            slot,
            blob,
            ttl_secs: p.ttl_seconds,
            one_time: false,
        };
        if !put.validate() {
            return Err(IpcError::invalid_request("blob or ttlSeconds out of range"));
        }
        self.start_meet_put(request.request_id.clone(), put);
        Ok(Reply::Later)
    }

    fn meet_get(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::MeetGetParams = ipc::params(request)?;
        let slot = parse_slot(&p.slot)?;
        self.start_meet_get(request.request_id.clone(), slot);
        Ok(Reply::Later)
    }

    fn set_game_peer(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::PeerIdParams = ipc::params(request)?;
        if p.peer_id.is_empty() {
            self.game_peer = None;
        } else {
            let peer = parse_peer_id(&p.peer_id).ok_or_else(|| IpcError::invalid_request("invalid peerId"))?;
            self.game_peer = Some(peer);
        }
        self.accept_gate.set_game_peer(self.game_peer);
        Ok(Reply::Now(Response::Empty))
    }

    fn connect_peer(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::PeerIdParams = ipc::params(request)?;
        let peer = parse_peer_id(&p.peer_id).ok_or_else(|| IpcError::invalid_request("invalid peerId"))?;
        if self.game_peer != Some(peer) {
            return Err(IpcError::new(
                ErrorCode::InvalidState,
                "connectPeer is only for the game peer",
            ));
        }
        self.check_capacity()?;
        let addrs = self.addr_book.get(&peer).cloned().unwrap_or_default();
        let start = self.begin_outbound(peer, addrs, None, None, ipc::Origin::Game);
        Ok(connection(self.connect_new(start)))
    }

    fn send_frame(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::SendFrameParams = ipc::params(request)?;
        let conn = parse_conn(&p.connection)?;
        let bytes = B64
            .decode(p.frame.as_bytes())
            .map_err(|_| IpcError::invalid_request("frame is not base64"))?;
        let header = frame::check(&bytes).map_err(|e| IpcError::new(ErrorCode::InvalidFrame, e.to_string()))?;
        if header.frame_type == frame::TYPE_INVITE_TOKEN {
            return Err(IpcError::new(ErrorCode::InvalidFrame, "INVITE_TOKEN cannot be sent"));
        }
        let io = self.conns.io(conn).map_err(|e| match e {
            NotOpen::Unknown => IpcError::new(ErrorCode::UnknownConnection, "unknown connection"),
            NotOpen::Pending => IpcError::new(ErrorCode::UnknownConnection, "connection is not open"),
        })?;
        io.shared.observe_sent(&header);
        io.writer.try_send(bytes).map_err(|e| match e {
            tokio::sync::mpsc::error::TrySendError::Full(_) => {
                IpcError::new(ErrorCode::RateLimited, "send queue is full")
            }
            tokio::sync::mpsc::error::TrySendError::Closed(_) => {
                IpcError::new(ErrorCode::UnknownConnection, "connection is closing")
            }
        })?;
        Ok(Reply::Now(Response::Empty))
    }

    fn close_connection(&mut self, request: &Request) -> Result<Reply, IpcError> {
        let p: ipc::ConnectionParams = ipc::params(request)?;
        let conn = parse_conn(&p.connection)?;
        if !self.conns.cancel(conn) {
            return Err(IpcError::new(ErrorCode::UnknownConnection, "unknown connection"));
        }
        Ok(Reply::Now(Response::Empty))
    }

    /// shutdown（応答を返した後、主ループのグレースフルドレインで安全終了する）
    fn shutdown(&mut self, request: &Request) -> Result<Reply, IpcError> {
        empty(request)?;
        self.presences.clear();
        self.invalidate_invites();
        self.shutting_down = true;
        Ok(Reply::Now(Response::Empty))
    }
}

#[cfg(test)]
#[allow(clippy::unwrap_used)]
mod tests {
    use super::*;

    #[test]
    fn parses_valid_slot_and_conn_and_rejects_bad_inputs() {
        assert_eq!(parse_slot(&"ab".repeat(32)), Ok([0xab; 32]));
        assert!(parse_slot(&"ab".repeat(31)).is_err());
        assert!(parse_slot(&"zz".repeat(32)).is_err());
        assert_eq!(parse_conn("42"), Ok(42));
        assert!(parse_conn("01").is_err());
        assert!(parse_conn("not-a-number").is_err());
    }

    #[test]
    fn parse_peer_id_accepts_only_ed25519_peers() {
        let ed = libp2p::identity::Keypair::generate_ed25519().public().to_peer_id();
        assert_eq!(parse_peer_id(&ed.to_base58()), Some(ed));
        assert_eq!(parse_peer_id("invalid-peer"), None);
    }

    #[test]
    fn inspect_result_lists_private_addresses_only_for_internet_profile() {
        let addrs: Vec<Multiaddr> = vec![
            "/ip4/8.8.8.8/tcp/4001".parse().unwrap(),
            "/ip4/192.168.1.5/tcp/4001".parse().unwrap(),
        ];
        let internet_policy = AddrPolicy::new(Profile::Internet, false);
        let internet =
            format_inspect_result(Profile::Internet, &internet_policy, InviteKind::Invite, "p", 123, &addrs).to_json();
        assert_eq!(internet.get("usableAddressCount"), Some(&serde_json::json!(1)));
        assert_eq!(
            internet.get("privateAddresses"),
            Some(&serde_json::json!(["/ip4/192.168.1.5/tcp/4001"]))
        );

        let local_policy = AddrPolicy::new(Profile::Local, false);
        let local =
            format_inspect_result(Profile::Local, &local_policy, InviteKind::Invite, "p", 123, &addrs).to_json();
        assert_eq!(local.get("usableAddressCount"), Some(&serde_json::json!(1)));
        assert_eq!(local.get("privateAddresses"), Some(&serde_json::json!([])));
    }
}
