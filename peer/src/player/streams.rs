//! 対局ストリーム（開く・閉じる・届いたフレームの中継・届いた接続の受け付け。protocol/ipc.md 3章・4章）

use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{Duration, Instant};

use futures::{AsyncReadExt, StreamExt};
use libp2p::swarm::DialError;
use libp2p::{Multiaddr, PeerId, Stream, StreamProtocol};
use sbq_protocol::frame::{self, FrameHeader, GAME_PROTOCOL};
use sbq_protocol::secret::ct_eq_32;
use tokio::sync::{mpsc, oneshot};
use tokio::task::JoinSet;

use super::conns::{ConnIo, Opened, Outbound, Release};
use super::game::{self, ConnEvent, ConnShared};
use super::internal::{InboundStream, Internal};
use super::ipc;
use super::outbound::{self, Step};
use super::tasks::TaskPool;
use super::{to_ipc_route, unix_now, PlayerRuntime};
use crate::addr::PrefixKey;
use crate::limits::{PeerSlots, PendingBytesGuard};

/// 最初のフレームを待つ時間（つなぐ側は開いた直後に送る）
const FIRST_FRAME_TIMEOUT: Duration = Duration::from_secs(5);
/// 合言葉でつなぐ側が、招待した側の確認の値を待つ時間（招待した側は、トークンを照合したらすぐ返す）
const CONFIRM_TIMEOUT: Duration = Duration::from_secs(10);
/// 最初のフレームを待つ届いたストリームの上限（全体）
pub(super) const MAX_PENDING_STREAMS: usize = 16;
/// 最初のフレームを待つ届いたストリームの上限（相手ごと）
const MAX_PENDING_STREAMS_PER_PEER: usize = 1;

/// 届いた対局ストリームのうち、最初のフレームを待つものの数と、対局中の相手（受け付けのタスクと主ループで共有する）
#[derive(Default)]
pub(super) struct AcceptGate {
    state: Mutex<GateState>,
}

#[derive(Default)]
struct GateState {
    waiting: PeerSlots,
    game_peer: Option<PeerId>,
}

/// 最初のフレーム待ち枠の RAII 許可証（タスクの中断・タイムアウト時も Drop で確実に解放される）
pub(super) struct AcceptPermit {
    gate: Arc<AcceptGate>,
    peer: PeerId,
}

impl Drop for AcceptPermit {
    fn drop(&mut self) {
        self.gate.leave(&self.peer);
    }
}

impl AcceptGate {
    fn lock(&self) -> MutexGuard<'_, GateState> {
        match self.state.lock() {
            Ok(g) => g,
            Err(poisoned) => poisoned.into_inner(),
        }
    }

    pub(super) fn set_game_peer(&self, peer: Option<PeerId>) {
        self.lock().game_peer = peer;
    }

    /// 最初のフレームを待ってよいか（よければ RAII 許可証を返す）
    pub(super) fn enter(self: &Arc<Self>, peer: PeerId) -> Option<AcceptPermit> {
        let mut state = self.lock();
        if state.game_peer.is_some_and(|game| game != peer) {
            return None;
        }
        if !state
            .waiting
            .enter(&peer, MAX_PENDING_STREAMS, MAX_PENDING_STREAMS_PER_PEER)
        {
            return None;
        }
        Some(AcceptPermit {
            gate: self.clone(),
            peer,
        })
    }

    fn leave(&self, peer: &PeerId) {
        self.lock().waiting.leave(peer);
    }
}

/// 開いたストリームの読み書きを始める（受信のタスクと送信のタスク）
fn spawn_io(
    conn: u64,
    stream: Stream,
    events: &mpsc::Sender<ConnEvent>,
    tasks: &mut TaskPool,
) -> ConnIo {
    let (reader, writer) = stream.split();
    let shared = Arc::new(ConnShared::default());
    let (frame_tx, frame_rx) = mpsc::channel(64);
    let (open_tx, open_rx) = oneshot::channel();
    // どちらも ConnIo を手放せば終わる（送信のタスクは残りのフレームを書いてから、受信のタスクは相手が閉じ返してから）。
    // 通信プロセスの終了は、この2つを待つ
    tasks.spawn_stream(game::reader_task(conn, reader, shared.clone(), events.clone(), open_rx));
    tasks.spawn_stream(game::writer_task(conn, writer, frame_rx, events.clone()));
    ConnIo::new(frame_tx, shared, open_tx)
}

fn confirmation_matches(first: &[u8], expected: &[u8; 32]) -> bool {
    let Ok(header) = frame::check(first) else {
        return false;
    };
    frame::invite_token(&header).is_some_and(|value| ct_eq_32(&value, expected))
}

async fn confirmed(stream: &mut Stream, expected: &[u8; 32]) -> bool {
    match tokio::time::timeout(CONFIRM_TIMEOUT, game::read_frame(stream)).await {
        Ok(Ok((first, _))) => confirmation_matches(&first, expected),
        _ => false,
    }
}

/// 対局ストリームを開き、招待のトークンを送る（write_frame にも deadline タイムアウトを掛ける）
async fn open_task(
    mut control: crate::stream::Control,
    internal: mpsc::Sender<Internal>,
    conn: u64,
    release: Release,
) {
    let deadline = tokio::time::Instant::from_std(release.deadline);
    let opened = tokio::time::timeout_at(
        deadline,
        control.open_stream(release.peer, StreamProtocol::new(GAME_PROTOCOL)),
    )
    .await;
    let event = match opened {
        Ok(Ok(mut stream)) => {
            let token_result = match release.token {
                Some(t) => {
                    match tokio::time::timeout_at(
                        deadline,
                        game::write_frame(&mut stream, &frame::invite_token_frame(&t)),
                    )
                    .await
                    {
                        Ok(Ok(())) => Ok(()),
                        Ok(Err(_)) => Err(ipc::CloseReason::Unreachable),
                        Err(_) => Err(ipc::CloseReason::Timeout),
                    }
                }
                None => Ok(()),
            };
            match token_result {
                Err(reason) => Internal::OutboundFailed { conn, reason },
                Ok(()) => {
                    let confirm_ok = match &release.confirm {
                        Some(expected) => confirmed(&mut stream, expected).await,
                        None => true,
                    };
                    if !confirm_ok {
                        Internal::OutboundFailed {
                            conn,
                            reason: ipc::CloseReason::Refused,
                        }
                    } else {
                        Internal::OutboundOpened { conn, stream }
                    }
                }
            }
        }
        Ok(Err(_)) => Internal::OutboundFailed {
            conn,
            reason: ipc::CloseReason::Unreachable,
        },
        Err(_) => Internal::OutboundFailed {
            conn,
            reason: ipc::CloseReason::Timeout,
        },
    };
    let _ = internal.send(event).await;
}

impl PlayerRuntime {
    pub(super) fn begin_outbound(
        &mut self,
        peer: PeerId,
        addrs: Vec<Multiaddr>,
        token: Option<[u8; 32]>,
        confirm: Option<[u8; 32]>,
        origin: ipc::Origin,
    ) -> Result<Outbound, ipc::CloseReason> {
        let connected = self.swarm.is_connected(&peer);
        for a in &addrs {
            self.swarm.add_peer_address(peer, a.clone());
        }
        self.net.addr_book.remember(peer, &addrs, self.lobby.game_peer);
        if !connected {
            // identify キャッシュ等から未検証アドレスが混入する経路を防ぐため extend_addresses_through_behaviour を使わない（M8）
            let opts = libp2p::swarm::dial_opts::DialOpts::peer_id(peer)
                .addresses(addrs)
                .build();
            if let Err(e) = self.swarm.dial(opts) {
                if !matches!(e, DialError::DialPeerConditionFalse(_)) {
                    return Err(ipc::CloseReason::Unreachable);
                }
            }
        }
        Ok(Outbound {
            peer,
            origin,
            token,
            confirm,
        })
    }

    pub(super) fn connect_new(&mut self, start: Result<Outbound, ipc::CloseReason>) -> u64 {
        let peer = start.as_ref().ok().map(|o| o.peer);
        let conn = self.lobby.conns.connect(start, Instant::now());
        if let Some(peer) = peer {
            self.advance_opening(&peer);
        }
        conn
    }

    pub(super) fn proceed(&mut self, conn: u64, start: Result<Outbound, ipc::CloseReason>) {
        let peer = start.as_ref().ok().map(|o| o.peer);
        if self.lobby.conns.proceed(conn, start, Instant::now()) {
            if let Some(peer) = peer {
                self.advance_opening(&peer);
            }
        }
    }

    pub(super) fn advance_opening(&mut self, peer: &PeerId) {
        let now = Instant::now();
        for (conn, no_hole_punch) in self.lobby.conns.waiting_for(peer) {
            let stats = self.core.links().link_stats(peer);
            let links = outbound::from_link_stats(stats, self.net.role.uses_direct() && !no_hole_punch, now);
            match outbound::next_step(links) {
                Step::Wait => {}
                Step::CloseRelayed => {
                    for id in self.core.links().relayed_ids(peer) {
                        self.swarm.close_connection(id);
                    }
                }
                Step::OpenDirect => self.release_opening(conn, ipc::Route::Direct),
                Step::OpenRelayed => self.release_opening(conn, ipc::Route::Relay),
            }
        }
    }

    pub(super) fn advance_all_openings(&mut self) {
        for peer in self.lobby.conns.waiting_peers() {
            self.advance_opening(&peer);
        }
    }

    pub(super) fn give_up_hole_punching(&mut self, peer: &PeerId) {
        self.lobby.conns.give_up_hole_punching(peer);
        self.advance_opening(peer);
    }

    pub(super) fn fail_openings_of(&mut self, peer: &PeerId) {
        self.lobby.conns.fail_waiting(peer, ipc::CloseReason::Unreachable);
    }

    fn release_opening(&mut self, conn: u64, route: ipc::Route) {
        if let Some(release) = self.lobby.conns.release(conn, route) {
            self.tasks.spawn_conn(
                conn,
                open_task(self.ipc.control.clone(), self.ipc.internal.clone(), conn, release),
            );
        }
    }

    fn notify_opened(&mut self, opened: &Opened) {
        self.ipc.out.notify(ipc::Notification::ConnectionOpened {
            connection: opened.conn,
            peer_id: &opened.peer.to_base58(),
            peer_id_bytes: &opened.peer.to_bytes(),
            route: opened.route,
            direction: opened.direction,
            origin: opened.origin,
            presence: opened.presence,
        });
    }

    pub(super) fn open_outbound(&mut self, conn: u64, stream: Stream) {
        self.tasks.untrack_conn(conn);
        if !self.lobby.conns.is_opening(conn) {
            return;
        }
        let io = spawn_io(conn, stream, &self.ipc.conn_events, &mut self.tasks);
        if let Some(opened) = self.lobby.conns.open(conn, io) {
            self.notify_opened(&opened);
        }
    }

    pub(super) fn report_closed(&mut self) {
        for closed in self.lobby.conns.take_closed() {
            self.ipc.out.notify(ipc::Notification::ConnectionClosed {
                connection: closed.conn,
                reason: closed.reason,
            });
        }
    }

    pub(super) fn on_conn_event(&mut self, event: ConnEvent) {
        match event {
            ConnEvent::Frame { conn, frame, guard } => {
                // is_open でない場合は guard がそのまま Drop され pending が自動減算される
                if self.lobby.conns.is_open(conn) {
                    self.ipc.out.notify_with_guard(
                        ipc::Notification::FrameReceived {
                            connection: conn,
                            frame: &frame,
                        },
                        Some(guard),
                    );
                }
            }
            ConnEvent::Closed { conn, reason } => self.lobby.conns.fail(conn, reason),
        }
    }

    pub(super) fn on_inbound_stream(&mut self, inbound: InboundStream) {
        self.on_inbound(inbound.peer, inbound.stream, inbound.header, inbound.first);
    }

    fn on_inbound(&mut self, peer: PeerId, stream: Stream, header: FrameHeader, first: Vec<u8>) {
        if !self.lobby.conns.has_room() {
            return;
        }
        let mut presence = 0;
        let mut confirm: Option<[u8; 32]> = None;
        let (origin, forward_first) = if let Some(game_peer) = self.lobby.game_peer {
            if peer != game_peer || header.frame_type == frame::TYPE_INVITE_TOKEN {
                return;
            }
            (ipc::Origin::Game, true)
        } else if header.frame_type == frame::TYPE_INVITE_TOKEN {
            let Some(token) = frame::invite_token(&header) else {
                return;
            };
            let now = unix_now();
            let source = self
                .core
                .links()
                .source_of_peer(&peer)
                .map_or(PrefixKey::EMPTY, |key| key.strict);
            if let Some(id) = self.lobby.invites.find_presence(&token, now) {
                presence = id;
                (ipc::Origin::Friend, false)
            } else if let Some(redeemed) = self.lobby.invites.redeem(
                &token,
                &self.core.local_peer().to_bytes(),
                &peer.to_bytes(),
                source,
                now,
                Instant::now(),
            ) {
                self.release_meets();
                confirm = redeemed.confirm;
                (ipc::Origin::Invite, false)
            } else {
                return;
            }
        } else {
            return;
        };
        let route = to_ipc_route(self.core.links().route_of(&peer));
        let events = &self.ipc.conn_events;
        let tasks = &mut self.tasks;
        let opened = self
            .lobby
            .conns
            .accept(peer, origin, presence, route, |conn| spawn_io(conn, stream, events, tasks));
        if let Some(value) = confirm {
            let sent = self
                .lobby
                .conns
                .io(opened.conn)
                .is_ok_and(|io| io.writer.try_send(frame::invite_token_frame(&value)).is_ok());
            if !sent {
                self.lobby.conns.cancel(opened.conn);
                return;
            }
        }
        self.notify_opened(&opened);
        if forward_first {
            let Ok(io) = self.lobby.conns.io(opened.conn) else {
                return;
            };
            let shared = io.shared.clone();
            shared.observe_received(&header);
            let guard = PendingBytesGuard::acquire_unbounded(shared.pending.clone(), first.len());
            self.ipc.out.notify_with_guard(
                ipc::Notification::FrameReceived {
                    connection: opened.conn,
                    frame: &first,
                },
                Some(guard),
            );
        }
    }
}

/// 届いた対局ストリームの最初のフレームを読み、主ループの着信専用チャンネルへ渡す
pub(super) async fn accept_task(
    mut incoming: crate::stream::IncomingStreams,
    inbound: mpsc::Sender<InboundStream>,
    gate: Arc<AcceptGate>,
) {
    let mut workers = JoinSet::new();
    while let Some((peer, mut stream)) = incoming.next().await {
        while workers.try_join_next().is_some() {}
        let Some(permit) = gate.enter(peer) else {
            continue;
        };
        let inbound = inbound.clone();
        workers.spawn(async move {
            let _permit = permit;
            let first = tokio::time::timeout(FIRST_FRAME_TIMEOUT, game::read_frame(&mut stream)).await;
            if let Ok(Ok((bytes, header))) = first {
                // 着信キューが満杯なら待たずに破棄し、未認証着信でタスク滞留・内部通知飢餓を起こさない（M8）
                let _ = inbound.try_send(InboundStream {
                    peer,
                    stream,
                    header,
                    first: bytes,
                });
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 待ちの枠は相手ごとに1件。対局中は相手以外を受け付けない（RAII 許可証の Drop で確実に解放される）
    #[test]
    fn accept_gate_limits_per_peer_and_keeps_the_game_peer() {
        let gate = Arc::new(AcceptGate::default());
        let attacker = PeerId::random();
        let friend = PeerId::random();
        let p_attacker = gate.enter(attacker);
        assert!(p_attacker.is_some());
        assert!(gate.enter(attacker).is_none());
        let p_friend = gate.enter(friend);
        assert!(p_friend.is_some());
        drop(p_attacker);
        let p_attacker2 = gate.enter(attacker);
        assert!(p_attacker2.is_some());
        // 全体の上限
        let others: Vec<PeerId> = (0..MAX_PENDING_STREAMS).map(|_| PeerId::random()).collect();
        let permits: Vec<AcceptPermit> = others.iter().filter_map(|p| gate.enter(*p)).collect();
        assert_eq!(permits.len(), MAX_PENDING_STREAMS.saturating_sub(2));
        drop(permits);
        drop(p_attacker2);
        drop(p_friend);
        // 対局中は相手だけ
        let fresh = Arc::new(AcceptGate::default());
        fresh.set_game_peer(Some(friend));
        assert!(fresh.enter(attacker).is_none());
        assert!(fresh.enter(friend).is_some());
        fresh.set_game_peer(None);
        assert!(fresh.enter(attacker).is_some());
    }

    #[test]
    fn confirmation_must_match_exactly() {
        let expected = [5u8; 32];
        assert!(confirmation_matches(&frame::invite_token_frame(&expected), &expected));
        let mut wrong = expected;
        wrong[31] ^= 1;
        assert!(!confirmation_matches(&frame::invite_token_frame(&wrong), &expected));
        let hello = frame::build(
            frame::TYPE_HELLO,
            0,
            &[0u8; 32],
            vec![sbq_protocol::cbor::Value::bytes(&expected)],
        );
        assert!(!confirmation_matches(&hello, &expected));
        assert!(!confirmation_matches(&[0x00], &expected));
        assert!(!confirmation_matches(&[], &expected));
    }
}
