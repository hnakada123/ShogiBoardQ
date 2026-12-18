//! 協力ノード（--service）専用の Swarm と NetworkBehaviour

// derive(NetworkBehaviour) が作るコードには、イベントを出さない振る舞い（イベントの型が値を持たない）の分岐があり、
// 新しい rustc はそこを「届かないコード」と警告する。生成されたコードなので、このファイルでは警告にしない
#![allow(unreachable_code)]

use std::collections::HashMap;
use std::convert::Infallible;
use std::net::IpAddr;
use std::sync::{Arc, Mutex, MutexGuard};
use std::task::{Context, Poll};
use std::time::{Duration, Instant};

use futures::future::Either;
use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::{PortUse, Transport as _};
use libp2p::core::upgrade::Version;
use libp2p::core::{ConnectedPoint, Endpoint};
use libp2p::identity::Keypair;
use libp2p::swarm::behaviour::toggle::Toggle;
use libp2p::swarm::{
    dummy, ConnectionDenied, ConnectionId, FromSwarm, NetworkBehaviour, THandler, THandlerInEvent, THandlerOutEvent,
    ToSwarm,
};
use libp2p::{autonat, connection_limits, identify, noise, ping, quic, relay, tcp, Multiaddr, PeerId, Swarm};
use sbq_protocol::network::Profile;

use super::meet::{MeetService, MeetSources};
use crate::addr::{first_ip, AddrPolicy, PrefixKey, SourceKey};
use crate::behaviours::{OutboundAddrGuard, PendingPerSource};
use crate::limits::{TierCounts, TierLimits};
use crate::stream;
use crate::swarm::{
    connection_limits_config, identify_behaviour, io_err, ping_behaviour, swarm_config, wrap_transport, yamux_config,
    Role,
};

/// 2段プレフィックス単位（IPv4: /32・/24、IPv6: /64・/48）の固定窓レート制限器（M15）
const MAX_RATE_ENTRIES: usize = 1024;
const RATE_WINDOW: Duration = Duration::from_secs(60);

/// リレーの同時アクティブ予約・サーキット枠に対する 2 段プレフィックス上限（M10）。
/// 単一 /24 や /48 が全 128 予約枠・全 256 サーキット枠を占有し続ける枯渇攻撃を防ぐ。
const MAX_ACTIVE_RESERVATIONS_TIER: TierLimits = TierLimits {
    per_source: 2,
    per_prefix: 8,
};
const MAX_ACTIVE_CIRCUITS_TIER: TierLimits = TierLimits {
    per_source: 4,
    per_prefix: 16,
};

#[derive(Default)]
pub struct RelayActiveSlots {
    peer_sources: HashMap<PeerId, SourceKey>,
    active_reservations: HashMap<PeerId, SourceKey>,
    reservation_tiers: TierCounts,
    active_circuits: HashMap<(PeerId, PeerId), Vec<SourceKey>>,
    circuit_tiers: TierCounts,
}

impl RelayActiveSlots {
    fn lock(shared: &Arc<Mutex<Self>>) -> MutexGuard<'_, Self> {
        match shared.lock() {
            Ok(guard) => guard,
            Err(poisoned) => poisoned.into_inner(),
        }
    }

    pub fn admits_reservation(&mut self, peer: PeerId, key: SourceKey) -> bool {
        if self.peer_sources.len() < MAX_RATE_ENTRIES || self.peer_sources.contains_key(&peer) {
            self.peer_sources.insert(peer, key);
        }
        // 既存予約の更新（renewal）は追加枠を消費しない
        if self.active_reservations.contains_key(&peer) {
            return true;
        }
        self.reservation_tiers.admits(&key, MAX_ACTIVE_RESERVATIONS_TIER)
    }

    pub fn on_reservation_accepted(&mut self, peer: PeerId) {
        if self.active_reservations.contains_key(&peer) {
            return;
        }
        if let Some(&key) = self.peer_sources.get(&peer) {
            self.active_reservations.insert(peer, key);
            self.reservation_tiers.up(&key);
        }
    }

    pub fn on_reservation_ended(&mut self, peer: &PeerId) {
        if let Some(key) = self.active_reservations.remove(peer) {
            self.reservation_tiers.down(&key);
        }
    }

    pub fn admits_circuit(&mut self, src_peer: PeerId, key: SourceKey) -> bool {
        if self.peer_sources.len() < MAX_RATE_ENTRIES || self.peer_sources.contains_key(&src_peer) {
            self.peer_sources.insert(src_peer, key);
        }
        self.circuit_tiers.admits(&key, MAX_ACTIVE_CIRCUITS_TIER)
    }

    pub fn on_circuit_opened(&mut self, src_peer: PeerId, dst_peer: PeerId) {
        if let Some(&key) = self.peer_sources.get(&src_peer) {
            self.active_circuits.entry((src_peer, dst_peer)).or_default().push(key);
            self.circuit_tiers.up(&key);
        }
    }

    pub fn on_circuit_closed(&mut self, src_peer: PeerId, dst_peer: PeerId) {
        let remove_entry = if let Some(keys) = self.active_circuits.get_mut(&(src_peer, dst_peer)) {
            if let Some(key) = keys.pop() {
                self.circuit_tiers.down(&key);
            }
            keys.is_empty()
        } else {
            false
        };
        if remove_entry {
            self.active_circuits.remove(&(src_peer, dst_peer));
        }
    }

    pub fn on_peer_disconnected(&mut self, peer: &PeerId) {
        self.on_reservation_ended(peer);
        self.peer_sources.remove(peer);
    }
}

struct PrefixWindowRateLimiter {
    window: Duration,
    strict_limit: u32,
    wide_limit: u32,
    strict: HashMap<PrefixKey, (Instant, u32)>,
    wide: HashMap<PrefixKey, (Instant, u32)>,
}

impl PrefixWindowRateLimiter {
    fn new(window: Duration, strict_limit: u32, wide_limit: u32) -> Self {
        Self {
            window,
            strict_limit,
            wide_limit,
            strict: HashMap::new(),
            wide: HashMap::new(),
        }
    }

    fn check_tier(
        map: &mut HashMap<PrefixKey, (Instant, u32)>,
        key: PrefixKey,
        now: Instant,
        window: Duration,
        limit: u32,
    ) -> bool {
        if let Some((start, count)) = map.get(&key) {
            if now.saturating_duration_since(*start) < window && *count >= limit {
                return false;
            }
        }
        true
    }

    fn ensure_capacity(
        map: &mut HashMap<PrefixKey, (Instant, u32)>,
        key: PrefixKey,
        now: Instant,
        window: Duration,
    ) -> bool {
        if map.contains_key(&key) || map.len() < MAX_RATE_ENTRIES {
            return true;
        }
        map.retain(|_, (start, _)| now.saturating_duration_since(*start) < window);
        map.len() < MAX_RATE_ENTRIES
    }

    fn bump_tier(map: &mut HashMap<PrefixKey, (Instant, u32)>, key: PrefixKey, now: Instant, window: Duration) {
        let entry = map.entry(key).or_insert((now, 0));
        if now.saturating_duration_since(entry.0) >= window {
            *entry = (now, 1);
        } else {
            entry.1 = entry.1.saturating_add(1);
        }
    }

    fn admit(&mut self, key: &SourceKey, now: Instant) -> bool {
        if !Self::check_tier(&mut self.strict, key.strict, now, self.window, self.strict_limit)
            || !Self::check_tier(&mut self.wide, key.wide, now, self.window, self.wide_limit)
        {
            return false;
        }
        // エントリ上限到達かつ期限切れ回収後も空きがない場合は fail-closed（M-3）
        if !Self::ensure_capacity(&mut self.strict, key.strict, now, self.window)
            || !Self::ensure_capacity(&mut self.wide, key.wide, now, self.window)
        {
            return false;
        }
        Self::bump_tier(&mut self.strict, key.strict, now, self.window);
        Self::bump_tier(&mut self.wide, key.wide, now, self.window);
        true
    }
}

/// 協力ノードからの発信（AutoNAT v2 のダイヤルバックを含む）を制限する振る舞い（M15）。
/// ブートストラップ協力ノード以外の発信は、要求元ピアの観測済み着信 IP 宛てかつプレフィックス頻度上限内のみ許可し、
/// 任意の第三者 IP への SSRF・ポートスキャン・反射攻撃を防ぐ。
#[derive(Debug)]
struct DisallowedServiceOutbound;

impl std::fmt::Display for DisallowedServiceOutbound {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("service outbound dial denied by dialback guard")
    }
}

impl std::error::Error for DisallowedServiceOutbound {}

const MAX_TRACKED_INBOUND: usize = 1024;
const DIALBACK_LIMIT_PER_SOURCE: u32 = 4;
const DIALBACK_LIMIT_PER_PREFIX: u32 = 16;

pub struct ServiceOutboundGuard {
    policy: Arc<AddrPolicy>,
    profile: Profile,
    inbound_ips: HashMap<ConnectionId, (PeerId, IpAddr)>,
    dialback_limiter: PrefixWindowRateLimiter,
}

impl ServiceOutboundGuard {
    pub fn new(policy: Arc<AddrPolicy>, profile: Profile) -> Self {
        Self {
            policy,
            profile,
            inbound_ips: HashMap::new(),
            dialback_limiter: PrefixWindowRateLimiter::new(
                RATE_WINDOW,
                DIALBACK_LIMIT_PER_SOURCE,
                DIALBACK_LIMIT_PER_PREFIX,
            ),
        }
    }

    fn peer_has_inbound_ip(&self, peer: PeerId, ip: IpAddr) -> bool {
        self.inbound_ips
            .values()
            .any(|(recorded_peer, recorded_ip)| *recorded_peer == peer && *recorded_ip == ip)
    }

    fn record_inbound(&mut self, connection_id: ConnectionId, peer: PeerId, ip: IpAddr) {
        if self.inbound_ips.len() < MAX_TRACKED_INBOUND || self.inbound_ips.contains_key(&connection_id) {
            self.inbound_ips.insert(connection_id, (peer, ip));
        }
    }

    fn forget_connection(&mut self, connection_id: &ConnectionId) {
        self.inbound_ips.remove(connection_id);
    }
}

impl NetworkBehaviour for ServiceOutboundGuard {
    type ConnectionHandler = dummy::ConnectionHandler;
    type ToSwarm = Infallible;

    fn handle_pending_outbound_connection(
        &mut self,
        _connection_id: ConnectionId,
        maybe_peer: Option<PeerId>,
        addresses: &[Multiaddr],
        _effective_role: Endpoint,
    ) -> Result<Vec<Multiaddr>, ConnectionDenied> {
        let Some(peer) = maybe_peer else {
            return Err(ConnectionDenied::new(DisallowedServiceOutbound));
        };
        if self.policy.is_allowed_node_peer(&peer) {
            return Ok(Vec::new());
        }
        if addresses.is_empty() {
            return Err(ConnectionDenied::new(DisallowedServiceOutbound));
        }
        let now = Instant::now();
        for addr in addresses {
            let Some(ip) = first_ip(addr) else {
                return Err(ConnectionDenied::new(DisallowedServiceOutbound));
            };
            if !self.peer_has_inbound_ip(peer, ip) {
                return Err(ConnectionDenied::new(DisallowedServiceOutbound));
            }
            let key = SourceKey::of_ip(ip, self.profile);
            if !self.dialback_limiter.admit(&key, now) {
                return Err(ConnectionDenied::new(DisallowedServiceOutbound));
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
        if self.policy.is_allowed_node_peer(&peer) {
            return Ok(dummy::ConnectionHandler);
        }
        let Some(ip) = first_ip(addr) else {
            return Err(ConnectionDenied::new(DisallowedServiceOutbound));
        };
        if !self.peer_has_inbound_ip(peer, ip) {
            return Err(ConnectionDenied::new(DisallowedServiceOutbound));
        }
        Ok(dummy::ConnectionHandler)
    }

    fn on_swarm_event(&mut self, event: FromSwarm) {
        match event {
            FromSwarm::ConnectionEstablished(established) => {
                if !established.endpoint.is_relayed() {
                    if let ConnectedPoint::Listener { send_back_addr, .. } = established.endpoint {
                        if let Some(ip) = first_ip(send_back_addr) {
                            self.record_inbound(established.connection_id, established.peer_id, ip);
                        }
                    }
                }
            }
            FromSwarm::ConnectionClosed(closed) => {
                self.forget_connection(&closed.connection_id);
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

/// 協力ノード（--service）の振る舞い（relay_client・DCUtR・AutoNAT クライアントを持たない）
#[derive(NetworkBehaviour)]
pub struct ServiceBehaviour {
    pub limits: connection_limits::Behaviour,
    pub outbound_addr_guard: OutboundAddrGuard,
    pub service_outbound_guard: ServiceOutboundGuard,
    pub pending_per_source: PendingPerSource,
    /// 待ち合わせの要求の接続元（--meet 時だけ）
    pub meet_sources: Toggle<MeetSources>,
    pub identify: identify::Behaviour,
    pub ping: ping::Behaviour,
    pub relay_server: Toggle<relay::Behaviour>,
    /// 到達性の確認に応える側（インターネットのみ）
    pub autonat_server: Toggle<autonat::v2::server::Behaviour>,
    /// 待ち合わせストリーム（--meet 有効時のみ組み込む・M11）
    pub streams: Toggle<stream::Behaviour>,
}

/// 協力ノード Swarm の組み立て条件
pub struct ServiceSwarmOptions {
    pub keypair: Keypair,
    pub policy: Arc<AddrPolicy>,
    pub profile: Profile,
    pub relay: bool,
    pub meet: Option<Arc<MeetService>>,
    pub relay_slots: Option<Arc<Mutex<RelayActiveSlots>>>,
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
    let profile = options.profile;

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
        let mut config = relay::Config {
            max_reservations: 128,
            max_reservations_per_peer: 1,
            max_circuits: 256,
            max_circuits_per_peer: 4,
            max_circuit_duration: Duration::from_secs(30 * 60),
            max_circuit_bytes: 8 * 1024 * 1024,
            ..relay::Config::default()
        };
        // IPv4 /24・IPv6 /64・/48 単位のウィンドウレート制限＋同時アクティブ枠制限（M15 / M10）
        let mut reservation_limiter = PrefixWindowRateLimiter::new(RATE_WINDOW, 8, 24);
        let reservation_slots = options.relay_slots.clone();
        config
            .reservation_rate_limiters
            .push(Box::new(move |peer: PeerId, addr: &Multiaddr, _now| {
                match SourceKey::of_addr(addr, profile) {
                    Some(key) => {
                        let active_ok = reservation_slots
                            .as_ref()
                            .is_none_or(|slots| RelayActiveSlots::lock(slots).admits_reservation(peer, key));
                        active_ok && reservation_limiter.admit(&key, Instant::now())
                    }
                    None => true,
                }
            }));
        let mut circuit_limiter = PrefixWindowRateLimiter::new(RATE_WINDOW, 16, 48);
        let circuit_slots = options.relay_slots;
        config
            .circuit_src_rate_limiters
            .push(Box::new(move |peer: PeerId, addr: &Multiaddr, _now| {
                match SourceKey::of_addr(addr, profile) {
                    Some(key) => {
                        let active_ok = circuit_slots
                            .as_ref()
                            .is_none_or(|slots| RelayActiveSlots::lock(slots).admits_circuit(peer, key));
                        active_ok && circuit_limiter.admit(&key, Instant::now())
                    }
                    None => true,
                }
            }));
        Some(relay::Behaviour::new(local_peer, config))
    } else {
        None
    };

    let meet_enabled = options.meet.is_some();
    let behaviour = ServiceBehaviour {
        limits: connection_limits::Behaviour::new(connection_limits_config(role_limits)),
        outbound_addr_guard: OutboundAddrGuard::new(Arc::clone(&options.policy)),
        service_outbound_guard: ServiceOutboundGuard::new(options.policy, profile),
        pending_per_source: PendingPerSource::new(role_limits.pending_per_source, profile),
        meet_sources: Toggle::from(options.meet.map(|service| MeetSources::new(service, profile))),
        identify: identify_behaviour(&keypair),
        ping: ping_behaviour(),
        relay_server: Toggle::from(relay_server),
        autonat_server: Toggle::from(internet.then(autonat::v2::server::Behaviour::default)),
        streams: Toggle::from(meet_enabled.then(stream::Behaviour::new)),
    };

    Ok(Swarm::new(transport, behaviour, local_peer, swarm_config()))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ma(s: &str) -> Multiaddr {
        s.parse().unwrap_or_else(|_| Multiaddr::empty())
    }

    #[test]
    fn service_outbound_guard_restricts_dialback_to_observed_ip_and_rate() {
        let policy = Arc::new(AddrPolicy::new(Profile::Internet, false));
        let bootstrap = PeerId::random();
        let bootstrap_addr = ma("/ip4/8.8.8.8/tcp/4001");
        policy.allow_node(bootstrap, &bootstrap_addr);

        let mut guard = ServiceOutboundGuard::new(policy, Profile::Internet);
        let client = PeerId::random();
        let observed_ip: IpAddr = [203, 0, 114, 5].into();
        let conn_in = ConnectionId::new_unchecked(10);
        let conn_out = ConnectionId::new_unchecked(11);
        guard.record_inbound(conn_in, client, observed_ip);

        // 登録済みブートストラップノードは着信履歴がなくても発信許可
        assert!(guard
            .handle_pending_outbound_connection(
                conn_out,
                Some(bootstrap),
                std::slice::from_ref(&bootstrap_addr),
                Endpoint::Dialer,
            )
            .is_ok());

        // 第三者 IP（SSRF 標的）へのダイヤルバックは拒否
        let victim = ma("/ip4/198.51.101.9/tcp/443");
        assert!(guard
            .handle_pending_outbound_connection(
                conn_out,
                Some(client),
                std::slice::from_ref(&victim),
                Endpoint::Dialer,
            )
            .is_err());

        // 自身の観測済み IP へのダイヤルバックはレート上限まで許可し、超過分は拒否
        let self_dialback = ma("/ip4/203.0.114.5/tcp/4001");
        for _ in 0..DIALBACK_LIMIT_PER_SOURCE {
            assert!(guard
                .handle_pending_outbound_connection(
                    conn_out,
                    Some(client),
                    std::slice::from_ref(&self_dialback),
                    Endpoint::Dialer,
                )
                .is_ok());
        }
        assert!(guard
            .handle_pending_outbound_connection(
                conn_out,
                Some(client),
                std::slice::from_ref(&self_dialback),
                Endpoint::Dialer,
            )
            .is_err());

        // 着信切断後は再発信不可
        guard.forget_connection(&conn_in);
        assert!(guard
            .handle_established_outbound_connection(conn_out, client, &self_dialback, Endpoint::Dialer, PortUse::New)
            .is_err());
    }

    #[test]
    fn prefix_window_rate_limiter_enforces_ipv6_64_and_48_caps() {
        let mut limiter = PrefixWindowRateLimiter::new(RATE_WINDOW, 2, 3);
        let now = Instant::now();
        let key = |s: &str| {
            let ip: IpAddr = s.parse().unwrap_or(std::net::Ipv6Addr::UNSPECIFIED.into());
            SourceKey::of_ip(ip, Profile::Internet)
        };
        let a1 = key("2400:4050:1:2::1");
        let a2 = key("2400:4050:1:2:ffff::2");
        let b1 = key("2400:4050:1:3::1");
        let other = key("2400:4050:2:1::1");
        assert!(limiter.admit(&a1, now));
        assert!(limiter.admit(&a2, now));
        assert!(!limiter.admit(&a2, now));
        assert!(limiter.admit(&b1, now));
        assert!(!limiter.admit(&b1, now));
        assert!(limiter.admit(&other, now));
    }

    #[test]
    fn prefix_window_rate_limiter_fails_closed_when_full() {
        let mut limiter = PrefixWindowRateLimiter::new(RATE_WINDOW, 4, 16);
        let now = Instant::now();
        for i in 0..MAX_RATE_ENTRIES {
            let b1 = u8::try_from((i >> 8) & 0xff).unwrap_or(0);
            let b2 = u8::try_from(i & 0xff).unwrap_or(0);
            let ip = IpAddr::V4(std::net::Ipv4Addr::new(10, b1, b2, 1));
            let key = SourceKey::of_ip(ip, Profile::Internet);
            assert!(limiter.admit(&key, now));
        }
        // 未登録の新規送信元はテーブル満杯の間 fail-closed で拒否される（M-3）
        let overflow = SourceKey::of_ip(IpAddr::V4(std::net::Ipv4Addr::new(198, 51, 100, 7)), Profile::Internet);
        assert!(!limiter.admit(&overflow, now));
        // 窓経過後は期限切れ回収により再び受け入れられる
        let later = now
            .checked_add(RATE_WINDOW.saturating_add(Duration::from_secs(1)))
            .unwrap_or(now);
        assert!(limiter.admit(&overflow, later));
    }

    #[test]
    fn relay_active_slots_enforces_concurrent_per_source_and_per_prefix_caps() {
        let mut slots = RelayActiveSlots::default();
        let key = |last_octet: u8| {
            SourceKey::of_ip(
                IpAddr::V4(std::net::Ipv4Addr::new(198, 51, 101, last_octet)),
                Profile::Internet,
            )
        };
        // 単一 IP からの同時アクティブ予約は per_source (2) まで
        let same_ip = key(1);
        let p1 = PeerId::random();
        let p2 = PeerId::random();
        let p3 = PeerId::random();
        assert!(slots.admits_reservation(p1, same_ip));
        slots.on_reservation_accepted(p1);
        assert!(slots.admits_reservation(p2, same_ip));
        slots.on_reservation_accepted(p2);
        assert!(!slots.admits_reservation(p3, same_ip));
        // 既存予約の更新は追加枠を消費しない
        assert!(slots.admits_reservation(p1, same_ip));

        // 同一 /24 からの同時アクティブ予約は per_prefix (8) まで
        let mut prefix_peers = vec![p1, p2];
        for octet in 2u8..=7 {
            let p = PeerId::random();
            assert!(slots.admits_reservation(p, key(octet)));
            slots.on_reservation_accepted(p);
            prefix_peers.push(p);
        }
        let overflow_peer = PeerId::random();
        assert!(!slots.admits_reservation(overflow_peer, key(200)));

        // 切断または期限切れで枠が解放される
        slots.on_peer_disconnected(&p1);
        assert!(slots.admits_reservation(overflow_peer, key(200)));

        // サーキット同時アクティブ枠の上限（per_source = 4）とクローズ解放
        let src = PeerId::random();
        let dst = PeerId::random();
        let ckey = key(50);
        for _ in 0..MAX_ACTIVE_CIRCUITS_TIER.per_source {
            assert!(slots.admits_circuit(src, ckey));
            slots.on_circuit_opened(src, dst);
        }
        assert!(!slots.admits_circuit(src, ckey));
        slots.on_circuit_closed(src, dst);
        assert!(slots.admits_circuit(src, ckey));
    }
}
