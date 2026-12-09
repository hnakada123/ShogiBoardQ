//! libp2p の Swarm（プレイヤー用と協力ノード用を型で分離）

// derive(NetworkBehaviour) が作るコードには、イベントを出さない振る舞い（イベントの型が値を持たない）の分岐があり、
// 新しい rustc はそこを「届かないコード」と警告する。生成されたコードなので、このファイルでは警告にしない
#![allow(unreachable_code)]

use std::sync::Arc;
use std::time::Duration;

use futures::future::Either;
use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::timeout::TransportTimeout;
use libp2p::core::transport::{Boxed, Transport as _};
use libp2p::core::upgrade::Version;
use libp2p::identity::Keypair;
use libp2p::swarm::behaviour::toggle::Toggle;
use libp2p::swarm::NetworkBehaviour;
use libp2p::{autonat, connection_limits, dcutr, identify, noise, ping, quic, relay, tcp, yamux, PeerId, Swarm};

use sbq_protocol::network::{Profile, IDENTIFY_PROTOCOL};

use crate::addr::{AddrPolicy, FilteredTransport};
use crate::behaviours::{MeetSources, OutboundAddrGuard, PendingPerSource, PublicAutonatClient};
use crate::limits::TierLimits;
use crate::meet::MeetService;

/// 接続の確立（暗号の手続きと多重化の取り決め）の期限。何も送らない接続で確立前の枠を使い続けさせない
const CONNECTION_SETUP_TIMEOUT: Duration = Duration::from_secs(20);
/// 1つの接続で同時に開ける yamux のストリームの上限（対局・Identify・ping・中継の予約に足りる数）
const MAX_YAMUX_STREAMS: usize = 64;

/// 接続の数の上限（役割ごと。protocol/ipc.md 5章・7章）
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ConnLimits {
    /// 確立した接続（受けと掛けの合計）
    pub established: u32,
    /// 確立前の接続（受け・掛け）
    pub pending_incoming: u32,
    pub pending_outgoing: u32,
    /// 1ピアあたりの確立した接続
    pub per_peer: u32,
    /// 確立前の受けの、接続元ごと・アドレス帯ごとの上限（behaviours::PendingPerSource）
    pub pending_per_source: TierLimits,
    /// 受け付けた（確立した直接の）接続の、接続元ごと・アドレス帯ごとの上限（node/peerlinks）
    pub inbound_per_source: TierLimits,
}

/// 中継の hop のプロトコル
pub const RELAY_HOP_PROTOCOL: &str = "/libp2p/circuit/relay/0.2.0/hop";

/// プレイヤー通信プロセスの振る舞い（中継サーバ・待ち合わせサーバ・AutoNAT サーバを持たない）
#[derive(NetworkBehaviour)]
pub struct PlayerBehaviour {
    pub limits: connection_limits::Behaviour,
    pub outbound_addr_guard: OutboundAddrGuard,
    pub pending_per_source: PendingPerSource,
    pub identify: identify::Behaviour,
    pub ping: ping::Behaviour,
    pub relay_client: relay::client::Behaviour,
    pub dcutr: Toggle<dcutr::Behaviour>,
    /// 到達性の確認のクライアント（AutoNAT v2。確かめてもらう候補はインターネット上のアドレスだけ）
    pub autonat_client: Toggle<PublicAutonatClient>,
    pub game: libp2p_stream::Behaviour,
}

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

/// 通信プロセスの役割
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Role {
    /// 対局・UI側から使うプレイヤー。relay_only は「直接接続を使わない」（協力ノードの中継だけを使う）
    Player { relay_only: bool },
    /// 協力ノード（--service）。relay は中継（--relay）を、meet は合言葉の待ち合わせ（--meet）を受け持つ
    Service { relay: bool, meet: bool },
}

impl Role {
    /// 直接の接続（穴あけ・DCUtR）と到達性の確認の依頼（AutoNAT）を使うか。直接接続を使うプレイヤーだけ
    pub fn uses_direct(self) -> bool {
        matches!(self, Role::Player { relay_only: false })
    }

    pub fn limits(self) -> ConnLimits {
        match self {
            Role::Player { .. } => ConnLimits {
                established: 32,
                pending_incoming: 8,
                pending_outgoing: 8,
                per_peer: 4,
                pending_per_source: TierLimits {
                    per_source: 3,
                    per_prefix: 8,
                },
                inbound_per_source: TierLimits {
                    per_source: 8,
                    per_prefix: 8,
                },
            },
            Role::Service { .. } => ConnLimits {
                established: 512,
                pending_incoming: 64,
                pending_outgoing: 32,
                per_peer: 4,
                pending_per_source: TierLimits {
                    per_source: 4,
                    per_prefix: 16,
                },
                inbound_per_source: TierLimits {
                    per_source: 16,
                    per_prefix: 64,
                },
            },
        }
    }
}

/// プレイヤー Swarm の組み立て条件
pub struct PlayerSwarmOptions {
    pub keypair: Keypair,
    pub policy: Arc<AddrPolicy>,
    pub relay_only: bool,
    pub profile: Profile,
}

/// 協力ノード Swarm の組み立て条件
pub struct ServiceSwarmOptions {
    pub keypair: Keypair,
    pub policy: Arc<AddrPolicy>,
    pub profile: Profile,
    pub relay: bool,
    pub meet: Option<Arc<MeetService>>,
}

fn io_err<E: std::fmt::Display>(e: E) -> String {
    e.to_string()
}

fn io_err_owned<E: std::error::Error + Send + Sync + 'static>(e: E) -> std::io::Error {
    std::io::Error::other(e)
}

fn yamux_config() -> yamux::Config {
    let mut config = yamux::Config::default();
    config.set_max_num_streams(MAX_YAMUX_STREAMS);
    config
}

fn connection_limits_config(role_limits: ConnLimits) -> connection_limits::ConnectionLimits {
    connection_limits::ConnectionLimits::default()
        .with_max_established(Some(role_limits.established))
        .with_max_pending_incoming(Some(role_limits.pending_incoming))
        .with_max_pending_outgoing(Some(role_limits.pending_outgoing))
        .with_max_established_per_peer(Some(role_limits.per_peer))
}

fn identify_behaviour(keypair: &Keypair) -> identify::Behaviour {
    let config = identify::Config::new(IDENTIFY_PROTOCOL.to_owned(), keypair.public())
        .with_agent_version(format!("shogiboardq-peer/{}", env!("CARGO_PKG_VERSION")))
        .with_hide_listen_addrs(true)
        .with_push_listen_addr_updates(false);
    identify::Behaviour::new(config)
}

fn ping_behaviour() -> ping::Behaviour {
    ping::Behaviour::new(
        ping::Config::new()
            .with_interval(Duration::from_secs(10))
            .with_timeout(Duration::from_secs(30)),
    )
}

fn swarm_config() -> libp2p::swarm::Config {
    libp2p::swarm::Config::with_tokio_executor().with_idle_connection_timeout(Duration::from_secs(120))
}

fn wrap_transport(
    combined: Boxed<(PeerId, StreamMuxerBox)>,
    policy: Arc<AddrPolicy>,
) -> Boxed<(PeerId, StreamMuxerBox)> {
    let timed = TransportTimeout::new(combined, CONNECTION_SETUP_TIMEOUT)
        .map_err(io_err_owned)
        .boxed();
    FilteredTransport::new(timed, policy).boxed()
}

/// プレイヤー用 Swarm を作る（relay client を常に備え、relay_only に応じて DCUtR / AutoNAT を切り替える）
pub fn build_player(options: PlayerSwarmOptions) -> Result<Swarm<PlayerBehaviour>, String> {
    let keypair = options.keypair;
    let local_peer = keypair.public().to_peer_id();
    let role = Role::Player {
        relay_only: options.relay_only,
    };
    let role_limits = role.limits();
    let internet = options.profile == Profile::Internet;

    let (relay_transport, relay_client) = relay::client::new(local_peer);
    let tcp_and_relay = relay_transport
        .or_transport(tcp::tokio::Transport::new(tcp::Config::default().nodelay(true)))
        .upgrade(Version::V1Lazy)
        .authenticate(noise::Config::new(&keypair).map_err(io_err)?)
        .multiplex(yamux_config());
    let quic_transport = quic::tokio::Transport::new(quic::Config::new(&keypair));
    let combined = quic_transport
        .or_transport(tcp_and_relay)
        .map(|either, _| match either {
            Either::Left((peer, conn)) => (peer, StreamMuxerBox::new(conn)),
            Either::Right((peer, muxer)) => (peer, StreamMuxerBox::new(muxer)),
        })
        .boxed();
    let transport = wrap_transport(combined, Arc::clone(&options.policy));

    let behaviour = PlayerBehaviour {
        limits: connection_limits::Behaviour::new(connection_limits_config(role_limits)),
        outbound_addr_guard: OutboundAddrGuard::new(options.policy),
        pending_per_source: PendingPerSource::new(role_limits.pending_per_source, options.profile),
        identify: identify_behaviour(&keypair),
        ping: ping_behaviour(),
        relay_client,
        dcutr: Toggle::from(role.uses_direct().then(|| dcutr::Behaviour::new(local_peer))),
        autonat_client: Toggle::from((internet && role.uses_direct()).then(PublicAutonatClient::new)),
        game: libp2p_stream::Behaviour::new(),
    };

    Ok(Swarm::new(transport, behaviour, local_peer, swarm_config()))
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

/// 中継の hop を持つピアか（Identify の protocols）
pub fn supports_relay_hop(info: &identify::Info) -> bool {
    info.protocols.iter().any(|p| p.as_ref() == RELAY_HOP_PROTOCOL)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn role_decides_the_behaviours() {
        assert!(Role::Player { relay_only: false }.uses_direct());
        assert!(!Role::Player { relay_only: true }.uses_direct());
        assert!(!Role::Service {
            relay: true,
            meet: false
        }
        .uses_direct());
        assert!(!Role::Service {
            relay: false,
            meet: true
        }
        .uses_direct());
    }

    #[test]
    fn service_limits_are_larger_and_two_tiered() {
        let player = Role::Player { relay_only: false }.limits();
        assert_eq!(
            (
                player.established,
                player.pending_incoming,
                player.pending_outgoing,
                player.per_peer
            ),
            (32, 8, 8, 4)
        );
        assert_eq!(player.inbound_per_source.per_prefix, 8);
        assert_eq!(player.pending_per_source.per_source, 3);
        let service = Role::Service {
            relay: true,
            meet: true,
        }
        .limits();
        assert!(service.established >= 256);
        assert!(service.pending_incoming > player.pending_incoming);
        for tiers in [service.inbound_per_source, service.pending_per_source] {
            assert!(tiers.per_source < tiers.per_prefix);
        }
        let per_prefix = u32::try_from(service.inbound_per_source.per_prefix).unwrap_or(u32::MAX);
        assert!(per_prefix.saturating_mul(4) < service.established);
        let pending_per_prefix = u32::try_from(service.pending_per_source.per_prefix).unwrap_or(u32::MAX);
        assert!(pending_per_prefix.saturating_mul(2) < service.pending_incoming);
    }
}
