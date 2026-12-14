//! 対局・UI側から使うプレイヤー通信プロセス（PlayerRuntime）
//!
//! ライフサイクルを `SessionPhase`（`AwaitingHello` -> `AwaitingStart` -> `Running`）で明示し、
//! 主ループは各サブシステムの次回期限（`next_deadline`）に基づく `sleep_until` イベント駆動で動作する。

use std::collections::HashMap;
use std::process::ExitCode;
use std::sync::Arc;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use futures::StreamExt;
use libp2p::identity::Keypair;
use libp2p::{PeerId, StreamProtocol, Swarm};
use sbq_peer_sandbox::SandboxReport;
use sbq_protocol::frame::GAME_PROTOCOL;
use sbq_protocol::network;
use tokio::sync::{mpsc, Semaphore};
use tokio::task::{AbortHandle, JoinSet};

use crate::addr::AddrPolicy;
use crate::core::peerlinks::LinkRoute;
use crate::core::PeerCore;
use crate::listen;
use crate::swarm::Role;

mod addr_book;
mod codes;
mod conns;
mod events;
mod game;
mod internal;
mod invites;
mod ipc;
mod ipc_types_generated;
mod meet_client;
mod meets;
mod outbound;
mod presences;
mod requests;
mod reservations;
mod streams;
mod swarm;

use self::addr_book::AddrBook;
use self::game::ConnEvent;
use self::internal::{InboundStream, Internal};
use self::invites::InviteManager;
use self::ipc::{
    Command, ErrorCode, IpcError, Method, Out, Response, StartParams, StdinEvent, OUT_CHANNEL_CAPACITY,
};
use self::outbound::HOLE_PUNCH_WAIT;
use self::swarm::{PlayerBehaviour, PlayerSwarmOptions};

/// IPC リクエスト受信キューの容量
const REQ_CHANNEL_CAPACITY: usize = 64;
/// 接続タスクからのフレーム/クローズ通知キューの容量
const CONN_EVENT_CHANNEL_CAPACITY: usize = 128;
/// バックグラウンドタスクからの内部通知キューの容量
const INTERNAL_CHANNEL_CAPACITY: usize = 128;
/// 同時に走らせる Argon2id 鍵導出の上限（1件 64 MiB のため同時実行数を制限）
const MAX_CONCURRENT_KDF: usize = 2;
/// 終了時に未送信フレームや待ち合わせ削除を流し切る最大待ち時間
const SHUTDOWN_DRAIN_TIMEOUT: Duration = Duration::from_millis(500);

/// UNIX 秒
pub fn unix_now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

/// ビルドした時刻（build.rs）
fn build_unix() -> u64 {
    env!("SBQ_PEER_BUILD_UNIX").parse().unwrap_or(0)
}

/// 共有基盤の経路（`LinkRoute`）をプレイヤー IPC の `Route` へ変換する
pub(super) fn to_ipc_route(route: LinkRoute) -> ipc::Route {
    match route {
        LinkRoute::Direct => ipc::Route::Direct,
        LinkRoute::Relay => ipc::Route::Relay,
    }
}

/// 同時実行数を制限しつつ Argon2id 鍵導出などを blocking スレッドプールで実行する
pub(super) async fn run_kdf<T, F>(kdf_limit: &Semaphore, f: F) -> Option<T>
where
    T: Send + 'static,
    F: FnOnce() -> Option<T> + Send + 'static,
{
    let _permit = kdf_limit.acquire().await.ok()?;
    tokio::task::spawn_blocking(f).await.ok().flatten()
}

/// ビルドの使用期限を過ぎたか
pub fn build_expired(now: u64) -> bool {
    let lifetime = network::BUILD_LIFETIME_DAYS.saturating_mul(86_400);
    now > build_unix().saturating_add(lifetime)
}

/// 主ループ用受信チャンネル束（`PlayerRuntime::create` から直接 `run_loop` へ渡す）
struct RuntimeChannels {
    conn_events: mpsc::Receiver<ConnEvent>,
    internal: mpsc::Receiver<Internal>,
    inbound: mpsc::Receiver<InboundStream>,
}

/// プレイヤー通信プロセスの実行状態（全フィールド非公開）
pub(crate) struct PlayerRuntime {
    core: PeerCore,
    swarm: Swarm<PlayerBehaviour>,
    out: Out,
    role: Role,
    control: libp2p_stream::Control,
    conn_events: mpsc::Sender<ConnEvent>,
    internal: mpsc::Sender<Internal>,
    kdf_limit: Arc<Semaphore>,
    conns: conns::Conns,
    invites: InviteManager,
    meets: meets::Meets,
    game_peer: Option<PeerId>,
    accept_gate: Arc<streams::AcceptGate>,
    addr_book: AddrBook,
    reservations: reservations::Reservations,
    reachability: ipc::Reachability,
    last_status: Option<ipc::NetworkStatus>,
    shutting_down: bool,
    /// バックグラウンドタスク（accept / open / meet / KDF）の一元管理
    tasks: JoinSet<()>,
    /// 接続 ID ごとの進行中タスク中断ハンドル（closeConnection で即時キャンセル）
    conn_tasks: HashMap<u64, AbortHandle>,
    /// 送信タスク（終了時にキュー済み ABORT フレーム等を流し切る）
    writer_tasks: JoinSet<()>,
    /// 協力ノードの待ち合わせ削除タスク（終了時に短時間だけ完了を待つ）
    delete_tasks: JoinSet<()>,
}

/// セッション開始フェーズ（`PreparedRuntime` や `pending_streams: Option<...>` を廃止）
enum SessionPhase {
    AwaitingHello { report: SandboxReport, out: Out },
    AwaitingStart { out: Out },
    Running { runtime: Box<PlayerRuntime>, channels: RuntimeChannels },
}

/// 標準入力を読み続けるタスク。終端・違反もチャンネル経由で主ループへ伝え、タスク内で exit しない
async fn stdin_task(tx: mpsc::Sender<StdinEvent>) {
    let mut stdin = tokio::io::stdin();
    let mut generation: Option<String> = None;
    loop {
        let body = match ipc::read_message(&mut stdin).await {
            Ok(b) => b,
            Err(ipc::ReadError::Eof) => {
                let _ = tx.send(StdinEvent::Eof).await;
                return;
            }
            Err(ipc::ReadError::Violation(reason)) => {
                eprintln!("shogiboardq-peer: IPC violation: {reason}");
                let _ = tx.send(StdinEvent::Violation).await;
                return;
            }
        };
        let request = match ipc::parse_request(&body, generation.as_deref()) {
            Ok(r) => r,
            Err(reason) => {
                eprintln!("shogiboardq-peer: IPC violation: {reason}");
                let _ = tx.send(StdinEvent::Violation).await;
                return;
            }
        };
        if generation.is_none() {
            if request.method != Method::Hello {
                eprintln!("shogiboardq-peer: IPC violation: the first request must be hello");
                let _ = tx.send(StdinEvent::Violation).await;
                return;
            }
            generation = Some(request.generation.clone());
        }
        if tx.send(StdinEvent::Request(request)).await.is_err() {
            return;
        }
    }
}

/// IPC で動かす（標準入力を読む前に権限の制限を掛け終えていること）
pub async fn run(report: SandboxReport) -> ExitCode {
    let (out_tx, out_rx) = mpsc::channel(OUT_CHANNEL_CAPACITY);
    let writer_handle = tokio::spawn(ipc::writer_task(tokio::io::stdout(), out_rx));
    let out = Out::new(out_tx);
    let (req_tx, mut req_rx) = mpsc::channel(REQ_CHANNEL_CAPACITY);
    let stdin_handle = tokio::spawn(stdin_task(req_tx));

    let (code, mut out) = run_session(report, out, &mut req_rx).await;

    // 送信キューへ積まれた応答をすべて標準出力へ流し切る
    if code == ExitCode::SUCCESS {
        let _ = out.drain().await;
    }
    drop(out);
    stdin_handle.abort();
    let _ = writer_handle.await;
    code
}

async fn run_session(
    report: SandboxReport,
    out: Out,
    req_rx: &mut mpsc::Receiver<StdinEvent>,
) -> (ExitCode, Out) {
    let mut phase = SessionPhase::AwaitingHello { report, out };
    loop {
        match phase {
            SessionPhase::AwaitingHello { report, mut out } => {
                let hello = match req_rx.recv().await {
                    Some(StdinEvent::Request(r)) => r,
                    Some(StdinEvent::Eof) | None => return (ExitCode::SUCCESS, out),
                    Some(StdinEvent::Violation) => return (ExitCode::from(2), out),
                };
                out.set_generation(&hello.generation);
                match hello.command {
                    Ok(Command::Hello(_)) => out.result(
                        &hello.request_id,
                        Response::Hello {
                            peer_version: env!("CARGO_PKG_VERSION"),
                            ipc_version: ipc::IPC_VERSION,
                            sandbox: report,
                        },
                    ),
                    Ok(_) => out.error(
                        &hello.request_id,
                        &IpcError::new(ErrorCode::InvalidState, "hello must be first"),
                    ),
                    Err(e) => out.error(&hello.request_id, &e),
                }
                if !out.drain().await {
                    return (ExitCode::SUCCESS, out);
                }
                phase = SessionPhase::AwaitingStart { out };
            }
            SessionPhase::AwaitingStart { mut out } => {
                let request = match req_rx.recv().await {
                    Some(StdinEvent::Request(r)) => r,
                    Some(StdinEvent::Eof) | None => return (ExitCode::SUCCESS, out),
                    Some(StdinEvent::Violation) => return (ExitCode::from(2), out),
                };
                match request.method {
                    Method::Start => match request.command {
                        Ok(Command::Start(params)) => match PlayerRuntime::create(params, &mut out, &request.request_id)
                        {
                            Ok(builder) => {
                                let (runtime, channels) = builder.finish(out);
                                phase = SessionPhase::Running {
                                    runtime: Box::new(runtime),
                                    channels,
                                };
                            }
                            Err(e) => {
                                out.error(&request.request_id, &e);
                                if !out.drain().await {
                                    return (ExitCode::SUCCESS, out);
                                }
                                phase = SessionPhase::AwaitingStart { out };
                            }
                        },
                        Err(e) => {
                            out.error(&request.request_id, &e);
                            if !out.drain().await {
                                return (ExitCode::SUCCESS, out);
                            }
                            phase = SessionPhase::AwaitingStart { out };
                        }
                        Ok(_) => {
                            out.error(&request.request_id, &IpcError::invalid_request("invalid params"));
                            if !out.drain().await {
                                return (ExitCode::SUCCESS, out);
                            }
                            phase = SessionPhase::AwaitingStart { out };
                        }
                    },
                    Method::Shutdown => {
                        match request.command {
                            Ok(Command::Shutdown) => out.result(&request.request_id, Response::Empty),
                            Err(e) => out.error(&request.request_id, &e),
                            Ok(_) => out.error(&request.request_id, &IpcError::invalid_request("invalid params")),
                        }
                        let _ = out.drain().await;
                        return (ExitCode::SUCCESS, out);
                    }
                    _ => {
                        out.error(
                            &request.request_id,
                            &IpcError::new(ErrorCode::InvalidState, "start has not been called"),
                        );
                        if !out.drain().await {
                            return (ExitCode::SUCCESS, out);
                        }
                        phase = SessionPhase::AwaitingStart { out };
                    }
                }
            }
            SessionPhase::Running { mut runtime, channels } => {
                let exit_code = runtime.run_loop(req_rx, channels).await;
                return (exit_code, runtime.into_out());
            }
        }
    }
}

/// `PlayerRuntime::create` が検証・Swarm 構築を完了した後で `Out` を受け取るビルダー（大きな Err 型の回避）
struct BuiltRuntime {
    core: PeerCore,
    swarm: Swarm<PlayerBehaviour>,
    role: Role,
    control: libp2p_stream::Control,
    conn_events: mpsc::Sender<ConnEvent>,
    internal: mpsc::Sender<Internal>,
    accept_gate: Arc<streams::AcceptGate>,
    tasks: JoinSet<()>,
    channels: RuntimeChannels,
}

impl BuiltRuntime {
    fn finish(self, out: Out) -> (PlayerRuntime, RuntimeChannels) {
        let runtime = PlayerRuntime {
            core: self.core,
            swarm: self.swarm,
            out,
            role: self.role,
            control: self.control,
            conn_events: self.conn_events,
            internal: self.internal,
            kdf_limit: Arc::new(Semaphore::new(MAX_CONCURRENT_KDF)),
            conns: conns::Conns::default(),
            invites: InviteManager::default(),
            meets: meets::Meets::default(),
            game_peer: None,
            accept_gate: self.accept_gate,
            addr_book: AddrBook::default(),
            reservations: reservations::Reservations::default(),
            reachability: ipc::Reachability::Unknown,
            last_status: None,
            shutting_down: false,
            tasks: self.tasks,
            conn_tasks: HashMap::new(),
            writer_tasks: JoinSet::new(),
            delete_tasks: JoinSet::new(),
        };
        (runtime, self.channels)
    }
}

impl PlayerRuntime {
    fn create(p: StartParams, out: &mut Out, request_id: &str) -> Result<BuiltRuntime, IpcError> {
        if !network::is_valid_name(&p.network_name) {
            return Err(IpcError::invalid_request("invalid networkName"));
        }
        let Some(spec) = network::find(&p.network_name) else {
            return Err(IpcError::new(ErrorCode::NetworkNotAllowed, "network not allowed"));
        };
        if spec.expires_with_build && build_expired(unix_now()) {
            return Err(IpcError::new(ErrorCode::BuildExpired, "this build has expired"));
        }
        if p.bootstrap.len() > ipc::MAX_BOOTSTRAP {
            return Err(IpcError::invalid_request("too many addresses"));
        }
        let keypair = Keypair::generate_ed25519();
        let local_peer = keypair.public().to_peer_id();
        let role = Role::Player {
            relay_only: p.relay_only,
        };
        let policy = Arc::new(AddrPolicy::new(spec.profile, p.relay_only));
        let mut swarm = swarm::build_player(PlayerSwarmOptions {
            keypair,
            policy: policy.clone(),
            relay_only: p.relay_only,
            profile: spec.profile,
        })
        .map_err(|e| IpcError::new(ErrorCode::Internal, e))?;

        // 「直接接続を使わない」ときはローカル待受ソケット自体を開かない（M-2）
        if !p.relay_only {
            let opened = listen::open(&mut swarm, listen::candidates(spec.profile), listen::Source::Candidates);
            if opened.listening == 0 {
                return Err(IpcError::new(ErrorCode::Internal, "could not listen"));
            }
        }

        let (conn_tx, conn_rx) = mpsc::channel(CONN_EVENT_CHANNEL_CAPACITY);
        let (internal_tx, internal_rx) = mpsc::channel(INTERNAL_CHANNEL_CAPACITY);
        let (inbound_tx, inbound_rx) = mpsc::channel(streams::MAX_PENDING_STREAMS);
        let mut control = swarm.behaviour().game.new_control();
        let accept_gate = Arc::new(streams::AcceptGate::default());
        let incoming = control
            .accept(StreamProtocol::new(GAME_PROTOCOL))
            .map_err(|e| IpcError::new(ErrorCode::Internal, e.to_string()))?;

        let mut tasks = JoinSet::new();
        tasks.spawn(streams::accept_task(incoming, inbound_tx, accept_gate.clone()));

        let mut core = PeerCore::new(local_peer, spec, policy);
        core.connect_nodes(&mut swarm, &p.bootstrap);

        out.result(
            request_id,
            Response::Start {
                peer_id: core.local_peer().to_base58(),
                peer_id_bytes: core.local_peer().to_bytes(),
                network_id: core.network_id(),
                profile: core.spec().profile.name(),
            },
        );

        let channels = RuntimeChannels {
            conn_events: conn_rx,
            internal: internal_rx,
            inbound: inbound_rx,
        };
        Ok(BuiltRuntime {
            core,
            swarm,
            role,
            control,
            conn_events: conn_tx,
            internal: internal_tx,
            accept_gate,
            tasks,
            channels,
        })
    }

    fn into_out(self) -> Out {
        self.out
    }

    /// 接続 ID に対応する進行中タスクを登録（既存があれば先に中断）
    pub(super) fn track_conn_task(&mut self, conn: u64, handle: AbortHandle) {
        if let Some(prev) = self.conn_tasks.insert(conn, handle) {
            prev.abort();
        }
    }

    /// 接続 ID に紐づく進行中タスクを即時中断する
    pub(super) fn abort_conn_task(&mut self, conn: u64) {
        if let Some(handle) = self.conn_tasks.remove(&conn) {
            handle.abort();
        }
    }

    /// 完了済みのバックグラウンドタスクを回収してメモリ蓄積を防ぐ
    fn reap_finished_tasks(&mut self) {
        while self.tasks.try_join_next().is_some() {}
        while self.writer_tasks.try_join_next().is_some() {}
        while self.delete_tasks.try_join_next().is_some() {}
        self.conn_tasks.retain(|_, handle| !handle.is_finished());
    }

    /// 各サブシステムの次回期限の最小値を計算する（イベント駆動タイマー。待機中 250ms ポーリングを撤廃）
    fn next_deadline(&self, now_mono: Instant, now_unix: u64) -> Option<Instant> {
        let mut earliest: Option<Instant> = self.conns.next_deadline();
        let mut consider = |t: Instant| {
            earliest = Some(earliest.map_or(t, |cur| cur.min(t)));
        };

        // 穴あけ待機中の中継接続について、HOLE_PUNCH_WAIT 経過時刻を期限に積む
        if self.role.uses_direct() {
            for peer in self.conns.waiting_hole_punch_peers() {
                if let Some(since) = self.core.links().oldest_relayed_only_since(&peer) {
                    consider(since.checked_add(HOLE_PUNCH_WAIT).unwrap_or(now_mono));
                }
            }
        }

        // 招待・在席の知らせの最短失効時刻
        if let Some(expiry) = self.invites.next_expiry_at(now_mono, now_unix) {
            consider(expiry);
        }

        // 協力ノードとの接続が生きている中継予約の再試行時刻
        if let Some(retry) = self.reservations.next_retry_at(|peer| self.core.links().contains(peer)) {
            consider(retry);
        }

        earliest
    }

    /// 主ループ。イベント駆動（`sleep_until(next_deadline)`）で動作し、構造化 ExitCode で返る
    async fn run_loop(
        &mut self,
        req_rx: &mut mpsc::Receiver<StdinEvent>,
        mut channels: RuntimeChannels,
    ) -> ExitCode {
        self.emit_status();
        if !self.out.drain().await {
            return ExitCode::SUCCESS;
        }
        let exit_code = loop {
            self.reap_finished_tasks();
            let frame_ready = self.out.has_frame_capacity();
            let next_wake = self.next_deadline(Instant::now(), unix_now());
            let timer = async {
                match next_wake {
                    Some(at) => tokio::time::sleep_until(tokio::time::Instant::from_std(at)).await,
                    None => std::future::pending::<()>().await,
                }
            };
            tokio::select! {
                event = self.swarm.select_next_some() => self.on_swarm_event(event),
                stdin_event = req_rx.recv() => match stdin_event {
                    Some(StdinEvent::Request(r)) => self.on_request(r),
                    Some(StdinEvent::Eof) | None => break ExitCode::SUCCESS,
                    Some(StdinEvent::Violation) => break ExitCode::from(2),
                },
                Some(event) = channels.conn_events.recv(), if frame_ready => self.on_conn_event(event),
                Some(event) = channels.internal.recv() => self.on_internal(event),
                Some(stream) = channels.inbound.recv() => self.on_inbound_stream(stream),
                _ = timer => self.on_deadlines(),
            }
            // 閉じた接続を知らせ、ネットワーク状態変化は即座に通知する
            self.report_closed();
            self.emit_status();
            if !self.out.drain().await || self.out.is_closed() {
                break ExitCode::SUCCESS;
            }
            if self.shutting_down {
                break ExitCode::SUCCESS;
            }
        };

        if exit_code == ExitCode::SUCCESS {
            self.graceful_shutdown().await;
        } else {
            self.tasks.abort_all();
            self.conn_tasks.clear();
            self.writer_tasks.abort_all();
            self.delete_tasks.abort_all();
            self.conns.clear();
        }
        exit_code
    }

    /// 正常終了時のグレースフルドレイン
    async fn graceful_shutdown(&mut self) {
        self.invites.clear_presences();
        self.invalidate_invites();
        self.conns.clear();
        self.conn_tasks.clear();
        self.tasks.abort_all();
        self.reap_finished_tasks();
        if !self.writer_tasks.is_empty() || !self.delete_tasks.is_empty() {
            let now = tokio::time::Instant::now();
            let deadline = now.checked_add(SHUTDOWN_DRAIN_TIMEOUT).unwrap_or(now);
            while !self.writer_tasks.is_empty() || !self.delete_tasks.is_empty() {
                tokio::select! {
                    _ = tokio::time::sleep_until(deadline) => break,
                    _ = self.swarm.select_next_some() => {}
                    Some(_) = self.writer_tasks.join_next(), if !self.writer_tasks.is_empty() => {}
                    Some(_) = self.delete_tasks.join_next(), if !self.delete_tasks.is_empty() => {}
                }
            }
        }
        self.writer_tasks.abort_all();
        self.delete_tasks.abort_all();
    }

    fn on_internal(&mut self, event: Internal) {
        match event {
            Internal::OutboundOpened { conn, stream } => self.open_outbound(conn, stream),
            Internal::OutboundFailed { conn, reason } => {
                self.conn_tasks.remove(&conn);
                self.conns.fail(conn, reason);
            }
            Internal::InviteReady(ready) => self.on_invite_ready(ready),
            Internal::CodeKey { conn, key } => self.on_code_key(conn, key),
            Internal::MeetFetched(result) => self.on_meet_fetched(result),
            Internal::MeetPutDone { request_id, stored } => {
                self.out.result(&request_id, ipc::Response::MeetStored { stored });
            }
            Internal::MeetGot { request_id, blobs } => self.on_meet_got(&request_id, blobs),
        }
    }

    fn on_deadlines(&mut self) {
        let now_mono = Instant::now();
        let now_unix = unix_now();
        self.conns.expire(now_mono);
        self.advance_all_openings();
        self.invites.expire(now_unix);
        self.release_meets();
        for peer in self.reservations.due(now_mono) {
            if self.core.links().contains(&peer) {
                self.request_reservation(peer);
            }
        }
    }

    fn emit_status(&mut self) {
        let connected = self.core.links().peer_count();
        let state = if connected > 0 || (self.core.bootstrap().is_empty() && !self.core.listen_addrs().is_empty()) {
            ipc::NetworkState::Online
        } else if !self.core.bootstrap().is_empty() {
            ipc::NetworkState::Connecting
        } else {
            ipc::NetworkState::Offline
        };
        let status = ipc::NetworkStatus {
            state,
            connected_peers: connected,
            reachability: self.reachability,
            relay_reservations: self.reservations.accepted_count(),
            meet_nodes: self.meets.nodes.len(),
        };
        if self.last_status != Some(status) {
            self.out.notify_status(status);
            self.last_status = Some(status);
        }
    }
}
