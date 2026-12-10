//! 協力ノード（--service）専用の Swarm と NetworkBehaviour

// derive(NetworkBehaviour) が作るコードには、イベントを出さない振る舞い（イベントの型が値を持たない）の分岐があり、
// 新しい rustc はそこを「届かないコード」と警告する。生成されたコードなので、このファイルでは警告にしない
#![allow(unreachable_code)]

use std::sync::Arc;
use std::time::Duration;

use futures::future::Either;
use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::Transport as _;
use libp2p::core::upgrade::Version;
use libp2p::identity::Keypair;
use libp2p::swarm::behaviour::toggle::Toggle;
use libp2p::swarm::NetworkBehaviour;
use libp2p::{autonat, connection_limits, identify, noise, ping, quic, relay, tcp, Swarm};
use sbq_protocol::network::Profile;

use super::meet::{MeetService, MeetSources};
use crate::addr::AddrPolicy;
use crate::behaviours::{OutboundAddrGuard, PendingPerSource};
use crate::swarm::{
    connection_limits_config, identify_behaviour, io_err, ping_behaviour, swarm_config, wrap_transport, yamux_config,
    Role,
};

/// 協力ノード（--service）の振る舞い（relay_client・DCUtR・AutoNAT クライアントを持たない）
#[derive(NetworkBehaviour)]
pub struct ServiceBehaviour {
    pub limits: connection_limits::Behaviour,
    pub outbound_addr_guard: OutboundAddrGuard,
    pub pending_per_source: PendingPerSource,
    /// 待ち合わせの要求の接続元（--meet 時だけ）
    pub meet_sources: Toggle<MeetSources>,
    pub identify: identify::Behaviour,
    pub ping: ping::Behaviour,
    pub relay_server: Toggle<relay::Behaviour>,
    /// 到達性の確認に応える側（インターネットのみ）
    pub autonat_server: Toggle<autonat::v2::server::Behaviour>,
    pub streams: libp2p_stream::Behaviour,
}

/// 協力ノード Swarm の組み立て条件
pub struct ServiceSwarmOptions {
    pub keypair: Keypair,
    pub policy: Arc<AddrPolicy>,
    pub profile: Profile,
    pub relay: bool,
    pub meet: Option<Arc<MeetService>>,
}

/// 協力ノード用 Swarm を作る（不要な relay_client トランスポートを一切組み込まない）
pub fn build_service(options: ServiceSwarmOptions) -> Result<Swarm<ServiceBehaviour>, String> {
    let keypair = options.keypair;
    let local_peer = keypair.public().to_peer_id();
    let role = Role::Service {
        relay: options.relay,
        meet: options.meet.is_some(),
    };
    let role_limits = role.limits();
    let internet = options.profile == Profile::Internet;

    let tcp_transport = tcp::tokio::Transport::new(tcp::Config::default().nodelay(true))
        .upgrade(Version::V1Lazy)
        .authenticate(noise::Config::new(&keypair).map_err(io_err)?)
        .multiplex(yamux_config());
    let quic_transport = quic::tokio::Transport::new(quic::Config::new(&keypair));
    let combined = quic_transport
        .or_transport(tcp_transport)
        .map(|either, _| match either {
            Either::Left((peer, conn)) => (peer, StreamMuxerBox::new(conn)),
            Either::Right((peer, muxer)) => (peer, StreamMuxerBox::new(muxer)),
        })
        .boxed();
    let transport = wrap_transport(combined, Arc::clone(&options.policy));

    let relay_server = if options.relay {
        let config = relay::Config {
            max_reservations: 128,
            max_reservations_per_peer: 1,
            max_circuits: 256,
            max_circuits_per_peer: 4,
            max_circuit_duration: Duration::from_secs(30 * 60),
            max_circuit_bytes: 8 * 1024 * 1024,
            ..relay::Config::default()
        };
        Some(relay::Behaviour::new(local_peer, config))
    } else {
        None
    };

    let behaviour = ServiceBehaviour {
        limits: connection_limits::Behaviour::new(connection_limits_config(role_limits)),
        outbound_addr_guard: OutboundAddrGuard::new(options.policy),
        pending_per_source: PendingPerSource::new(role_limits.pending_per_source, options.profile),
        meet_sources: Toggle::from(options.meet.map(|service| MeetSources::new(service, options.profile))),
        identify: identify_behaviour(&keypair),
        ping: ping_behaviour(),
        relay_server: Toggle::from(relay_server),
        autonat_server: Toggle::from(internet.then(autonat::v2::server::Behaviour::default)),
        streams: libp2p_stream::Behaviour::new(),
    };

    Ok(Swarm::new(transport, behaviour, local_peer, swarm_config()))
}
