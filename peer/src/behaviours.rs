//! プレイヤーと協力ノードで共有する libp2p の振る舞い部品（確立前接続の接続元上限・発信宛先ガード）

use std::collections::HashMap;
use std::convert::Infallible;
use std::sync::Arc;
use std::task::{Context, Poll};

use libp2p::core::transport::PortUse;
use libp2p::core::Endpoint;
use libp2p::swarm::{
    dummy, ConnectionDenied, ConnectionId, FromSwarm, NetworkBehaviour, THandler, THandlerInEvent, THandlerOutEvent,
    ToSwarm,
};
use libp2p::{Multiaddr, PeerId};
use sbq_protocol::network::Profile;

use crate::addr::{AddrPolicy, SourceKey};
use crate::limits::{TierCounts, TierLimits};

/// 確立前の接続の数の上限を超えた
#[derive(Debug)]
struct TooManyPending;

impl std::fmt::Display for TooManyPending {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("too many pending connections from this source")
    }
}

impl std::error::Error for TooManyPending {}

/// 届いた確立前の接続を、接続元ごと（2段。addr::SourceKey。IPv6 は /64 で数える）に数えて絞る。全体の上限
/// （connection_limits）だけでは、1つの接続元が何も送らない接続で確立前の枠を使い切り、ほかの相手からの接続を
/// 受け付けられなくなる（監査 2026-11-13 P5。IPv6 を /128 で数えると、1台の /64 で埋まった。監査 2026-11-21 S2）
pub struct PendingPerSource {
    limits: TierLimits,
    profile: Profile,
    pending: HashMap<ConnectionId, SourceKey>,
    counts: TierCounts,
}

/// 数えておく確立前の接続の上限（全体の上限より十分大きい。知らせが届かずに残ったものを溜め続けない）
const MAX_TRACKED: usize = 1024;

impl PendingPerSource {
    pub fn new(limits: TierLimits, profile: Profile) -> PendingPerSource {
        PendingPerSource {
            limits,
            profile,
            pending: HashMap::new(),
            counts: TierCounts::default(),
        }
    }

    fn admit(&mut self, connection_id: ConnectionId, key: SourceKey) -> bool {
        if !self.counts.admits(&key, self.limits) || self.pending.len() >= MAX_TRACKED {
            return false;
        }
        if let Some(prev) = self.pending.insert(connection_id, key) {
            self.counts.down(&prev);
        }
        self.counts.up(&key);
        true
    }

    fn release(&mut self, connection_id: &ConnectionId) {
        if let Some(key) = self.pending.remove(connection_id) {
            self.counts.down(&key);
        }
    }
}

impl NetworkBehaviour for PendingPerSource {
    type ConnectionHandler = dummy::ConnectionHandler;
    type ToSwarm = Infallible;

    fn handle_pending_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        _local_addr: &Multiaddr,
        remote_addr: &Multiaddr,
    ) -> Result<(), ConnectionDenied> {
        // 中継経由の接続は接続元の IP を持たない（中継の側で数を絞る）
        let Some(key) = SourceKey::of_addr(remote_addr, self.profile) else {
            return Ok(());
        };
        if self.admit(connection_id, key) {
            Ok(())
        } else {
            Err(ConnectionDenied::new(TooManyPending))
        }
    }

    fn handle_established_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        _peer: PeerId,
        _local_addr: &Multiaddr,
        _remote_addr: &Multiaddr,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        self.release(&connection_id);
        Ok(dummy::ConnectionHandler)
    }

    fn handle_established_outbound_connection(
        &mut self,
        _connection_id: ConnectionId,
        _peer: PeerId,
        _addr: &Multiaddr,
        _role_override: Endpoint,
        _port_use: PortUse,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        Ok(dummy::ConnectionHandler)
    }

    fn on_swarm_event(&mut self, event: FromSwarm) {
        match event {
            FromSwarm::ListenFailure(failure) => {
                self.release(&failure.connection_id);
            }
            FromSwarm::ConnectionClosed(closed) => {
                self.release(&closed.connection_id);
            }
            FromSwarm::ConnectionEstablished(established) => {
                self.release(&established.connection_id);
            }
            _ => {}
        }
    }

    fn on_connection_handler_event(
        &mut self,
        _peer_id: PeerId,
        _connection_id: ConnectionId,
        event: THandlerOutEvent<Self>,
    ) {
        match event {}
    }

    fn poll(&mut self, _cx: &mut Context<'_>) -> Poll<ToSwarm<Self::ToSwarm, THandlerInEvent<Self>>> {
        Poll::Pending
    }
}

/// 発信接続の宛先を相手ピア単位で検証する振る舞い。
/// Transport::dial では libp2p が /p2p/<PeerId> を剥がすため、handle_pending_outbound_connection と
/// handle_established_outbound_connection の両方で maybe_peer / peer と宛先の組を AddrPolicy で厳格検査する。
#[derive(Debug)]
struct DisallowedOutboundAddr;

impl std::fmt::Display for DisallowedOutboundAddr {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("outbound address is not allowed for this peer")
    }
}

impl std::error::Error for DisallowedOutboundAddr {}

pub struct OutboundAddrGuard {
    policy: Arc<AddrPolicy>,
}

impl OutboundAddrGuard {
    pub fn new(policy: Arc<AddrPolicy>) -> OutboundAddrGuard {
        OutboundAddrGuard { policy }
    }
}

impl NetworkBehaviour for OutboundAddrGuard {
    type ConnectionHandler = dummy::ConnectionHandler;
    type ToSwarm = Infallible;

    fn handle_pending_outbound_connection(
        &mut self,
        _connection_id: ConnectionId,
        maybe_peer: Option<PeerId>,
        addresses: &[Multiaddr],
        _effective_role: Endpoint,
    ) -> Result<Vec<Multiaddr>, ConnectionDenied> {
        // ポリシー違反の宛先を事前拒否する。失敗バックオフは FilteredTransport::dial 側で個別宛先ごとに判定し、
        // 一部宛先の失敗で他候補（中継経路など）のダイヤルまで巻き込んで止めないようにする（M14）。
        for addr in addresses {
            if !self.policy.usable_for(maybe_peer, addr) {
                return Err(ConnectionDenied::new(DisallowedOutboundAddr));
            }
        }
        Ok(Vec::new())
    }

    fn handle_established_inbound_connection(
        &mut self,
        _connection_id: ConnectionId,
        _peer: PeerId,
        _local_addr: &Multiaddr,
        _remote_addr: &Multiaddr,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        Ok(dummy::ConnectionHandler)
    }

    fn handle_established_outbound_connection(
        &mut self,
        _connection_id: ConnectionId,
        peer: PeerId,
        addr: &Multiaddr,
        _role_override: Endpoint,
        _port_use: PortUse,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        if !self.policy.usable_for(Some(peer), addr) {
            return Err(ConnectionDenied::new(DisallowedOutboundAddr));
        }
        Ok(dummy::ConnectionHandler)
    }

    fn on_swarm_event(&mut self, _event: FromSwarm) {}

    fn on_connection_handler_event(
        &mut self,
        _peer_id: PeerId,
        _connection_id: ConnectionId,
        event: THandlerOutEvent<Self>,
    ) {
        match event {}
    }

    fn poll(&mut self, _cx: &mut Context<'_>) -> Poll<ToSwarm<Self::ToSwarm, THandlerInEvent<Self>>> {
        Poll::Pending
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn key(ip: [u8; 4]) -> SourceKey {
        SourceKey::of_ip(ip.into(), Profile::Internet)
    }

    /// 同じ接続元からの確立前の接続は上限まで。同じアドレス帯の別の接続元は、帯の上限まで
    #[test]
    fn pending_connections_are_limited_per_source() {
        let limits = TierLimits {
            per_source: 2,
            per_prefix: 3,
        };
        let mut limit = PendingPerSource::new(limits, Profile::Internet);
        let a = key([203, 0, 114, 2]);
        let b = key([203, 0, 114, 3]);
        let c = key([198, 51, 101, 3]);
        let id = ConnectionId::new_unchecked;
        assert!(limit.admit(id(1), a));
        assert!(limit.admit(id(2), a));
        assert!(!limit.admit(id(3), a));
        assert!(limit.admit(id(4), b));
        // 同じ /24 は3つまで
        assert!(!limit.admit(id(5), b));
        assert!(limit.admit(id(6), c));
        // 確立した（または失敗した）ものは数えない
        limit.release(&id(1));
        assert!(limit.admit(id(3), a));
    }

    /// IPv6 は /64 で1つの接続元として数える（/64 の中でアドレスを替えても、同じ枠）
    #[test]
    fn pending_ipv6_connections_are_counted_per_64() {
        let limits = TierLimits {
            per_source: 2,
            per_prefix: 8,
        };
        let mut limit = PendingPerSource::new(limits, Profile::Internet);
        let v6 = |s: &str| {
            SourceKey::of_ip(
                s.parse::<std::net::IpAddr>()
                    .unwrap_or(std::net::Ipv6Addr::UNSPECIFIED.into()),
                Profile::Internet,
            )
        };
        let id = ConnectionId::new_unchecked;
        assert!(limit.admit(id(1), v6("2400:4050:1:2::1")));
        assert!(limit.admit(id(2), v6("2400:4050:1:2::2")));
        assert!(!limit.admit(id(3), v6("2400:4050:1:2:ffff::3")));
        assert!(limit.admit(id(4), v6("2400:4050:1:3::1")));
    }

    /// OutboundAddrGuard は peer_a に許可した私設アドレスへの peer_b 宛て・ピア不明ダイヤルを拒否する
    #[test]
    fn outbound_addr_guard_blocks_cross_peer_private_addr() {
        let policy = Arc::new(AddrPolicy::new(Profile::Internet, false));
        let peer_a = PeerId::random();
        let peer_b = PeerId::random();
        let private_addr: Multiaddr = "/ip4/10.0.0.1/tcp/4001".parse().unwrap_or_else(|_| Multiaddr::empty());
        policy.allow_private_for(Some(peer_a), &private_addr);

        let mut guard = OutboundAddrGuard::new(policy);
        let id = ConnectionId::new_unchecked(1);
        assert!(guard
            .handle_pending_outbound_connection(id, Some(peer_a), std::slice::from_ref(&private_addr), Endpoint::Dialer)
            .is_ok());
        assert!(guard
            .handle_pending_outbound_connection(id, Some(peer_b), std::slice::from_ref(&private_addr), Endpoint::Dialer)
            .is_err());
        assert!(guard
            .handle_pending_outbound_connection(id, None, std::slice::from_ref(&private_addr), Endpoint::Dialer)
            .is_err());
        assert!(guard
            .handle_established_outbound_connection(id, peer_b, &private_addr, Endpoint::Dialer, PortUse::New)
            .is_err());
    }
}
