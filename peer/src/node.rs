//! 対局・UI側から使うプレイヤー通信プロセス（PlayerRuntime）
//!
//! 共通の接続・アドレス基盤は `core::PeerCore` に置き、プレイヤー固有の役割ごとに分ける:
//! 要求の処理（requests）、Swarm の出来事（events）、対局ストリーム（streams）、
//! 対局ストリームの接続段階（conns）、相手との接続（peerlinks）、開く接続の選び方（outbound）、
//! 作った招待（invites）、中継の予約（reservations）、同じ LAN の合言葉（codes）、
//! 協力ノードを使う合言葉（meets）。

use std::collections::HashMap;
use std::process::ExitCode;
use std::sync::Arc;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use futures::StreamExt;
use libp2p::identity::Keypair;
use libp2p::{Multiaddr, PeerId, StreamProtocol, Swarm};
use sbq_peer_sandbox::SandboxReport;
use sbq_protocol::frame::GAME_PROTOCOL;
use sbq_protocol::network;
use tokio::sync::{mpsc, Semaphore};
use tokio::task::JoinSet;

use crate::addr::{self, AddrPolicy};
use crate::game::ConnEvent;
use crate::ipc::{
    self, ErrorCode, IpcError, Method, Out, Request, Response, StdinEvent, OUT_CHANNEL_CAPACITY,
};
use crate::listen;
use crate::swarm::{self, PlayerBehaviour, PlayerSwarmOptions, Role};

pub(crate) mod circuits;
mod codes;
mod conns;
pub(crate) mod core;
mod events;
mod internal;
mod invites;
mod meets;
mod outbound;
pub(crate) mod peerlinks;
mod presences;
mod requests;
mod reservations;
mod streams;

use self::core::PeerCore;
use self::internal::{InboundStream, Internal};

/// 宛先を覚えるピアの上限
const MAX_ADDR_BOOK_PEERS: usize = 64;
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

/// ビルドの使用期限を過ぎたか
pub fn build_expired(now: u64) -> bool {
    let lifetime = network::BUILD_LIFETIME_DAYS.saturating_mul(86_400);
    now > build_unix().saturating_add(lifetime)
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
    invites: invites::Invites,
    presences: presences::Presences,
    invite_epoch: u64,
    meets: meets::Meets,
    game_peer: Option<PeerId>,
    accept_gate: Arc<streams::AcceptGate>,
    addr_book: HashMap<PeerId, Vec<Multiaddr>>,
    reservations: reservations::Reservations,
    reachability: ipc::Reachability,
    last_status: Option<ipc::NetworkStatus>,
    last_second: Instant,
    shutting_down: bool,
    /// バックグラウンドタスク（accept / open / meet / KDF）の一元管理
    tasks: JoinSet<()>,
    /// 送信タスク（終了時にキュー済み ABORT フレーム等を流し切る）
    writer_tasks: JoinSet<()>,
    /// 協力ノードの待ち合わせ削除タスク（終了時に短時間だけ完了を待つ）
    delete_tasks: JoinSet<()>,
    pending_streams: Option<(
        mpsc::Receiver<ConnEvent>,
        mpsc::Receiver<Internal>,
        mpsc::Receiver<InboundStream>,
    )>,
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
    mut out: Out,
    req_rx: &mut mpsc::Receiver<StdinEvent>,
) -> (ExitCode, Out) {
    // hello
    let hello = match req_rx.recv().await {
        Some(StdinEvent::Request(r)) => r,
        Some(StdinEvent::Eof) | None => return (ExitCode::SUCCESS, out),
        Some(StdinEvent::Violation) => return (ExitCode::from(2), out),
    };
    out.set_generation(&hello.generation);
    match ipc::params::<ipc::HelloParams>(&hello) {
        Ok(_) => out.result(
            &hello.request_id,
            Response::Hello {
                peer_version: env!("CARGO_PKG_VERSION"),
                ipc_version: ipc::IPC_VERSION,
                sandbox: report.to_json(),
            },
        ),
        Err(e) => out.error(&hello.request_id, &e),
    }
    if !out.drain().await {
        return (ExitCode::SUCCESS, out);
    }

    // start（hello の後、start が来るまで待機）
    let mut runtime = loop {
        match req_rx.recv().await {
            Some(StdinEvent::Request(request)) => match request.method {
                Method::Start => match PlayerRuntime::prepare(&request) {
                    Ok(prepared) => break PlayerRuntime::from_prepared(prepared, out, &request.request_id),
                    Err(e) => {
                        out.error(&request.request_id, &e);
                        if !out.drain().await {
                            return (ExitCode::SUCCESS, out);
                        }
                    }
                },
                Method::Shutdown => {
                    out.result(&request.request_id, Response::Empty);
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
                }
            },
            Some(StdinEvent::Eof) | None => return (ExitCode::SUCCESS, out),
            Some(StdinEvent::Violation) => return (ExitCode::from(2), out),
        }
    };

    let exit_code = runtime.run_loop(req_rx).await;
    // ランタイムが保持する Out を親へ戻して最終フラッシュさせる
    (exit_code, runtime.into_out())
}

struct PreparedRuntime {
    core: PeerCore,
    swarm: Swarm<PlayerBehaviour>,
    role: Role,
    control: libp2p_stream::Control,
    conn_events: mpsc::Sender<ConnEvent>,
    internal: mpsc::Sender<Internal>,
    accept_gate: Arc<streams::AcceptGate>,
    tasks: JoinSet<()>,
    pending_streams: (
        mpsc::Receiver<ConnEvent>,
        mpsc::Receiver<Internal>,
        mpsc::Receiver<InboundStream>,
    ),
}

impl PlayerRuntime {
    fn from_prepared(prepared: PreparedRuntime, mut out: Out, request_id: &str) -> PlayerRuntime {
        out.result(
            request_id,
            Response::Start {
                peer_id: prepared.core.local_peer().to_base58(),
                peer_id_bytes: prepared.core.local_peer().to_bytes(),
                network_id: prepared.core.network_id(),
                profile: prepared.core.spec().profile.name(),
            },
        );

        PlayerRuntime {
            core: prepared.core,
            swarm: prepared.swarm,
            out,
            role: prepared.role,
            control: prepared.control,
            conn_events: prepared.conn_events,
            internal: prepared.internal,
            kdf_limit: Arc::new(Semaphore::new(MAX_CONCURRENT_KDF)),
            conns: conns::Conns::default(),
            invites: invites::Invites::default(),
            presences: presences::Presences::default(),
            invite_epoch: 0,
            meets: meets::Meets::default(),
            game_peer: None,
            accept_gate: prepared.accept_gate,
            addr_book: HashMap::new(),
            reservations: reservations::Reservations::default(),
            reachability: ipc::Reachability::Unknown,
            last_status: None,
            last_second: Instant::now(),
            shutting_down: false,
            tasks: prepared.tasks,
            writer_tasks: JoinSet::new(),
            delete_tasks: JoinSet::new(),
            pending_streams: Some(prepared.pending_streams),
        }
    }

    fn prepare(request: &Request) -> Result<PreparedRuntime, IpcError> {
        let p: ipc::StartParams = ipc::params(request)?;
        if !network::is_valid_name(&p.network_name) {
            return Err(IpcError::invalid_request("invalid networkName"));
        }
        let spec = network::find(&p.network_name)
            .ok_or_else(|| IpcError::new(ErrorCode::NetworkNotAllowed, "network not allowed"))?;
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

        let opened = listen::open(&mut swarm, listen::candidates(spec.profile), listen::Source::Candidates);
        if opened.listening == 0 {
            return Err(IpcError::new(ErrorCode::Internal, "could not listen"));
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

        Ok(PreparedRuntime {
            core,
            swarm,
            role,
            control,
            conn_events: conn_tx,
            internal: internal_tx,
            accept_gate,
            tasks,
            pending_streams: (conn_rx, internal_rx, inbound_rx),
        })
    }

    fn into_out(self) -> Out {
        self.out
    }

    /// ピアの宛先を覚える（重複を除き、上限まで）
    pub(super) fn remember_addrs(&mut self, peer: PeerId, addrs: &[Multiaddr]) {
        if addrs.is_empty() || (!self.addr_book.contains_key(&peer) && self.addr_book.len() >= MAX_ADDR_BOOK_PEERS) {
            return;
        }
        let known = self.addr_book.entry(peer).or_default();
        for a in addrs {
            if known.len() >= addr::MAX_ADDRS_PER_PEER {
                break;
            }
            if !known.contains(a) {
                known.push(a.clone());
            }
        }
    }

    /// 完了済みのバックグラウンドタスクを回収してメモリ蓄積を防ぐ
    fn reap_finished_tasks(&mut self) {
        while self.tasks.try_join_next().is_some() {}
        while self.writer_tasks.try_join_next().is_some() {}
        while self.delete_tasks.try_join_next().is_some() {}
    }

    /// 主ループ。shutdown・EOF・違反・標準出力閉鎖のいずれも構造化 ExitCode で返る
    async fn run_loop(&mut self, req_rx: &mut mpsc::Receiver<StdinEvent>) -> ExitCode {
        let Some((mut conn_events, mut internal, mut inbound)) = self.pending_streams.take() else {
            return ExitCode::SUCCESS;
        };
        if !self.out.drain().await {
            return ExitCode::SUCCESS;
        }
        let mut tick = tokio::time::interval(Duration::from_millis(250));
        let exit_code = loop {
            self.reap_finished_tasks();
            let frame_ready = self.out.has_frame_capacity();
            tokio::select! {
                event = self.swarm.select_next_some() => self.on_swarm_event(event),
                stdin_event = req_rx.recv() => match stdin_event {
                    Some(StdinEvent::Request(r)) => self.on_request(r),
                    Some(StdinEvent::Eof) | None => break ExitCode::SUCCESS,
                    Some(StdinEvent::Violation) => break ExitCode::from(2),
                },
                Some(event) = conn_events.recv(), if frame_ready => self.on_conn_event(event),
                Some(event) = internal.recv() => self.on_internal(event),
                Some(stream) = inbound.recv() => self.on_inbound_stream(stream),
                _ = tick.tick() => self.on_tick(),
            }
            // 閉じた接続を知らせる（つなぎ始められなかった接続は、番号を返す応答の後になる）
            self.report_closed();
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
            self.writer_tasks.abort_all();
            self.delete_tasks.abort_all();
            self.conns.clear();
        }
        exit_code
    }

    /// 正常終了時のグレースフルドレイン:
    /// 送信キューに積まれたフレーム（ABORT 等）と協力ノードの待ち合わせ削除を Swarm 駆動下で流し切る
    async fn graceful_shutdown(&mut self) {
        self.presences.clear();
        self.invalidate_invites();
        // 全接続の writer チャンネルを閉じ、reader タスクを停止する（writer_task は残フレーム送信後に自動終了）
        self.conns.clear();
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

    fn on_tick(&mut self) {
        // 期限を過ぎた接続（引き取り待ち・合言葉の宛先へのダイヤル・開く接続を待つ間）を閉じ、
        // 直接の接続を待つ時間が過ぎた対局ストリームを開く
        self.conns.expire(Instant::now());
        self.advance_all_openings();
        if self.last_second.elapsed() < Duration::from_secs(1) {
            return;
        }
        self.last_second = Instant::now();
        self.invites.expire(unix_now());
        self.presences.expire(unix_now());
        self.release_meets();
        // 断られた・失われた中継の予約を頼み直す（協力ノードとつながっている間）
        for peer in self.reservations.due(Instant::now()) {
            if self.core.links().contains(&peer) {
                self.request_reservation(peer);
            }
        }
        self.emit_status();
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
