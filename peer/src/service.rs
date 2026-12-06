//! 協力ノード（--service。protocol/ipc.md 7章）
//!
//! プレイヤー用の IPC・招待・対局ストリームを一切持たず、専用の `ServiceBehaviour` + `ServiceRuntime` だけで動作する。

use std::io::{Read, Write};
use std::path::Path;
use std::process::ExitCode;
use std::sync::Arc;
use std::time::{Duration, Instant};

use futures::StreamExt;
use libp2p::core::ConnectedPoint;
use libp2p::identity::Keypair;
use libp2p::swarm::SwarmEvent;
use libp2p::{identify, ping, relay, Multiaddr, StreamProtocol, Swarm};
use sbq_peer_sandbox as sandbox;
use sbq_protocol::meet::MEET_PROTOCOL;
use sbq_protocol::network::{self, NetworkSpec};
use tokio::task::JoinSet;

use crate::addr::AddrPolicy;
use crate::listen;
use crate::meet::{self, MeetService};
use crate::node::circuits::Circuits;
use crate::node::core::PeerCore;
use crate::swarm::{self, Role, ServiceBehaviour, ServiceBehaviourEvent, ServiceSwarmOptions};

struct ServiceArgs {
    network: String,
    identity: String,
    listen: Vec<Multiaddr>,
    bootstrap: Vec<String>,
    relay: bool,
    meet: bool,
}

fn parse_args(args: &[String]) -> Result<ServiceArgs, String> {
    let mut network = None;
    let mut identity = None;
    let mut listen = Vec::new();
    let mut bootstrap = Vec::new();
    let mut relay = false;
    let mut meet = false;
    let mut it = args.iter();
    while let Some(arg) = it.next() {
        match arg.as_str() {
            "--network" => network = Some(it.next().ok_or("--network needs a value")?.clone()),
            "--identity" => identity = Some(it.next().ok_or("--identity needs a value")?.clone()),
            "--listen" => {
                let text = it.next().ok_or("--listen needs a value")?;
                listen.push(text.parse::<Multiaddr>().map_err(|e| format!("--listen {text}: {e}"))?);
            }
            "--bootstrap" => bootstrap.push(it.next().ok_or("--bootstrap needs a value")?.clone()),
            "--relay" => relay = true,
            "--meet" => meet = true,
            other => return Err(format!("unknown option {other}")),
        }
    }
    Ok(ServiceArgs {
        network: network.ok_or("--network is required")?,
        identity: identity.ok_or("--identity is required")?,
        listen,
        bootstrap,
        relay,
        meet,
    })
}

const MAX_IDENTITY_FILE_BYTES: u64 = 1024;

fn wipe_bytes(buf: &mut [u8]) {
    for b in buf.iter_mut() {
        *b = std::hint::black_box(0u8);
    }
    std::sync::atomic::compiler_fence(std::sync::atomic::Ordering::SeqCst);
    std::hint::black_box(buf);
}

/// 識別鍵の開いたファイル記述子を検証する（Symlink 追従・FIFO ブロック・TOCTOU を防ぐ）
#[cfg(unix)]
fn check_identity_metadata(meta: &std::fs::Metadata) -> Result<(), String> {
    use std::os::unix::fs::{MetadataExt, PermissionsExt};
    if !meta.file_type().is_file() {
        return Err("identity: not a regular file".to_owned());
    }
    if meta.uid() != nix::unistd::getuid().as_raw() {
        return Err("identity: owned by another user".to_owned());
    }
    if meta.permissions().mode() & 0o077 != 0 {
        return Err("identity: readable or writable by other users (chmod 600)".to_owned());
    }
    if meta.len() > MAX_IDENTITY_FILE_BYTES {
        return Err("identity: file is too large".to_owned());
    }
    Ok(())
}

#[cfg(not(unix))]
fn check_identity_metadata(meta: &std::fs::Metadata) -> Result<(), String> {
    if !meta.file_type().is_file() {
        return Err("identity: not a regular file".to_owned());
    }
    if meta.len() > MAX_IDENTITY_FILE_BYTES {
        return Err("identity: file is too large".to_owned());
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

fn load_identity(path: &Path) -> Result<Keypair, String> {
    match open_existing_identity(path) {
        Ok(file) => {
            let meta = file.metadata().map_err(|e| format!("identity: {e}"))?;
            check_identity_metadata(&meta)?;
            let mut bytes = Vec::new();
            file.take(MAX_IDENTITY_FILE_BYTES.saturating_add(1))
                .read_to_end(&mut bytes)
                .map_err(|e| format!("identity: {e}"))?;
            if u64::try_from(bytes.len()).unwrap_or(u64::MAX) > MAX_IDENTITY_FILE_BYTES {
                wipe_bytes(&mut bytes);
                return Err("identity: file is too large".to_owned());
            }
            let result = Keypair::from_protobuf_encoding(&bytes).map_err(|e| format!("identity: {e}"));
            wipe_bytes(&mut bytes);
            result
        }
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            let keypair = Keypair::generate_ed25519();
            let mut bytes = keypair.to_protobuf_encoding().map_err(|e| format!("identity: {e}"))?;
            let mut temp = path.as_os_str().to_owned();
            temp.push(".tmp");
            let temp = std::path::PathBuf::from(temp);
            let _ = std::fs::remove_file(&temp);
            let mut options = std::fs::OpenOptions::new();
            options.write(true).create_new(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                options.mode(0o600);
            }
            let write_result = (|| -> Result<(), String> {
                let mut file = options.open(&temp).map_err(|e| format!("identity: {e}"))?;
                file.write_all(&bytes).map_err(|e| format!("identity: {e}"))?;
                file.sync_all().map_err(|e| format!("identity: {e}"))?;
                drop(file);
                std::fs::rename(&temp, path).map_err(|e| format!("identity: {e}"))?;
                Ok(())
            })();
            wipe_bytes(&mut bytes);
            write_result?;
            Ok(keypair)
        }
        Err(e) => Err(format!("identity: {e}")),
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

/// 協力ノード専用のランタイム（Out::discard()・招待・対局ストリームを一切持たない）
struct ServiceRuntime {
    core: PeerCore,
    swarm: Swarm<ServiceBehaviour>,
    role: Role,
    meet_service: Option<Arc<MeetService>>,
    circuits: Option<Circuits>,
    logged_counts: Option<Counts>,
    _tasks: JoinSet<()>,
}

impl ServiceRuntime {
    fn create(
        spec: NetworkSpec,
        keypair: Keypair,
        listen_addrs: Vec<Multiaddr>,
        bootstrap: &[String],
        relay: bool,
        meet: bool,
    ) -> Result<ServiceRuntime, String> {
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
        })?;

        let listen_groups: Vec<Vec<Multiaddr>> = listen_addrs.into_iter().map(|addr| vec![addr]).collect();
        let opened = listen::open(&mut swarm, listen_groups, listen::Source::Specified);
        for addr in &opened.failed {
            eprintln!("shogiboardq-peer: could not listen on {addr}");
        }
        if opened.listening == 0 {
            return Err("could not listen".into());
        }

        let mut tasks = JoinSet::new();
        if let Some(service) = &meet_service {
            let mut control = swarm.behaviour().streams.new_control();
            let incoming = control
                .accept(StreamProtocol::new(MEET_PROTOCOL))
                .map_err(|e| e.to_string())?;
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
            _tasks: tasks,
        })
    }

    async fn run_loop(&mut self) {
        let mut tick = tokio::time::interval(Duration::from_secs(1));
        loop {
            tokio::select! {
                event = self.swarm.select_next_some() => self.on_swarm_event(event),
                _ = tick.tick() => self.on_tick(),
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
        service.run_loop().await;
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
        use std::os::unix::fs::{PermissionsExt, symlink};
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
