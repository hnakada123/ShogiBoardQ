//! 対局ストリーム（開く・閉じる・届いたフレームの中継・届いた接続の受け付け。protocol/ipc.md 3章・4章）

use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{Duration, Instant};

use futures::{AsyncReadExt, StreamExt};
use libp2p::swarm::DialError;
use libp2p::{Multiaddr, PeerId, Stream, StreamProtocol};
use sbq_protocol::frame::{self, FrameHeader, GAME_PROTOCOL};
use tokio::sync::mpsc;
use tokio::task::JoinSet;

use super::conns::{ConnIo, Opened, Outbound, Release};
use super::invites::constant_time_eq;
use super::outbound::{self, Step};
use super::{unix_now, PlayerRuntime};
use crate::game::{self, ConnEvent, ConnShared, PendingBytesGuard};
use crate::ipc;
use crate::limits::PeerSlots;

/// 最初のフレームを待つ時間（つなぐ側は開いた直後に送る）
const FIRST_FRAME_TIMEOUT: Duration = Duration::from_secs(5);
/// 合言葉でつなぐ側が、招待した側の確認の値を待つ時間（招待した側は、トークンを照合したらすぐ返す）
const CONFIRM_TIMEOUT: Duration = Duration::from_secs(10);
/// 最初のフレームを待つ届いたストリームの上限（全体）
const MAX_PENDING_STREAMS: usize = 16;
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

/// 主ループへの知らせ（接続を開くタスク・鍵を作るタスク・協力ノードとやり取りするタスクから）
pub(super) enum Internal {
    OutboundOpened {
        conn: u64,
        stream: Stream,
    },
    OutboundFailed {
        conn: u64,
        reason: ipc::CloseReason,
    },
    Inbound {
        peer: PeerId,
        stream: Stream,
        header: FrameHeader,
        first: Vec<u8>,
    },
    InviteReady(super::requests::ReadyInvite),
    CodeKey {
        conn: u64,
        key: Option<[u8; 32]>,
    },
    MeetFetched(super::meets::FetchResult),
    MeetPutDone {
        request_id: String,
        stored: usize,
    },
    MeetGot {
        request_id: String,
        blobs: Vec<Vec<u8>>,
    },
}

/// 開いたストリームの読み書きを始める（受信のタスクと送信のタスク）
fn spawn_io(
    conn: u64,
    stream: Stream,
    events: &mpsc::Sender<ConnEvent>,
    writer_tasks: &mut JoinSet<()>,
) -> ConnIo {
    let (reader, writer) = stream.split();
    let shared = Arc::new(ConnShared::default());
    let (frame_tx, frame_rx) = mpsc::channel(64);
    let reader_task = tokio::spawn(game::reader_task(conn, reader, shared.clone(), events.clone()));
    // 送信のタスクは、送る列（writer）が閉じれば残フレーム送信後に自動終了する（終了時フラッシュのため JoinSet で追跡）
    writer_tasks.spawn(game::writer_task(conn, writer, frame_rx, events.clone()));
    ConnIo::new(frame_tx, shared, reader_task.abort_handle())
}

fn confirmation_matches(first: &[u8], expected: &[u8; 32]) -> bool {
    let Ok(header) = frame::check(first) else {
        return false;
    };
    frame::invite_token(&header).is_some_and(|value| constant_time_eq(&value, expected))
}

async fn confirmed(stream: &mut Stream, expected: &[u8; 32]) -> bool {
    match tokio::time::timeout(CONFIRM_TIMEOUT, game::read_frame(stream)).await {
        Ok(Ok((first, _))) => confirmation_matches(&first, expected),
        _ => false,
    }
}

/// 対局ストリームを開き、招待のトークンを送る（write_frame にも deadline タイムアウトを掛ける）
async fn open_task(
    mut control: libp2p_stream::Control,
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
        self.remember_addrs(peer, &addrs);
        if !connected {
            let opts = libp2p::swarm::dial_opts::DialOpts::peer_id(peer)
                .addresses(addrs)
                .extend_addresses_through_behaviour()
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
        let conn = self.conns.connect(start, Instant::now());
        if let Some(peer) = peer {
            self.advance_opening(&peer);
        }
        conn
    }

    pub(super) fn proceed(&mut self, conn: u64, start: Result<Outbound, ipc::CloseReason>) {
        let peer = start.as_ref().ok().map(|o| o.peer);
        if self.conns.proceed(conn, start, Instant::now()) {
            if let Some(peer) = peer {
                self.advance_opening(&peer);
            }
        }
    }

    pub(super) fn advance_opening(&mut self, peer: &PeerId) {
        for (conn, no_hole_punch) in self.conns.waiting_for(peer) {
            let links = self
                .core
                .links()
                .summary(peer, self.role.uses_direct() && !no_hole_punch, Instant::now());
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
        for peer in self.conns.waiting_peers() {
            self.advance_opening(&peer);
        }
    }

    pub(super) fn give_up_hole_punching(&mut self, peer: &PeerId) {
        self.conns.give_up_hole_punching(peer);
        self.advance_opening(peer);
    }

    pub(super) fn fail_openings_of(&mut self, peer: &PeerId) {
        self.conns.fail_waiting(peer, ipc::CloseReason::Unreachable);
    }

    fn release_opening(&mut self, conn: u64, route: ipc::Route) {
        if let Some(release) = self.conns.release(conn, route) {
            self.tasks
                .spawn(open_task(self.control.clone(), self.internal.clone(), conn, release));
        }
    }

    fn notify_opened(&mut self, opened: &Opened) {
        self.out.notify(ipc::Notification::ConnectionOpened {
            connection: opened.conn,
            peer_id: &opened.peer.to_base58(),
            peer_id_bytes: &opened.peer.to_bytes(),
            route: opened.route,
            direction: opened.direction,
            origin: opened.origin,
            presence: opened.presence,
        });
    }

    fn open_outbound(&mut self, conn: u64, stream: Stream) {
        if !self.conns.is_opening(conn) {
            return;
        }
        let io = spawn_io(conn, stream, &self.conn_events, &mut self.writer_tasks);
        if let Some(opened) = self.conns.open(conn, io) {
            self.notify_opened(&opened);
        }
    }

    pub(super) fn report_closed(&mut self) {
        for closed in self.conns.take_closed() {
            self.out.notify(ipc::Notification::ConnectionClosed {
                connection: closed.conn,
                reason: closed.reason,
            });
        }
    }

    pub(super) fn on_conn_event(&mut self, event: ConnEvent) {
        match event {
            ConnEvent::Frame { conn, frame, guard } => {
                // is_open でない場合は guard がそのまま Drop され pending が自動減算される
                if self.conns.is_open(conn) {
                    self.out.notify_with_guard(
                        ipc::Notification::FrameReceived {
                            connection: conn,
                            frame: &frame,
                        },
                        Some(guard),
                    );
                }
            }
            ConnEvent::Closed { conn, reason } => self.conns.fail(conn, reason),
        }
    }

    pub(super) fn on_internal(&mut self, event: Internal) {
        match event {
            Internal::OutboundOpened { conn, stream } => self.open_outbound(conn, stream),
            Internal::OutboundFailed { conn, reason } => self.conns.fail(conn, reason),
            Internal::Inbound {
                peer,
                stream,
                header,
                first,
            } => self.on_inbound(peer, stream, header, first),
            Internal::InviteReady(ready) => self.on_invite_ready(ready),
            Internal::CodeKey { conn, key } => self.on_code_key(conn, key),
            Internal::MeetFetched(result) => self.on_meet_fetched(result),
            Internal::MeetPutDone { request_id, stored } => {
                self.out.result(&request_id, serde_json::json!({ "stored": stored }));
            }
            Internal::MeetGot { request_id, blobs } => self.on_meet_got(&request_id, &blobs),
        }
    }

    fn on_inbound(&mut self, peer: PeerId, stream: Stream, header: FrameHeader, first: Vec<u8>) {
        if !self.conns.has_room() {
            return;
        }
        let mut presence = 0;
        let mut confirm: Option<[u8; 32]> = None;
        let (origin, forward_first) = if let Some(game_peer) = self.game_peer {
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
                .map(|key| key.strict.clone())
                .unwrap_or_default();
            if let Some(id) = self.presences.find(&token, now) {
                presence = id;
                (ipc::Origin::Friend, false)
            } else if let Some(redeemed) = self.invites.redeem(
                &token,
                &self.core.local_peer().to_bytes(),
                &peer.to_bytes(),
                &source,
                now,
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
        let route = self.core.links().route_of(&peer);
        let events = &self.conn_events;
        let writer_tasks = &mut self.writer_tasks;
        let opened = self
            .conns
            .accept(peer, origin, presence, route, |conn| spawn_io(conn, stream, events, writer_tasks));
        if let Some(value) = confirm {
            let sent = self
                .conns
                .io(opened.conn)
                .is_ok_and(|io| io.writer.try_send(frame::invite_token_frame(&value)).is_ok());
            if !sent {
                self.conns.cancel(opened.conn);
                return;
            }
        }
        self.notify_opened(&opened);
        if forward_first {
            let Ok(io) = self.conns.io(opened.conn) else {
                return;
            };
            let shared = io.shared.clone();
            shared.observe_received(&header);
            let guard = PendingBytesGuard::acquire_unbounded(shared.pending.clone(), first.len());
            self.out.notify_with_guard(
                ipc::Notification::FrameReceived {
                    connection: opened.conn,
                    frame: &first,
                },
                Some(guard),
            );
        }
    }
}

/// 届いた対局ストリームの最初のフレームを読み、主ループへ渡す
pub(super) async fn accept_task(
    mut incoming: libp2p_stream::IncomingStreams,
    internal: mpsc::Sender<Internal>,
    gate: Arc<AcceptGate>,
) {
    let mut workers = JoinSet::new();
    while let Some((peer, mut stream)) = incoming.next().await {
        while workers.try_join_next().is_some() {}
        let Some(permit) = gate.enter(peer) else {
            continue;
        };
        let internal = internal.clone();
        workers.spawn(async move {
            let first = tokio::time::timeout(FIRST_FRAME_TIMEOUT, game::read_frame(&mut stream)).await;
            // 最初のフレーム読み取り完了直後に許可証を解放する（内部チャンネル送信を待たない）
            drop(permit);
            if let Ok(Ok((bytes, header))) = first {
                let _ = internal
                    .send(Internal::Inbound {
                        peer,
                        stream,
                        header,
                        first: bytes,
                    })
                    .await;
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
