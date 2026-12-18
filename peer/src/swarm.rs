//! プレイヤーと協力ノードで共有する libp2p Swarm の共通設定と接続上限

use std::sync::Arc;
use std::time::Duration;

use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::timeout::TransportTimeout;
use libp2p::core::transport::{Boxed, Transport as _};
use libp2p::identity::Keypair;
use libp2p::{connection_limits, identify, ping, yamux, PeerId};
use sbq_protocol::network::IDENTIFY_PROTOCOL;

use crate::addr::{AddrPolicy, FilteredTransport};
use crate::limits::TierLimits;

/// 接続の確立（暗号の手続きと多重化の取り決め）の期限。何も送らない接続で確立前の枠を使い続けさせない
const CONNECTION_SETUP_TIMEOUT: Duration = Duration::from_secs(20);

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
    /// 受け付けた（確立した直接の）接続の、接続元ごと・アドレス帯ごとの上限（core/peerlinks）
    pub inbound_per_source: TierLimits,
}

/// 中継の hop のプロトコル
pub const RELAY_HOP_PROTOCOL: &str = "/libp2p/circuit/relay/0.2.0/hop";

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

pub fn io_err<E: std::fmt::Display>(e: E) -> String {
    e.to_string()
}

fn io_err_owned<E: std::error::Error + Send + Sync + 'static>(e: E) -> std::io::Error {
    std::io::Error::other(e)
}

/// `libp2p-yamux 0.47.0` では `set_max_num_streams()` 等の setter を呼ぶと内部が脆弱な
/// `yamux 0.12.1`（CVE-2024-32984）へサイレント切替されるため、`Config::default()`（`yamux 0.13.10`）を
/// そのまま維持する（セキュリティ監査 H4）。
pub fn yamux_config() -> yamux::Config {
    yamux::Config::default()
}

pub fn connection_limits_config(role_limits: ConnLimits) -> connection_limits::ConnectionLimits {
    connection_limits::ConnectionLimits::default()
        .with_max_established(Some(role_limits.established))
        .with_max_pending_incoming(Some(role_limits.pending_incoming))
        .with_max_pending_outgoing(Some(role_limits.pending_outgoing))
        .with_max_established_per_peer(Some(role_limits.per_peer))
}

pub fn identify_behaviour(keypair: &Keypair) -> identify::Behaviour {
    let config = identify::Config::new(IDENTIFY_PROTOCOL.to_owned(), keypair.public())
        .with_agent_version(format!("shogiboardq-peer/{}", env!("CARGO_PKG_VERSION")))
        .with_hide_listen_addrs(true)
        .with_push_listen_addr_updates(false)
        // 未信頼ピアの listen_addrs をキャッシュしてダイアル候補へ混入させない（M8）
        .with_cache_size(0);
    identify::Behaviour::new(config)
}

pub fn ping_behaviour() -> ping::Behaviour {
    ping::Behaviour::new(
        ping::Config::new()
            .with_interval(Duration::from_secs(10))
            .with_timeout(Duration::from_secs(30)),
    )
}

pub fn swarm_config() -> libp2p::swarm::Config {
    libp2p::swarm::Config::with_tokio_executor().with_idle_connection_timeout(Duration::from_secs(120))
}

pub fn wrap_transport(
    combined: Boxed<(PeerId, StreamMuxerBox)>,
    policy: Arc<AddrPolicy>,
) -> Boxed<(PeerId, StreamMuxerBox)> {
    let timed = TransportTimeout::new(combined, CONNECTION_SETUP_TIMEOUT)
        .map_err(io_err_owned)
        .boxed();
    FilteredTransport::new(timed, policy).boxed()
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

    #[test]
    fn yamux_config_preserves_default_013_engine() {
        // setter を呼んでいない既定 Config（yamux 0.13.10）と Debug 表現が完全一致することを保証する（H4）
        assert_eq!(format!("{:?}", yamux_config()), format!("{:?}", yamux::Config::default()));
    }
}
