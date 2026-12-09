//! 協力ノード（--service。protocol/ipc.md 7章）
//!
//! プレイヤー用の IPC・招待・対局ストリームを一切持たず、専用の `ServiceBehaviour` + `ServiceRuntime` だけで動作する。

pub(crate) mod circuits;

use std::fmt;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::sync::Arc;
use std::time::{Duration, Instant};

use futures::StreamExt;
use libp2p::core::ConnectedPoint;
use libp2p::identity::Keypair;
use libp2p::swarm::SwarmEvent;
use libp2p::{identify, ping, relay, Multiaddr, StreamProtocol, Swarm};
use rand::RngCore;
use sbq_peer_sandbox as sandbox;
use sbq_protocol::meet::MEET_PROTOCOL;
use sbq_protocol::network::{self, NetworkSpec};
use sbq_protocol::secret::wipe_slice;
use tokio::sync::watch;
use tokio::task::JoinSet;

use self::circuits::Circuits;
use crate::addr::AddrPolicy;
use crate::core::PeerCore;
use crate::listen;
use crate::meet::{self, MeetService};
use crate::swarm::{self, Role, ServiceBehaviour, ServiceBehaviourEvent, ServiceSwarmOptions};

/// 協力ノードの起動・初期化・識別鍵操作の構造化エラー
#[derive(Debug)]
enum ServiceError {
    Args(String),
    Identity(String),
    Swarm(String),
    Listen,
}

impl fmt::Display for ServiceError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            ServiceError::Args(msg) | ServiceError::Swarm(msg) => f.write_str(msg),
            ServiceError::Identity(msg) => write!(f, "identity: {msg}"),
            ServiceError::Listen => f.write_str("could not listen"),
        }
    }
}

impl std::error::Error for ServiceError {}

struct ServiceArgs {
    network: String,
    identity: String,
    listen: Vec<Multiaddr>,
    bootstrap: Vec<String>,
    relay: bool,
    meet: bool,
}

fn parse_args(args: &[String]) -> Result<ServiceArgs, ServiceError> {
    let mut network = None;
    let mut identity = None;
    let mut listen = Vec::new();
    let mut bootstrap = Vec::new();
    let mut relay = false;
    let mut meet = false;
    let mut it = args.iter();
    while let Some(arg) = it.next() {
        match arg.as_str() {
            "--network" => {
                network = Some(
                    it.next()
                        .ok_or_else(|| ServiceError::Args("--network needs a value".into()))?
                        .clone(),
                );
            }
            "--identity" => {
                identity = Some(
                    it.next()
                        .ok_or_else(|| ServiceError::Args("--identity needs a value".into()))?
                        .clone(),
                );
            }
            "--listen" => {
                let text = it
                    .next()
                    .ok_or_else(|| ServiceError::Args("--listen needs a value".into()))?;
                listen.push(
                    text.parse::<Multiaddr>()
                        .map_err(|e| ServiceError::Args(format!("--listen {text}: {e}")))?,
                );
            }
            "--bootstrap" => {
                bootstrap.push(
                    it.next()
                        .ok_or_else(|| ServiceError::Args("--bootstrap needs a value".into()))?
                        .clone(),
                );
            }
            "--relay" => relay = true,
            "--meet" => meet = true,
            other => return Err(ServiceError::Args(format!("unknown option {other}"))),
        }
    }
    Ok(ServiceArgs {
        network: network.ok_or_else(|| ServiceError::Args("--network is required".into()))?,
        identity: identity.ok_or_else(|| ServiceError::Args("--identity is required".into()))?,
        listen,
        bootstrap,
        relay,
        meet,
    })
}

const MAX_IDENTITY_FILE_BYTES: u64 = 1024;

/// 識別鍵の開いたファイル記述子を検証する（Symlink 追従・FIFO ブロック・TOCTOU を防ぐ）
#[cfg(unix)]
fn check_identity_metadata(meta: &std::fs::Metadata) -> Result<(), ServiceError> {
    use std::os::unix::fs::{MetadataExt, PermissionsExt};
    if !meta.file_type().is_file() {
        return Err(ServiceError::Identity("not a regular file".into()));
    }
    if meta.uid() != nix::unistd::getuid().as_raw() {
        return Err(ServiceError::Identity("owned by another user".into()));
    }
    if meta.permissions().mode() & 0o077 != 0 {
        return Err(ServiceError::Identity(
            "readable or writable by other users (chmod 600)".into(),
        ));
    }
    if meta.len() > MAX_IDENTITY_FILE_BYTES {
        return Err(ServiceError::Identity("file is too large".into()));
    }
    Ok(())
}

#[cfg(not(unix))]
fn check_identity_metadata(meta: &std::fs::Metadata) -> Result<(), ServiceError> {
    if !meta.file_type().is_file() {
        return Err(ServiceError::Identity("not a regular file".into()));
    }
    if meta.len() > MAX_IDENTITY_FILE_BYTES {
        return Err(ServiceError::Identity("file is too large".into()));
    }
    Ok(())
}

fn open_existing_identity(path: &Path) -> std::io::Result<std::fs::File> {
    let mut options = std::fs::OpenOptions::new();
    options.read(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        let flags = nix::fcntl::OFlag::O_NOFOLLOW | nix::fcntl::OFlag::O_NONBLOCK;
        options.custom_flags(flags.bits());
    }
    options.open(path)
}

/// ランダム接尾辞付きの安全な一時ファイルを作成して書き出し、リネームする（予測可能な `.tmp` を避ける）
fn create_temp_identity_path(path: &Path) -> PathBuf {
    let mut rnd = [0u8; 8];
    rand::rngs::OsRng.fill_bytes(&mut rnd);
    let mut suffix = String::from(".tmp-");
    for b in rnd {
        suffix.push_str(&format!("{b:02x}"));
    }
    let mut os = path.as_os_str().to_owned();
    os.push(suffix);
    PathBuf::from(os)
}

fn load_identity(path: &Path) -> Result<Keypair, ServiceError> {
    match open_existing_identity(path) {
        Ok(file) => {
            let meta = file.metadata().map_err(|e| ServiceError::Identity(e.to_string()))?;
            check_identity_metadata(&meta)?;
            let mut bytes = Vec::new();
            file.take(MAX_IDENTITY_FILE_BYTES.saturating_add(1))
                .read_to_end(&mut bytes)
                .map_err(|e| ServiceError::Identity(e.to_string()))?;
            if u64::try_from(bytes.len()).unwrap_or(u64::MAX) > MAX_IDENTITY_FILE_BYTES {
                wipe_slice(&mut bytes);
                return Err(ServiceError::Identity("file is too large".into()));
            }
            let result = Keypair::from_protobuf_encoding(&bytes).map_err(|e| ServiceError::Identity(e.to_string()));
            wipe_slice(&mut bytes);
            result
        }
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            let keypair = Keypair::generate_ed25519();
            let mut bytes = keypair
                .to_protobuf_encoding()
                .map_err(|e| ServiceError::Identity(e.to_string()))?;
            let temp = create_temp_identity_path(path);
            let mut options = std::fs::OpenOptions::new();
            options.write(true).create_new(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                options.mode(0o600);
                options.custom_flags(nix::fcntl::OFlag::O_NOFOLLOW.bits());
            }
            let write_result = (|| -> Result<(), ServiceError> {
                let mut file = options.open(&temp).map_err(|e| ServiceError::Identity(e.to_string()))?;
                file.write_all(&bytes)
                    .map_err(|e| ServiceError::Identity(e.to_string()))?;
                file.sync_all().map_err(|e| ServiceError::Identity(e.to_string()))?;
                drop(file);
                std::fs::rename(&temp, path).map_err(|e| ServiceError::Identity(e.to_string()))?;
                Ok(())
            })();
            wipe_slice(&mut bytes);
            if write_result.is_err() {
                let _ = std::fs::remove_file(&temp);
            }
            write_result?;
            Ok(keypair)
        }
        Err(e) => Err(ServiceError::Identity(e.to_string())),
    }
}

/// 協力ノードがログに書く数
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Counts {
    pub peers: usize,
    pub relays: Option<usize>,
    pub meets: Option<usize>,
}

pub fn log_line(counts: Counts) -> String {
    let mut line = format!("shogiboardq-peer: peers={}", counts.peers);
    if let Some(relays) = counts.relays {
        line.push_str(&format!(" relays={relays}"));
    }
    if let Some(meets) = counts.meets {
        line.push_str(&format!(" meets={meets}"));
    }
    line
}

pub fn log_line_if_changed(logged: &mut Option<Counts>, counts: Counts) -> Option<String> {
    if *logged == Some(counts) {
        return None;
    }
    *logged = Some(counts);
    Some(log_line(counts))
}

/// Linux/macOS で SIGINT / SIGTERM をブロックし、安全にグレースフル停止を通知するウォッチャ
#[cfg(any(target_os = "linux", target_os = "macos"))]
fn install_shutdown_signal() -> Option<watch::Receiver<bool>> {
    use nix::sys::signal::{SigSet, Signal};
    let mut set = SigSet::empty();
    set.add(Signal::SIGINT);
    set.add(Signal::SIGTERM);
    if set.thread_block().is_err() {
        return None;
    }
    let (tx, rx) = watch::channel(false);
    let _ = std::thread::Builder::new()
        .name("service-signal".to_owned())
        .spawn(move || {
            if set.wait().is_ok() {
                let _ = tx.send(true);
            }
        });
    Some(rx)
}

#[cfg(not(any(target_os = "linux", target_os = "macos")))]
fn install_shutdown_signal() -> Option<watch::Receiver<bool>> {
    None
}

/// 協力ノード専用のランタイム
struct ServiceRuntime {
    core: PeerCore,
    swarm: Swarm<ServiceBehaviour>,
    role: Role,
    meet_service: Option<Arc<MeetService>>,
    circuits: Option<Circuits>,
    logged_counts: Option<Counts>,
    tasks: JoinSet<()>,
}

impl ServiceRuntime {
    fn create(
        spec: NetworkSpec,
        keypair: Keypair,
        listen_addrs: Vec<Multiaddr>,
        bootstrap: &[String],
        relay: bool,
        meet: bool,
    ) -> Result<ServiceRuntime, ServiceError> {
        let local_peer = keypair.public().to_peer_id();
        let role = Role::Service { relay, meet };
        let policy = Arc::new(AddrPolicy::new(spec.profile, false));
        let meet_service = meet.then(|| Arc::new(MeetService::default()));
        let mut swarm = swarm::build_service(ServiceSwarmOptions {
            keypair,
            policy: policy.clone(),
            profile: spec.profile,
            relay,
            meet: meet_service.clone(),
        })
        .map_err(ServiceError::Swarm)?;

        let listen_groups: Vec<Vec<Multiaddr>> = listen_addrs.into_iter().map(|addr| vec![addr]).collect();
        let opened = listen::open(&mut swarm, listen_groups, listen::Source::Specified);
        for addr in &opened.failed {
            eprintln!("shogiboardq-peer: could not listen on {addr}");
        }
        if opened.listening == 0 {
            return Err(ServiceError::Listen);
        }

        let mut tasks = JoinSet::new();
        if let Some(service) = &meet_service {
            let mut control = swarm.behaviour().streams.new_control();
            let incoming = control
                .accept(StreamProtocol::new(MEET_PROTOCOL))
                .map_err(|e| ServiceError::Swarm(e.to_string()))?;
            tasks.spawn(meet::accept_task(incoming, service.clone()));
        }

        let mut core = PeerCore::new(local_peer, spec, policy);
        core.connect_nodes(&mut swarm, bootstrap);

        Ok(ServiceRuntime {
            core,
            swarm,
            role,
            meet_service,
            circuits: relay.then(Circuits::default),
            logged_counts: None,
            tasks,
        })
    }

    async fn run_loop(&mut self, mut shutdown_rx: Option<watch::Receiver<bool>>) {
        let mut tick = tokio::time::interval(Duration::from_secs(1));
        loop {
            let shutdown = async {
                match &mut shutdown_rx {
                    Some(rx) => {
                        let _ = rx.wait_for(|&v| v).await;
                    }
                    None => std::future::pending::<()>().await,
                }
            };
            tokio::select! {
                event = self.swarm.select_next_some() => self.on_swarm_event(event),
                _ = tick.tick() => self.on_tick(),
                _ = shutdown => {
                    eprintln!("shogiboardq-peer: service shutting down");
                    self.tasks.abort_all();
                    break;
                }
            }
        }
    }

    fn on_swarm_event(&mut self, event: SwarmEvent<ServiceBehaviourEvent>) {
        match event {
            SwarmEvent::NewListenAddr { address, .. } => {
                self.core.on_new_listen_addr(&mut self.swarm, true, address);
            }
            SwarmEvent::ExpiredListenAddr { address, .. } => {
                self.core.on_expired_listen_addr(&address);
            }
            SwarmEvent::ConnectionEstablished {
                peer_id,
                connection_id,
                endpoint,
                ..
            } => {
                let relayed = endpoint.is_relayed();
                if let ConnectedPoint::Listener { send_back_addr, .. } = &endpoint {
                    if !relayed
                        && !self
                            .core
                            .admit_inbound(connection_id, send_back_addr, self.role.limits().inbound_per_source)
                    {
                        self.swarm.close_connection(connection_id);
                        return;
                    }
                }
                self.core
                    .links_mut()
                    .established(peer_id, connection_id, relayed, Instant::now());
            }
            SwarmEvent::ConnectionClosed {
                peer_id, connection_id, ..
            } => {
                let _ = self.core.links_mut().closed(&peer_id, connection_id);
            }
            SwarmEvent::OutgoingConnectionError { error, .. } => {
                self.core.record_dial_error(&error);
            }
            SwarmEvent::ExternalAddrConfirmed { address } => {
                if !self.core.policy().advertisable(&address) {
                    self.swarm.remove_external_address(&address);
                }
            }
            SwarmEvent::Behaviour(event) => self.on_behaviour_event(event),
            _ => {}
        }
    }

    fn on_behaviour_event(&mut self, event: ServiceBehaviourEvent) {
        match event {
            ServiceBehaviourEvent::Identify(identify::Event::Received { .. }) => {}
            ServiceBehaviourEvent::Ping(ping::Event {
                connection,
                result: Err(_),
                ..
            }) => {
                self.swarm.close_connection(connection);
            }
            ServiceBehaviourEvent::RelayServer(relay::Event::CircuitReqAccepted {
                src_peer_id,
                dst_peer_id,
            }) => {
                if let Some(circuits) = self.circuits.as_mut() {
                    circuits.opened(src_peer_id, dst_peer_id);
                }
            }
            ServiceBehaviourEvent::RelayServer(relay::Event::CircuitClosed {
                src_peer_id,
                dst_peer_id,
                ..
            }) => {
                if let Some(circuits) = self.circuits.as_mut() {
                    circuits.closed(src_peer_id, dst_peer_id);
                }
            }
            _ => {}
        }
    }

    fn on_tick(&mut self) {
        let counts = Counts {
            peers: self.core.links().peer_count(),
            relays: self.circuits.as_ref().map(Circuits::count),
            meets: self.meet_service.as_ref().map(|m| m.expire(Instant::now())),
        };
        if let Some(line) = log_line_if_changed(&mut self.logged_counts, counts) {
            eprintln!("{line}");
        }
    }
}

/// 協力ノードとして動かす（失敗時は ExitCode で返す）
pub fn run(args: &[String]) -> ExitCode {
    if !cfg!(any(target_os = "linux", target_os = "macos")) {
        eprintln!("shogiboardq-peer: sandbox: the service mode runs only on Linux and macOS");
        return ExitCode::from(3);
    }
    let args = match parse_args(args) {
        Ok(a) => a,
        Err(e) => {
            eprintln!("shogiboardq-peer: {e}");
            return ExitCode::from(1);
        }
    };
    let Some(spec) = network::find(&args.network) else {
        eprintln!("shogiboardq-peer: network not allowed: {}", args.network);
        return ExitCode::from(1);
    };
    if args.listen.is_empty() {
        eprintln!("shogiboardq-peer: --listen is required");
        return ExitCode::from(1);
    }
    let keypair = match load_identity(Path::new(&args.identity)) {
        Ok(k) => k,
        Err(e) => {
            eprintln!("shogiboardq-peer: {e}");
            return ExitCode::from(1);
        }
    };
    if let Err(e) = sandbox::apply(None, false) {
        eprintln!("shogiboardq-peer: sandbox: {e}");
        return ExitCode::from(3);
    }
    // シグナルマスク設定はランタイムスレッド生成前に主スレッドで実施し、全ワーカースレッドへ継承させる
    let shutdown_rx = install_shutdown_signal();
    let Some(runtime) = crate::runtime() else {
        return ExitCode::from(1);
    };
    let code = runtime.block_on(async move {
        let mut service = match ServiceRuntime::create(
            spec,
            keypair,
            args.listen,
            &args.bootstrap,
            args.relay,
            args.meet,
        ) {
            Ok(s) => s,
            Err(e) => {
                eprintln!("shogiboardq-peer: {e}");
                return ExitCode::from(1);
            }
        };
        eprintln!("shogiboardq-peer: service started as {}", service.core.local_peer());
        service.run_loop(shutdown_rx).await;
        ExitCode::SUCCESS
    });
    runtime.shutdown_timeout(Duration::from_millis(50));
    code
}

#[cfg(test)]
mod tests {
    use super::*;

    fn counts(peers: usize, relays: Option<usize>) -> Counts {
        Counts {
            peers,
            relays,
            meets: None,
        }
    }

    #[test]
    fn log_line_shows_relays_only_when_relaying_is_enabled() {
        assert_eq!(log_line(counts(2, Some(1))), "shogiboardq-peer: peers=2 relays=1");
        assert_eq!(log_line(counts(0, Some(0))), "shogiboardq-peer: peers=0 relays=0");
        assert_eq!(log_line(counts(2, None)), "shogiboardq-peer: peers=2");
        let with_meets = |relays| Counts {
            peers: 2,
            relays,
            meets: Some(3),
        };
        assert_eq!(log_line(with_meets(Some(1))), "shogiboardq-peer: peers=2 relays=1 meets=3");
        assert_eq!(log_line(with_meets(None)), "shogiboardq-peer: peers=2 meets=3");
    }

    #[test]
    fn log_line_is_written_only_when_the_counts_change() {
        let mut logged = None;
        assert_eq!(
            log_line_if_changed(&mut logged, counts(0, Some(0))).as_deref(),
            Some("shogiboardq-peer: peers=0 relays=0")
        );
        assert_eq!(log_line_if_changed(&mut logged, counts(0, Some(0))), None);
        assert_eq!(
            log_line_if_changed(&mut logged, counts(2, Some(0))).as_deref(),
            Some("shogiboardq-peer: peers=2 relays=0")
        );
        assert_eq!(
            log_line_if_changed(&mut logged, counts(2, Some(1))).as_deref(),
            Some("shogiboardq-peer: peers=2 relays=1")
        );
        assert_eq!(log_line_if_changed(&mut logged, counts(2, Some(1))), None);
        assert_eq!(
            log_line_if_changed(&mut logged, counts(0, Some(0))).as_deref(),
            Some("shogiboardq-peer: peers=0 relays=0")
        );
    }

    #[cfg(unix)]
    #[test]
    fn load_identity_rejects_symlink_loose_perms_and_oversized_files() {
        use std::os::unix::fs::{symlink, PermissionsExt};
        let pid = std::process::id();
        let base = std::env::temp_dir().join(format!("sbq-peer-id-test-{pid}"));
        let _ = std::fs::remove_dir_all(&base);
        assert!(std::fs::create_dir_all(&base).is_ok());

        let good_path = base.join("good.key");
        let generated = Keypair::generate_ed25519();
        let encoded = generated.to_protobuf_encoding().unwrap_or_default();
        assert!(!encoded.is_empty());
        assert!(std::fs::write(&good_path, &encoded).is_ok());
        assert!(std::fs::set_permissions(&good_path, std::fs::Permissions::from_mode(0o600)).is_ok());
        assert!(load_identity(&good_path).is_ok());

        // 存在しないパスは安全な一時ファイル経由で 0o600 の新規鍵を生成する
        let created_path = base.join("created.key");
        assert!(load_identity(&created_path).is_ok());
        assert!(created_path.exists());

        let loose_path = base.join("loose.key");
        assert!(std::fs::write(&loose_path, &encoded).is_ok());
        assert!(std::fs::set_permissions(&loose_path, std::fs::Permissions::from_mode(0o644)).is_ok());
        assert!(load_identity(&loose_path).is_err());

        let big_path = base.join("big.key");
        assert!(std::fs::write(&big_path, "a".repeat(1025)).is_ok());
        assert!(std::fs::set_permissions(&big_path, std::fs::Permissions::from_mode(0o600)).is_ok());
        assert!(load_identity(&big_path).is_err());

        let link_path = base.join("link.key");
        assert!(symlink(&good_path, &link_path).is_ok());
        assert!(load_identity(&link_path).is_err());

        let _ = std::fs::remove_dir_all(&base);
    }
}
