//! 協力ノード（--service。protocol/ipc.md 7章）
//!
//! プレイヤー用の IPC・招待・対局ストリームを一切持たず、専用の `ServiceBehaviour` + `ServiceRuntime` だけで動作する。

mod args;
pub(crate) mod circuits;
mod identity;
mod meet;
mod meetstore;
mod swarm;

use std::path::Path;
use std::process::ExitCode;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use futures::StreamExt;
use libp2p::core::ConnectedPoint;
use libp2p::identity::Keypair;
use libp2p::swarm::SwarmEvent;
use libp2p::{identify, ping, relay, Multiaddr, StreamProtocol, Swarm};
use sbq_peer_sandbox as sandbox;
use sbq_protocol::meet::MEET_PROTOCOL;
use sbq_protocol::network::{self, NetworkSpec};
use tokio::sync::watch;
use tokio::task::JoinSet;

use self::args::{log_line_if_changed, parse_args, Counts, ServiceError};
use self::circuits::Circuits;
use self::identity::load_identity;
use self::meet::MeetService;
use self::swarm::{build_service, RelayActiveSlots, ServiceBehaviour, ServiceBehaviourEvent, ServiceSwarmOptions};
use crate::addr::AddrPolicy;
use crate::core::PeerCore;
use crate::listen;
use crate::swarm::Role;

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
    relay_slots: Option<Arc<Mutex<RelayActiveSlots>>>,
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
        let relay_slots = relay.then(|| Arc::new(Mutex::new(RelayActiveSlots::default())));
        let mut swarm = build_service(ServiceSwarmOptions {
            keypair,
            policy: policy.clone(),
            profile: spec.profile,
            relay,
            meet: meet_service.clone(),
            relay_slots: relay_slots.clone(),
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
            let Some(streams) = swarm.behaviour().streams.as_ref() else {
                return Err(ServiceError::Swarm("meet stream behaviour is disabled".to_owned()));
            };
            let mut control = streams.new_control();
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
            relay_slots,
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
                peer_id,
                connection_id,
                num_established,
                ..
            } => {
                let _ = self.core.links_mut().closed(&peer_id, connection_id);
                if num_established == 0 {
                    if let Some(slots) = &self.relay_slots {
                        match slots.lock() {
                            Ok(mut guard) => guard.on_peer_disconnected(&peer_id),
                            Err(poisoned) => poisoned.into_inner().on_peer_disconnected(&peer_id),
                        }
                    }
                }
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
            ServiceBehaviourEvent::RelayServer(relay::Event::ReservationReqAccepted {
                src_peer_id, ..
            }) => {
                if let Some(slots) = &self.relay_slots {
                    match slots.lock() {
                        Ok(mut guard) => guard.on_reservation_accepted(src_peer_id),
                        Err(poisoned) => poisoned.into_inner().on_reservation_accepted(src_peer_id),
                    }
                }
            }
            ServiceBehaviourEvent::RelayServer(relay::Event::ReservationTimedOut { src_peer_id }) => {
                if let Some(slots) = &self.relay_slots {
                    match slots.lock() {
                        Ok(mut guard) => guard.on_reservation_ended(&src_peer_id),
                        Err(poisoned) => poisoned.into_inner().on_reservation_ended(&src_peer_id),
                    }
                }
            }
            ServiceBehaviourEvent::RelayServer(relay::Event::CircuitReqAccepted {
                src_peer_id,
                dst_peer_id,
            }) => {
                if let Some(slots) = &self.relay_slots {
                    match slots.lock() {
                        Ok(mut guard) => guard.on_circuit_opened(src_peer_id, dst_peer_id),
                        Err(poisoned) => poisoned.into_inner().on_circuit_opened(src_peer_id, dst_peer_id),
                    }
                }
                if let Some(circuits) = self.circuits.as_mut() {
                    circuits.opened(src_peer_id, dst_peer_id);
                }
            }
            ServiceBehaviourEvent::RelayServer(relay::Event::CircuitClosed {
                src_peer_id,
                dst_peer_id,
                ..
            }) => {
                if let Some(slots) = &self.relay_slots {
                    match slots.lock() {
                        Ok(mut guard) => guard.on_circuit_closed(src_peer_id, dst_peer_id),
                        Err(poisoned) => poisoned.into_inner().on_circuit_closed(src_peer_id, dst_peer_id),
                    }
                }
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
pub fn run(args: &[String], build_runtime: fn() -> Option<tokio::runtime::Runtime>) -> ExitCode {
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
    let Some(runtime) = build_runtime() else {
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
