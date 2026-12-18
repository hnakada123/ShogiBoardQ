//! 協力ノードを使う合言葉（protocol/README.md 3.2節・ipc.md 3章）

use std::collections::{HashMap, VecDeque};
use std::sync::Arc;

use libp2p::{identify, Multiaddr, PeerId};
use rand::RngCore;
use sbq_protocol::invite::Invite;
use sbq_protocol::meet::{self as protocol, MeetCode, Request, Status, MAX_TTL_SECS, MEET_PROTOCOL, NONCE_BYTES};
use sbq_protocol::secret::wipe_slice;
use tokio::sync::{mpsc, Semaphore};
use tokio::task::AbortHandle;

use super::internal::{Internal, MeetFetchResult as FetchResult, MeetOutcome as Outcome, ReadyInvite};
use super::ipc::{self, ErrorCode, InviteKind, IpcError, Response};
use super::meet_client;
use super::{run_kdf, unix_now, PlayerRuntime};

/// 引き取った招待（合言葉の秘密で見分ける）
pub(super) struct Fetched {
    secret: u64,
    pub(super) inv: Invite,
    pub(super) peer: PeerId,
    pub(super) addrs: Vec<Multiaddr>,
}

/// 引き取りを頼んだ理由
pub(super) enum Purpose {
    Inspect { request_id: String },
    Connect { conn: u64, allow_private: bool },
}

/// 引き取りタスクの RAII ガード（通常終了以外でドロップされた場合に NoAnswer を通知して inflight 残留を防ぐ）
struct InflightGuard {
    secret: u64,
    fetch_id: u64,
    internal: mpsc::Sender<Internal>,
    completed: bool,
}

impl InflightGuard {
    fn new(secret: u64, fetch_id: u64, internal: mpsc::Sender<Internal>) -> Self {
        Self {
            secret,
            fetch_id,
            internal,
            completed: false,
        }
    }

    async fn finish(mut self, outcome: Outcome) {
        self.completed = true;
        let _ = self
            .internal
            .send(Internal::MeetFetched(FetchResult {
                secret: self.secret,
                fetch_id: self.fetch_id,
                outcome,
            }))
            .await;
    }
}

impl Drop for InflightGuard {
    fn drop(&mut self) {
        if !self.completed {
            let _ = self.internal.try_send(Internal::MeetFetched(FetchResult {
                secret: self.secret,
                fetch_id: self.fetch_id,
                outcome: Outcome::NoAnswer,
            }));
        }
    }
}

/// 引き取った合言葉キャッシュの上限（連続して inspectInvite した際に前の合言葉を消さない）
const MAX_CACHED_MEETS: usize = 16;

/// 進行中の引き取り状態（キャンセル時の即時中断ハンドルと世代番号を保持。L10）
struct InflightFetch {
    fetch_id: u64,
    waiting: Vec<Purpose>,
    abort: AbortHandle,
}

/// 協力ノードを使う合言葉の状態
#[derive(Default)]
pub(super) struct Meets {
    pub(super) nodes: Vec<PeerId>,
    fetched: VecDeque<Fetched>,
    inflight: HashMap<u64, InflightFetch>,
    next_fetch_id: u64,
}

impl Meets {
    /// closeConnection された接続を進行中引き取りから外し、待機者がゼロになれば即時中断する
    pub(super) fn cancel_fetch_conn(&mut self, conn: u64) {
        let mut to_abort = Vec::new();
        self.inflight.retain(|_, entry| {
            entry
                .waiting
                .retain(|p| !matches!(p, Purpose::Connect { conn: c, .. } if *c == conn));
            if entry.waiting.is_empty() {
                to_abort.push(entry.abort.clone());
                false
            } else {
                true
            }
        });
        for handle in to_abort {
            handle.abort();
        }
    }
    fn cache(&mut self, item: Fetched, now: u64) {
        self.fetched.retain(|f| f.inv.expires_at > now && f.secret != item.secret);
        while self.fetched.len() >= MAX_CACHED_MEETS {
            self.fetched.pop_front();
        }
        self.fetched.push_back(item);
    }

    fn find(&self, secret: u64, now: u64) -> Option<&Fetched> {
        self.fetched.iter().rev().find(|f| f.secret == secret && f.inv.expires_at > now)
    }

    fn take(&mut self, secret: u64, now: u64) -> Option<Fetched> {
        self.fetched.retain(|f| f.inv.expires_at > now);
        let idx = self.fetched.iter().rposition(|f| f.secret == secret)?;
        self.fetched.remove(idx)
    }
}

fn supports_meet(info: &identify::Info) -> bool {
    info.protocols.iter().any(|p| p.as_ref() == MEET_PROTOCOL)
}

pub(super) fn no_node() -> IpcError {
    IpcError::new(ErrorCode::InviteNoNode, "no node for passcodes is connected")
}

async fn fetch_in_windows(
    control: &mut crate::stream::Control,
    nodes: &[PeerId],
    code: MeetCode,
    network_id: [u8; 32],
    windows: &[u64],
    own_slots: &[[u8; 32]],
    kdf_limit: &Arc<Semaphore>,
) -> Outcome {
    let mut answered = false;
    for &window in windows {
        let Some(keys) = run_kdf(kdf_limit, move || code.derive(&network_id, window)).await else {
            return Outcome::NoAnswer;
        };
        if own_slots.contains(&keys.slot) {
            return Outcome::Own;
        }
        let mut found = None;
        let request = Request::Get { slot: keys.slot };
        meet_client::ask_nodes(control, nodes, &request, |response| {
            match response.status {
                Status::Ok => {
                    answered = true;
                    found = protocol::open(&keys.key, &network_id, &response.blob);
                }
                Status::None => answered = true,
                Status::Limit | Status::Refused | Status::Invalid => {}
            }
            found.is_some()
        })
        .await;
        if let Some(body) = found {
            return Outcome::Found(body);
        }
    }
    if answered {
        Outcome::NotFound
    } else {
        Outcome::NoAnswer
    }
}

impl PlayerRuntime {
    pub(super) fn note_meet_node(&mut self, peer: PeerId, info: &identify::Info) {
        self.lobby.meets.nodes.retain(|p| p != &peer);
        if supports_meet(info) {
            self.lobby.meets.nodes.push(peer);
        }
    }

    pub(super) fn forget_meet_node(&mut self, peer: &PeerId) {
        self.lobby.meets.nodes.retain(|p| p != peer);
    }

    pub(super) fn can_meet(&self) -> bool {
        !self.lobby.meets.nodes.is_empty()
    }

    pub(super) fn start_meet_invite(&mut self, mut ready: ReadyInvite, mut body: Vec<u8>) {
        let code = MeetCode::new(rand::rngs::OsRng.next_u64());
        let mut nonce = [0u8; NONCE_BYTES];
        rand::rngs::OsRng.fill_bytes(&mut nonce);
        let now = unix_now();
        let ttl_secs = ready.expires_at.saturating_sub(now).clamp(1, MAX_TTL_SECS);
        let window = protocol::window_of(now);
        let nodes = self.lobby.meets.nodes.clone();
        let mut control = self.ipc.control.clone();
        let internal = self.ipc.internal.clone();
        let network_id = self.core.network_id();
        let kdf_limit = self.tasks.kdf_limit();
        self.tasks.spawn_bg(async move {
            let keys = run_kdf(&kdf_limit, move || code.derive(&network_id, window)).await;
            let sealed = keys.and_then(|keys| {
                let blob = protocol::seal(&keys.key, &network_id, &nonce, &body)?;
                Some((keys.slot, blob, code.encode()?))
            });
            wipe_slice(&mut body);
            if let Some((slot, blob, text)) = sealed {
                let request = Request::Put {
                    slot,
                    blob,
                    ttl_secs,
                    one_time: true,
                };
                let mut stored = false;
                meet_client::ask_nodes(&mut control, &nodes, &request, |response| {
                    stored |= response.status == Status::Ok;
                    false
                })
                .await;
                if stored {
                    ready.code = text;
                    ready.meet_slot = Some(slot);
                }
            }
            let _ = internal.send(Internal::InviteReady(ready)).await;
        });
    }

    pub(super) fn delete_meets(&mut self, slots: Vec<[u8; 32]>) {
        if slots.is_empty() || self.lobby.meets.nodes.is_empty() {
            return;
        }
        let nodes = self.lobby.meets.nodes.clone();
        let mut control = self.ipc.control.clone();
        self.tasks.spawn_delete(async move {
            for slot in slots {
                meet_client::ask_nodes(&mut control, &nodes, &Request::Delete { slot }, |_| false).await;
            }
        });
    }

    pub(super) fn release_meets(&mut self) {
        let slots = self.lobby.invites.take_released();
        self.delete_meets(slots);
    }

    pub(super) fn cached_meet(&self, code: &MeetCode) -> Option<&Fetched> {
        self.lobby.meets.find(code.secret, unix_now())
    }

    pub(super) fn take_cached_meet(&mut self, code: &MeetCode) -> Option<Fetched> {
        self.lobby.meets.take(code.secret, unix_now())
    }

    pub(super) fn start_meet_fetch(&mut self, code: MeetCode, purpose: Purpose) -> Result<(), IpcError> {
        if !self.can_meet() {
            return Err(no_node());
        }
        if let Some(entry) = self.lobby.meets.inflight.get_mut(&code.secret) {
            entry.waiting.push(purpose);
            return Ok(());
        }
        let nodes = self.lobby.meets.nodes.clone();
        let own_slots = self.lobby.invites.meet_slots();
        let mut control = self.ipc.control.clone();
        let internal = self.ipc.internal.clone();
        let network_id = self.core.network_id();
        let kdf_limit = self.tasks.kdf_limit();
        let windows = protocol::fetch_windows(unix_now());
        self.lobby.meets.next_fetch_id = self.lobby.meets.next_fetch_id.wrapping_add(1);
        let fetch_id = self.lobby.meets.next_fetch_id;
        let abort = self.tasks.spawn_bg(async move {
            let guard = InflightGuard::new(code.secret, fetch_id, internal);
            let outcome =
                fetch_in_windows(&mut control, &nodes, code, network_id, &windows, &own_slots, &kdf_limit).await;
            guard.finish(outcome).await;
        });
        self.lobby.meets.inflight.insert(
            code.secret,
            InflightFetch {
                fetch_id,
                waiting: vec![purpose],
                abort,
            },
        );
        Ok(())
    }

    pub(super) fn start_meet_put(&mut self, request_id: String, put: Request) {
        let nodes = self.lobby.meets.nodes.clone();
        let mut control = self.ipc.control.clone();
        let internal = self.ipc.internal.clone();
        self.tasks.spawn_bg(async move {
            let mut stored: usize = 0;
            meet_client::ask_nodes(&mut control, &nodes, &put, |response| {
                if response.status == Status::Ok {
                    stored = stored.saturating_add(1);
                }
                false
            })
            .await;
            let _ = internal.send(Internal::MeetPutDone { request_id, stored }).await;
        });
    }

    pub(super) fn start_meet_get(&mut self, request_id: String, slot: [u8; 32]) {
        let nodes = self.lobby.meets.nodes.clone();
        let mut control = self.ipc.control.clone();
        let internal = self.ipc.internal.clone();
        self.tasks.spawn_bg(async move {
            let mut blobs: Vec<Vec<u8>> = Vec::new();
            meet_client::ask_nodes(&mut control, &nodes, &Request::Get { slot }, |response| {
                if response.status == Status::Ok && !response.blob.is_empty() {
                    blobs.push(response.blob);
                }
                false
            })
            .await;
            let _ = internal.send(Internal::MeetGot { request_id, blobs }).await;
        });
    }

    pub(super) fn on_meet_got(&mut self, request_id: &str, blobs: Vec<Vec<u8>>) {
        self.ipc.out.result(request_id, Response::MeetBlobs { blobs });
    }

    pub(super) fn on_meet_fetched(&mut self, result: FetchResult) {
        // キャンセル済みの旧タスクから遅延到達した通知が新しい引き取りを誤消去しないよう世代番号を照合する（L10）
        let matches = self
            .lobby
            .meets
            .inflight
            .get(&result.secret)
            .is_some_and(|entry| entry.fetch_id == result.fetch_id);
        if !matches {
            return;
        }
        let waiting = self
            .lobby
            .meets
            .inflight
            .remove(&result.secret)
            .map(|entry| entry.waiting)
            .unwrap_or_default();
        let fetched = match &result.outcome {
            Outcome::Found(body) => self.read_invite_body(body).map(|(inv, peer, addrs)| Fetched {
                secret: result.secret,
                inv,
                peer,
                addrs,
            }),
            Outcome::NotFound => Err(IpcError::new(ErrorCode::InviteNotFound, "no invite for this passcode")),
            Outcome::NoAnswer => Err(no_node()),
            Outcome::Own => Err(IpcError::new(ErrorCode::InviteOwn, "own invite")),
        };
        let inspected = fetched
            .as_ref()
            .map(|f| {
                self.inspect_result(
                    InviteKind::NodeCode,
                    &f.peer.to_base58(),
                    f.inv.expires_at,
                    &f.addrs,
                )
            })
            .map_err(Clone::clone);
        let mut connect: Option<(u64, bool)> = None;
        for purpose in waiting {
            match purpose {
                Purpose::Inspect { request_id } => match &inspected {
                    Ok(value) => self.ipc.out.result(&request_id, value.clone()),
                    Err(e) => self.ipc.out.error(&request_id, e),
                },
                Purpose::Connect { conn, allow_private } => {
                    if !self.lobby.conns.is_fetching(conn) {
                        continue;
                    }
                    if connect.is_none() && fetched.is_ok() {
                        connect = Some((conn, allow_private));
                    } else {
                        self.lobby.conns.fail(conn, ipc::CloseReason::Unreachable);
                    }
                }
            }
        }
        match (connect, fetched) {
            (Some((conn, allow_private)), Ok(f)) => {
                let start = self.invite_outbound(f.inv.token, f.peer, f.addrs, allow_private);
                self.proceed(conn, start);
            }
            (None, Ok(f)) => self.lobby.meets.cache(f, unix_now()),
            _ => {}
        }
    }
}

#[cfg(test)]
#[allow(clippy::unwrap_used, clippy::arithmetic_side_effects)]
mod tests {
    use super::*;

    fn dummy_fetched(secret: u64, expires_at: u64) -> Fetched {
        Fetched {
            secret,
            inv: Invite {
                peer_id: Vec::new(),
                addrs: Vec::new(),
                token: [0u8; 32],
                expires_at,
                network_id: [0u8; 32],
            },
            peer: PeerId::random(),
            addrs: Vec::new(),
        }
    }

    #[test]
    fn caches_multiple_passcodes_and_evicts_oldest() {
        let mut meets = Meets::default();
        meets.cache(dummy_fetched(1, 200), 100);
        meets.cache(dummy_fetched(2, 200), 100);
        assert!(meets.find(1, 100).is_some());
        assert!(meets.find(2, 100).is_some());
        assert_eq!(meets.take(1, 100).unwrap().secret, 1);
        assert!(meets.find(1, 100).is_none());
        assert_eq!(meets.take(2, 100).unwrap().secret, 2);

        meets.cache(dummy_fetched(99, 150), 100);
        assert!(meets.find(99, 150).is_none());
        for s in 10..=(10 + MAX_CACHED_MEETS as u64) {
            meets.cache(dummy_fetched(s, 300), 100);
        }
        assert!(meets.find(10, 100).is_none());
        assert!(meets.find(11, 100).is_some());
        assert!(meets.find(10 + MAX_CACHED_MEETS as u64, 100).is_some());
    }

    #[tokio::test]
    async fn inflight_guard_notifies_no_answer_when_dropped_unfinished() {
        let (tx, mut rx) = mpsc::channel(4);
        {
            let _guard = InflightGuard::new(77, 9, tx);
        }
        match rx.recv().await {
            Some(Internal::MeetFetched(res)) => {
                assert_eq!(res.secret, 77);
                assert_eq!(res.fetch_id, 9);
                assert!(matches!(res.outcome, Outcome::NoAnswer));
            }
            _ => unreachable!(),
        }
    }
}
