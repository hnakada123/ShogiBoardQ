//! 待ち合わせのサーバ側（協力ノード `--meet` の受付と接続元追跡。protocol/README.md 2.2節）

use std::collections::HashMap;
use std::convert::Infallible;
use std::sync::{Arc, Mutex, MutexGuard};
use std::task::{Context, Poll};
use std::time::{Duration, Instant};

use futures::{AsyncWriteExt, StreamExt};
use libp2p::core::transport::PortUse;
use libp2p::core::Endpoint;
use libp2p::swarm::{
    dummy, ConnectionDenied, ConnectionId, FromSwarm, NetworkBehaviour, THandler, THandlerInEvent, THandlerOutEvent,
    ToSwarm,
};
use libp2p::{Multiaddr, PeerId, Stream};
use sbq_protocol::meet::{Request, Response, Status, MAX_MESSAGE_BYTES};
use sbq_protocol::network::Profile;

use super::meetstore::MeetStore;
use crate::addr::SourceKey;
use crate::limits::{SourceSlots, TierLimits};
use crate::wire;

/// 要求1つを終えるまでの時間（受け付ける側）
const EXCHANGE_TIMEOUT: Duration = Duration::from_secs(5);
/// 受け付ける側が、要求を読み終えるまで待つ時間（何も送らないストリームで、処理の枠を使い続けさせない）
const READ_TIMEOUT: Duration = Duration::from_secs(2);
/// 同時に処理する要求の上限（全体）
const MAX_PENDING: usize = 256;
/// 同時に処理する要求の上限（1つの接続元・同じアドレス帯。addr::SourceKey）。PeerId はいくらでも作れるので、
/// ピアごとには数えない（監査 2026-11-21 S2）
const PENDING_PER_SOURCE: TierLimits = TierLimits {
    per_source: 8,
    per_prefix: 32,
};
/// 1ピアについて覚える接続元の数（接続は1ピアあたり4本まで）
const MAX_SOURCES_PER_PEER: usize = 8;

async fn read_message(stream: &mut Stream) -> Option<Vec<u8>> {
    wire::read(stream, MAX_MESSAGE_BYTES).await.ok()
}

async fn write_message(stream: &mut Stream, body: &[u8]) -> Option<()> {
    wire::write(stream, body).await.ok()
}

#[derive(Default)]
struct ServiceState {
    store: MeetStore,
    /// 受け付けた接続の接続元（ピアごと・接続ごと）。接続を受け付けたときに振る舞い（MeetSources）が
    /// 書くので、その接続の要求が届くときには、もう分かっている
    sources: HashMap<PeerId, Vec<(ConnectionId, SourceKey)>>,
    /// 処理している要求
    pending: SourceSlots,
}

/// 協力ノードの待ち合わせ（受け付けのタスクと主ループ・振る舞いで共有する）
#[derive(Default)]
pub struct MeetService {
    state: Mutex<ServiceState>,
}

/// 処理枠の RAII ガード（タスクのタイムアウトやキャンセル時も必ず枠を解放する）
pub struct MeetSlotGuard {
    service: Arc<MeetService>,
    slot: SourceKey,
}

impl Drop for MeetSlotGuard {
    fn drop(&mut self) {
        self.service.leave(&self.slot);
    }
}

/// 受け付けた接続の接続元登録の RAII ガード（Drop で自動解除する）
pub struct MeetSourceGuard {
    service: Arc<MeetService>,
    peer: PeerId,
    connection: ConnectionId,
}

impl Drop for MeetSourceGuard {
    fn drop(&mut self) {
        self.service.remove_source(&self.peer, self.connection);
    }
}

impl MeetService {
    fn lock(&self) -> MutexGuard<'_, ServiceState> {
        match self.state.lock() {
            Ok(g) => g,
            Err(poisoned) => poisoned.into_inner(),
        }
    }

    /// 受け付けた接続の接続元を RAII ガード付きで覚える（件数と頻度を、接続元ごとに数える）
    pub fn add_source_guard(self: &Arc<Self>, peer: PeerId, connection: ConnectionId, source: SourceKey) -> MeetSourceGuard {
        self.add_source(peer, connection, source);
        MeetSourceGuard {
            service: self.clone(),
            peer,
            connection,
        }
    }

    /// 受け付けた接続の接続元を覚える（件数と頻度を、接続元ごとに数える）
    pub fn add_source(&self, peer: PeerId, connection: ConnectionId, source: SourceKey) {
        let mut state = self.lock();
        let list = state.sources.entry(peer).or_default();
        if list.len() < MAX_SOURCES_PER_PEER && !list.iter().any(|(id, _)| *id == connection) {
            list.push((connection, source));
        }
    }

    /// 閉じた接続の接続元を忘れる（預かったものは、期限まで持つ）
    pub fn remove_source(&self, peer: &PeerId, connection: ConnectionId) {
        let mut state = self.lock();
        let Some(list) = state.sources.get_mut(peer) else {
            return;
        };
        list.retain(|(id, _)| *id != connection);
        if list.is_empty() {
            state.sources.remove(peer);
        }
    }

    /// ピアの接続元（受け付けた接続のもの。分からなければ None）
    fn source_of(&self, peer: &PeerId) -> Option<SourceKey> {
        self.lock()
            .sources
            .get(peer)
            .and_then(|list| list.first())
            .map(|(_, source)| *source)
    }

    /// 期限の過ぎたものを消し、預かっている件数を返す
    pub fn expire(&self, now: Instant) -> usize {
        let mut state = self.lock();
        state.store.expire(now);
        state.store.len()
    }

    /// 処理の枠を RAII ガード付きで1つ使う（接続元の分からない要求は、まとめて1つの接続元として数える）
    fn enter_guard(self: &Arc<Self>, slot: SourceKey) -> Option<MeetSlotGuard> {
        if !self.enter(&slot) {
            return None;
        }
        Some(MeetSlotGuard {
            service: self.clone(),
            slot,
        })
    }

    /// 処理の枠を1つ使う
    fn enter(&self, source: &SourceKey) -> bool {
        self.lock().pending.enter(source, MAX_PENDING, PENDING_PER_SOURCE)
    }

    fn leave(&self, source: &SourceKey) {
        self.lock().pending.leave(source);
    }

    fn handle(&self, peer: &PeerId, source: &SourceKey, request: Request) -> Response {
        self.lock().store.handle(peer, source, request, Instant::now())
    }

    /// 要求（body。接続元が分からなければ読まない）への応答。接続元の分からない要求（中継経由・こちらから掛けた
    /// 接続の上の要求）には、上限（status 2）を返し、預かりものにも頻度の記録にも触れない（ピアごとに数えると、
    /// PeerId を替えて接続元ごとの上限を逃れられる。監査 2026-11-21 S5）
    fn answer(&self, peer: &PeerId, source: Option<&SourceKey>, body: Option<&[u8]>) -> Response {
        let Some(source) = source else {
            return Response::status(Status::Limit);
        };
        match body.and_then(Request::decode) {
            Some(request) => self.handle(peer, source, request),
            None => Response::status(Status::Invalid),
        }
    }
}

/// 待ち合わせを受け持つ協力ノードで、受け付けた接続の接続元を、その接続のストリームが届く前に覚える
/// （MeetService::add_source）。接続の処理（ストリームを受け取る部品）は、すべての振る舞いが接続を受け付けた後に
/// 作られるので、待ち合わせの要求は、接続元を覚えた後にしか届かない。主ループで覚えると、先に届いた要求の接続元が
/// 分からず、帯ごとの上限を逃れられた（監査 2026-11-21 S5）
pub struct MeetSources {
    service: Arc<MeetService>,
    profile: Profile,
    guards: HashMap<(PeerId, ConnectionId), MeetSourceGuard>,
}

impl MeetSources {
    pub fn new(service: Arc<MeetService>, profile: Profile) -> MeetSources {
        MeetSources {
            service,
            profile,
            guards: HashMap::new(),
        }
    }
}

impl NetworkBehaviour for MeetSources {
    type ConnectionHandler = dummy::ConnectionHandler;
    type ToSwarm = Infallible;

    fn handle_established_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        _local_addr: &Multiaddr,
        remote_addr: &Multiaddr,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        // 中継経由の接続は接続元の IP を持たない（その接続からの要求は、接続元の分からない要求として断る）
        if let Some(key) = SourceKey::of_addr(remote_addr, self.profile) {
            let guard = self.service.add_source_guard(peer, connection_id, key);
            self.guards.insert((peer, connection_id), guard);
        }
        Ok(dummy::ConnectionHandler)
    }

    fn handle_established_outbound_connection(
        &mut self,
        _connection_id: ConnectionId,
        _peer: PeerId,
        _addr: &Multiaddr,
        _role_override: Endpoint,
        _port_use: PortUse,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        Ok(dummy::ConnectionHandler)
    }

    fn on_swarm_event(&mut self, event: FromSwarm) {
        match event {
            FromSwarm::ConnectionClosed(closed) => {
                self.guards.remove(&(closed.peer_id, closed.connection_id));
            }
            // 後ろの振る舞いが、確立した接続を断った
            FromSwarm::ListenFailure(failure) => {
                if let Some(peer) = failure.peer_id {
                    self.guards.remove(&(peer, failure.connection_id));
                }
            }
            _ => {}
        }
    }

    fn on_connection_handler_event(
        &mut self,
        _peer_id: PeerId,
        _connection_id: ConnectionId,
        event: THandlerOutEvent<Self>,
    ) {
        match event {}
    }

    fn poll(&mut self, _cx: &mut Context<'_>) -> Poll<ToSwarm<Self::ToSwarm, THandlerInEvent<Self>>> {
        Poll::Pending
    }
}

/// 要求を1つ読み、応答を返す。接続元の分からない要求は読まない（MeetService::answer）
async fn serve(peer: PeerId, source: Option<SourceKey>, mut stream: Stream, service: &MeetService) {
    let body = if source.is_some() {
        let Ok(Some(body)) = tokio::time::timeout(READ_TIMEOUT, read_message(&mut stream)).await else {
            return;
        };
        Some(body)
    } else {
        None
    };
    let response = service.answer(&peer, source.as_ref(), body.as_deref());
    let _ = write_message(&mut stream, &response.encode()).await;
    let _ = stream.close().await;
}

/// 届いた待ち合わせのストリームを受け付ける（協力ノード）
pub async fn accept_task(mut incoming: libp2p_stream::IncomingStreams, service: Arc<MeetService>) {
    let mut workers = tokio::task::JoinSet::new();
    while let Some((peer, stream)) = incoming.next().await {
        while workers.try_join_next().is_some() {}
        let source = service.source_of(&peer);
        let slot = source.unwrap_or_else(SourceKey::unknown);
        // 処理の枠がなければ、読まずに閉じる（捨てると閉じる）
        let Some(guard) = service.enter_guard(slot) else {
            continue;
        };
        let service = service.clone();
        workers.spawn(async move {
            let _guard = guard;
            let _ = tokio::time::timeout(EXCHANGE_TIMEOUT, serve(peer, source, stream, &service)).await;
        });
    }
}

#[cfg(test)]
#[allow(clippy::arithmetic_side_effects)]
mod tests {
    use super::*;

    fn source(ip: [u8; 4]) -> SourceKey {
        SourceKey::of_ip(ip.into(), Profile::Internet)
    }

    /// 処理の枠は接続元ごとに数える。PeerId を替えても同じ接続元なら同じ枠で、ほかの接続元の要求は止められない
    #[test]
    fn pending_requests_are_limited_per_source() {
        let service = MeetService::default();
        let home = source([203, 0, 114, 7]);
        let neighbour = source([203, 0, 114, 8]);
        let other = source([198, 51, 101, 1]);
        for _ in 0..PENDING_PER_SOURCE.per_source {
            assert!(service.enter(&home));
        }
        assert!(!service.enter(&home));
        assert!(service.enter(&neighbour));
        assert!(service.enter(&other));
        service.leave(&home);
        assert!(service.enter(&home));
        // 接続元の分からない要求は、まとめて1つの接続元として数える
        let unknown = SourceKey::unknown();
        for _ in 0..PENDING_PER_SOURCE.per_source {
            assert!(service.enter(&unknown));
        }
        assert!(!service.enter(&unknown));
    }

    /// 接続元は、受け付けた接続ごとに覚え、接続が閉じたら忘れる
    #[test]
    fn sources_follow_the_connections() {
        let service = MeetService::default();
        let peer = PeerId::random();
        let (c1, c2) = (ConnectionId::new_unchecked(1), ConnectionId::new_unchecked(2));
        assert_eq!(service.source_of(&peer), None);
        service.add_source(peer, c1, source([203, 0, 114, 7]));
        service.add_source(peer, c2, source([203, 0, 114, 7]));
        assert_eq!(service.source_of(&peer), Some(source([203, 0, 114, 7])));
        service.remove_source(&peer, c1);
        assert!(service.source_of(&peer).is_some());
        service.remove_source(&peer, c2);
        assert_eq!(service.source_of(&peer), None);
        // 知らない接続を忘れても何も起きない
        service.remove_source(&peer, c1);
    }

    /// 件数と頻度は、覚えた接続元ごとに数える（PeerId を替えても同じ枠）
    #[test]
    fn requests_are_counted_by_source() {
        let service = MeetService::default();
        let a = PeerId::random();
        let b = PeerId::random();
        let home = source([203, 0, 114, 7]);
        let get = Request::Get { slot: [1; 32] };
        let mut limited = 0;
        for _ in 0..super::super::meetstore::REQUEST_LIMITS.source_burst {
            if service.handle(&a, &home, get.clone()).status == Status::Limit {
                limited += 1;
            }
        }
        assert_eq!(limited, 0);
        // 同じ接続元の別のピアも、同じ枠を使う
        assert_eq!(service.handle(&b, &home, get.clone()).status, Status::Limit);
        // 別の接続元は別の枠
        assert_eq!(service.handle(&b, &source([198, 51, 101, 1]), get).status, Status::None);
        assert_eq!(service.expire(Instant::now()), 0);
    }

    /// 接続元の分からない要求には、読まずに上限を返す。ピアごとに数えないので、PeerId を替えても預けられない
    /// （監査 2026-11-21 S5）
    #[test]
    fn requests_from_unknown_sources_get_limit() {
        let service = MeetService::default();
        let put = Request::Put {
            slot: [2; 32],
            blob: vec![0u8; 48],
            ttl_secs: 60,
            one_time: false,
        }
        .encode();
        for _ in 0..3 {
            let response = service.answer(&PeerId::random(), None, Some(&put));
            assert_eq!(response.status, Status::Limit);
        }
        assert_eq!(service.expire(Instant::now()), 0);
        // 接続元が分かれば、同じ要求を受け付ける。読めない要求は status 4
        let home = source([203, 0, 114, 7]);
        assert_eq!(
            service.answer(&PeerId::random(), Some(&home), Some(&put)).status,
            Status::Ok
        );
        assert_eq!(
            service.answer(&PeerId::random(), Some(&home), Some(&[0xff])).status,
            Status::Invalid
        );
        assert_eq!(service.expire(Instant::now()), 1);
    }
}
