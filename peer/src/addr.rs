//! 宛先の規則（protocol/ipc.md 5章）と、すべてのダイヤルに規則を掛ける Transport の包み

use std::collections::{HashMap, HashSet, VecDeque};
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr};
use std::pin::Pin;
use std::sync::{Arc, Mutex, MutexGuard};
use std::task::{Context, Poll};
use std::time::{Duration, Instant};

use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::{Boxed, DialOpts, ListenerId, Transport, TransportError, TransportEvent};
use libp2p::multiaddr::Protocol;
use libp2p::{Multiaddr, PeerId};
use sbq_protocol::invite;
use sbq_protocol::network::Profile;

/// 1ピアあたりの宛先の上限
pub const MAX_ADDRS_PER_PEER: usize = 8;
/// 失敗した宛先を再試行しない時間
pub const FAILED_ADDR_BACKOFF: Duration = Duration::from_secs(60);
const MAX_FAILED_ENTRIES: usize = 1024;
/// 覚える協力ノードの宛先の上限（指定は16件まで。Identify で知った同じノードの別の宛先を含む）
const MAX_NODE_ADDRS: usize = 64;
/// 利用者が許可した私設アドレスの記憶上限（FIFO で古い項目から追い出す）
const MAX_ALLOWED_PRIVATE: usize = 64;

/// IP アドレスの区分
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum IpClass {
    Loopback,
    /// 私設（10/8・172.16/12・192.168/16・ULA fc00::/7）
    Private,
    Public,
    /// どの profile でも使わない（未指定・マルチキャスト・link-local・共有アドレス空間・予約済み・文書用・射影）
    Forbidden,
}

fn classify_v4(ip: Ipv4Addr) -> IpClass {
    let [a, b, c, _] = ip.octets();
    if ip.is_loopback() {
        return IpClass::Loopback;
    }
    if a == 10 || (a == 172 && (16..=31).contains(&b)) || (a == 192 && b == 168) {
        return IpClass::Private;
    }
    let forbidden = a == 0
        || ip.is_link_local()
        || (a == 100 && (64..=127).contains(&b))
        || ip.is_multicast()
        || a >= 240
        || ip.is_broadcast()
        || (a == 192 && b == 0 && c == 2)
        || (a == 198 && b == 51 && c == 100)
        || (a == 203 && b == 0 && c == 113)
        || (a == 198 && (18..=19).contains(&b))
        || (a == 192 && b == 0 && c == 0)
        // 6to4 の中継の範囲（RFC 7526 で廃止）
        || (a == 192 && b == 88 && c == 99);
    if forbidden {
        return IpClass::Forbidden;
    }
    IpClass::Public
}

fn classify_v6(ip: Ipv6Addr) -> IpClass {
    if ip.is_loopback() {
        return IpClass::Loopback;
    }
    let seg = ip.segments();
    let first = seg.first().copied().unwrap_or(0);
    let second = seg.get(1).copied().unwrap_or(0);
    if (first & 0xfe00) == 0xfc00 {
        return IpClass::Private;
    }
    let ipv4_embedded = seg.get(..5).is_some_and(|s| s.iter().all(|&x| x == 0))
        && matches!(seg.get(5).copied(), Some(0) | Some(0xffff));
    // 100::/64（捨てるためのアドレス）
    let discard = first == 0x0100 && seg.get(1..4).is_some_and(|s| s.iter().all(|&x| x == 0));
    let forbidden = ip.is_unspecified()
        || ipv4_embedded
        || discard
        || (first & 0xffc0) == 0xfe80
        // サイトローカル（fec0::/10。廃止された私設の範囲）
        || (first & 0xffc0) == 0xfec0
        || (first & 0xff00) == 0xff00
        || (first == 0x2001 && second == 0x0db8)
        // Teredo（2001::/32。IPv4 の NAT の内側へのトンネル）
        || (first == 0x2001 && second == 0x0000)
        || (first == 0x0064 && second == 0xff9b);
    if forbidden {
        return IpClass::Forbidden;
    }
    // 6to4（2002::/16）は、埋め込んだ IPv4 がインターネット上のアドレスのときだけ使う（私設の IPv4 を包んで、
    // 規則を抜けさせない）
    if first == 0x2002 {
        let third = seg.get(2).copied().unwrap_or(0);
        let [a, b] = second.to_be_bytes();
        let [c, d] = third.to_be_bytes();
        return match classify_v4(Ipv4Addr::new(a, b, c, d)) {
            IpClass::Public => IpClass::Public,
            _ => IpClass::Forbidden,
        };
    }
    IpClass::Public
}

pub fn classify(ip: IpAddr) -> IpClass {
    match ip {
        IpAddr::V4(v4) => classify_v4(v4),
        IpAddr::V6(v6) => classify_v6(v6),
    }
}

/// multiaddr の先頭の IP（なければ None）
pub fn first_ip(addr: &Multiaddr) -> Option<IpAddr> {
    match addr.iter().next()? {
        Protocol::Ip4(ip) => Some(IpAddr::V4(ip)),
        Protocol::Ip6(ip) => Some(IpAddr::V6(ip)),
        _ => None,
    }
}

/// 直接の宛先の形（ip/tcp・ip/udp/quic-v1）なら、その IP
fn direct_ip(parts: &[Protocol<'_>]) -> Option<IpAddr> {
    let (ip, rest) = match parts {
        [Protocol::Ip4(ip), rest @ ..] => (IpAddr::V4(*ip), rest),
        [Protocol::Ip6(ip), rest @ ..] => (IpAddr::V6(*ip), rest),
        _ => return None,
    };
    match rest {
        [Protocol::Tcp(_)] | [Protocol::Udp(_), Protocol::QuicV1] => Some(ip),
        _ => None,
    }
}

/// 宛先として受け付ける形か。受け付けるのは決めた並びだけ:
/// - 直接: `ip/tcp`・`ip/udp/quic-v1`（末尾の `/p2p/<PeerId>` は許す）
/// - 中継経由: `[直接の形]/p2p/<中継>/p2p-circuit[/p2p/<宛先>]` と `/p2p/<中継>/p2p-circuit[/p2p/<宛先>]`
///
/// この形の中では、先頭の IP が唯一の IP になる（ほかの規則は先頭の IP を見る）。libp2p-tcp は multiaddr の末尾の
/// IP へつなぐので、IP を2つ重ねた宛先で先頭だけを確かめる規則を抜けられた（監査 2026-11-13 P3）
pub fn has_known_shape(addr: &Multiaddr) -> bool {
    let parts: Vec<Protocol<'_>> = addr.iter().collect();
    let Some(circuit) = parts.iter().position(|p| matches!(p, Protocol::P2pCircuit)) else {
        let direct = match parts.as_slice() {
            [rest @ .., Protocol::P2p(_)] => rest,
            all => all,
        };
        return direct_ip(direct).is_some();
    };
    let (before, after) = parts.split_at(circuit);
    // p2p-circuit の後は、宛先の /p2p/<PeerId> だけ（中継の入れ子は受け付けない）
    if !matches!(after, [Protocol::P2pCircuit] | [Protocol::P2pCircuit, Protocol::P2p(_)]) {
        return false;
    }
    // p2p-circuit の前は /p2p/<中継> で終わり、その前は空か直接の形
    match before {
        [Protocol::P2p(_)] => true,
        [relay @ .., Protocol::P2p(_)] => direct_ip(relay).is_some(),
        _ => false,
    }
}

/// インターネット上の直接の宛先（到達性の確認に送ってよい自分のアドレスの候補）か
pub fn is_public_direct(addr: &Multiaddr) -> bool {
    has_known_shape(addr) && !is_circuit(addr) && first_ip(addr).map(classify) == Some(IpClass::Public)
}

/// 接続元を数える単位（2段。接続・確立前の接続・待ち合わせの要求と預かりもの・合言葉の照合の上限で共通）。
///
/// strict は1つの接続元（IPv4 のアドレス、IPv6 の /64。家庭や端末1台の単位。IPv6 の利用者は /64 の中でアドレスを
/// いくらでも替えられるので、/128 では数えない）。wide はまわりの接続元をまとめたアドレス帯（IPv4 の /24、IPv6 の
/// /48）。CGNAT（IPv4）や IPoE（共有の /48 から /56・/64 を配る IPv6）では、別の利用者どうしが同じ /24・/48 を
/// 分け合うので、wide の上限は strict より緩くする（1人がアドレスを替えて上限を逃れるのは、wide で止める）。
/// 長さが段と種類で違う（4・3・8・6 バイト）ので、別の段・別の種類の値と重ならない
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct SourceKey {
    pub strict: Vec<u8>,
    pub wide: Vec<u8>,
}

impl SourceKey {
    /// 接続元の IP から作る。ローカル（同じ PC・同じ LAN）では LAN 全体が同じ帯に入るので、どちらの段も IP そのもの
    /// （1台の機器で LAN の相手を締め出させない）。IPv4 射影の IPv6 は IPv4 として数える
    pub fn of_ip(ip: IpAddr, profile: Profile) -> SourceKey {
        let octets = match ip.to_canonical() {
            IpAddr::V4(v4) => v4.octets().to_vec(),
            IpAddr::V6(v6) => v6.octets().to_vec(),
        };
        let (strict, wide) = match profile {
            Profile::Local => (octets.len(), octets.len()),
            Profile::Internet if octets.len() == 4 => (4, 3),
            Profile::Internet => (8, 6),
        };
        SourceKey {
            strict: octets.get(..strict).map(<[u8]>::to_vec).unwrap_or_default(),
            wide: octets.get(..wide).map(<[u8]>::to_vec).unwrap_or_default(),
        }
    }

    /// 接続元のアドレス（先頭の IP）から作る。IP を持たない（中継経由の）接続は None
    pub fn of_addr(addr: &Multiaddr, profile: Profile) -> Option<SourceKey> {
        first_ip(addr).map(|ip| SourceKey::of_ip(ip, profile))
    }

    /// 接続元の分からない要求をまとめて数える値（どの接続元の値とも重ならない）
    pub fn unknown() -> SourceKey {
        SourceKey {
            strict: Vec::new(),
            wide: Vec::new(),
        }
    }
}

/// 中継経由のアドレスか
pub fn is_circuit(addr: &Multiaddr) -> bool {
    addr.iter().any(|p| matches!(p, Protocol::P2pCircuit))
}

/// DNS 名を含むか
fn has_dns(addr: &Multiaddr) -> bool {
    addr.iter().any(|p| {
        matches!(
            p,
            Protocol::Dns(_) | Protocol::Dns4(_) | Protocol::Dns6(_) | Protocol::Dnsaddr(_)
        )
    })
}

/// 末尾の /p2p/<PeerId> を除く
pub fn without_peer_id(addr: &Multiaddr) -> Multiaddr {
    let mut out = addr.clone();
    if matches!(out.iter().last(), Some(Protocol::P2p(_))) {
        out.pop();
    }
    out
}

/// 中継経由のアドレスの、中継のピア（/p2p/<中継>/p2p-circuit の <中継>。中継経由でなければ None）
pub fn relay_of(addr: &Multiaddr) -> Option<PeerId> {
    let mut last_peer = None;
    for p in addr.iter() {
        match p {
            Protocol::P2p(peer) => last_peer = Some(peer),
            Protocol::P2pCircuit => return last_peer,
            _ => {}
        }
    }
    None
}

/// 末尾の /p2p/<PeerId>
pub fn peer_id_of(addr: &Multiaddr) -> Option<PeerId> {
    match addr.iter().last()? {
        Protocol::P2p(peer) => Some(peer),
        _ => None,
    }
}

/// 宛先の規則の可変状態（単一 Mutex で管理し、入れ子ロックと一貫性ズレを防ぐ）
#[derive(Default)]
struct PolicyState {
    /// 利用者が指定した協力ノードの宛先（relay_only のとき、直接つないでよい宛先）
    node_addrs: HashSet<Multiaddr>,
    /// 利用者が指定した協力ノード（relay_only のとき、中継として使ってよいピア）
    node_peers: HashSet<PeerId>,
    /// 利用者が許可した私設アドレス（internet の招待の allowPrivate。相手ピアと正確な宛先の組で上限を保つ）
    allowed_private: VecDeque<(Option<PeerId>, Multiaddr)>,
    /// 失敗した宛先と時刻
    failed: HashMap<Multiaddr, Instant>,
}

/// 宛先の規則
pub struct AddrPolicy {
    profile: Profile,
    /// 直接接続を使わない（直接つなぐ相手は協力ノードだけ。ほかの相手へは協力ノードの中継経由でだけつなぐ）
    relay_only: bool,
    state: Mutex<PolicyState>,
}

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    match m.lock() {
        Ok(g) => g,
        Err(poisoned) => poisoned.into_inner(),
    }
}

impl AddrPolicy {
    pub fn new(profile: Profile, relay_only: bool) -> AddrPolicy {
        AddrPolicy {
            profile,
            relay_only,
            state: Mutex::new(PolicyState::default()),
        }
    }

    /// IP の区分が、この profile の宛先として使えるか（利用者の許可を含む）
    fn ip_usable_in(&self, state: &PolicyState, peer: Option<PeerId>, addr: &Multiaddr, ip: IpAddr) -> bool {
        match (self.profile, classify(ip)) {
            (_, IpClass::Forbidden) => false,
            (Profile::Local, IpClass::Loopback | IpClass::Private) => true,
            (Profile::Local, IpClass::Public) => false,
            (Profile::Internet, IpClass::Public) => true,
            (Profile::Internet, IpClass::Private) => {
                if self.relay_only {
                    return false;
                }
                let base = without_peer_id(addr);
                state.allowed_private.iter().any(|(allowed_peer, allowed_addr)| {
                    *allowed_addr == base
                        && match (peer, allowed_peer) {
                            (Some(p), Some(ap)) => p == *ap,
                            (Some(_), None) => true,
                            (None, _) => true,
                        }
                })
            }
            (Profile::Internet, IpClass::Loopback) => false,
        }
    }

    /// 利用者が指定した協力ノードとその宛先を覚える（relay_only のとき、直接つないでよい唯一の相手になる）。
    /// profile で使えない宛先は覚えない
    pub fn allow_node(&self, peer: PeerId, addr: &Multiaddr) {
        let base = without_peer_id(addr);
        if is_circuit(&base) {
            return;
        }
        let mut state = lock(&self.state);
        if !self.profile_allows_in(&state, Some(peer), &base) {
            return;
        }
        if state.node_addrs.len() < MAX_NODE_ADDRS {
            state.node_addrs.insert(base);
            state.node_peers.insert(peer);
        }
    }

    /// 「直接接続を使わない」のとき、最初につなぐ相手が協力ノードか。
    /// 相手の直接のアドレスにも、利用者が指定していない中継にも、自分の IP を見せない
    fn first_hop_allowed_in(&self, state: &PolicyState, addr: &Multiaddr) -> bool {
        if !self.relay_only {
            return true;
        }
        match relay_of(addr) {
            // 中継経由: 中継が協力ノードであること（中継そのものへの接続は、直接の宛先として下の規則に掛かる）
            Some(relay) => state.node_peers.contains(&relay),
            // 直接: 協力ノードの宛先であること
            None => state.node_addrs.contains(&without_peer_id(addr)),
        }
    }

    /// この profile の宛先として形と IP の区分が合うか
    fn profile_allows_in(&self, state: &PolicyState, peer: Option<PeerId>, addr: &Multiaddr) -> bool {
        if has_dns(addr) || !has_known_shape(addr) {
            return false;
        }
        match addr.iter().next() {
            Some(Protocol::Ip4(_)) | Some(Protocol::Ip6(_)) => {
                first_ip(addr).is_some_and(|ip| self.ip_usable_in(state, peer, addr, ip))
            }
            // /p2p/<relay>/p2p-circuit/... は中継のピアへの接続で規則を掛ける
            Some(Protocol::P2p(_)) => is_circuit(addr),
            _ => false,
        }
    }

    fn usable_in(&self, state: &PolicyState, peer: Option<PeerId>, addr: &Multiaddr) -> bool {
        self.profile_allows_in(state, peer, addr) && self.first_hop_allowed_in(state, addr)
    }

    /// 招待などで得た宛先を、この profile と設定で使えるか（失敗の待ちは見ない）
    pub fn usable(&self, addr: &Multiaddr) -> bool {
        let state = lock(&self.state);
        self.usable_in(&state, peer_id_of(addr), addr)
    }

    /// 特定の相手ピアに対する宛先として使えるか（私設アドレス許可はその相手ピアに限定する）
    pub fn usable_for(&self, peer: Option<PeerId>, addr: &Multiaddr) -> bool {
        let state = lock(&self.state);
        self.usable_in(&state, peer.or_else(|| peer_id_of(addr)), addr)
    }

    /// 私設アドレスの直接の宛先か（internet の招待で利用者に見せるもの。既知の直接形に限る）
    pub fn is_private(addr: &Multiaddr) -> bool {
        has_known_shape(addr) && !is_circuit(addr) && first_ip(addr).is_some_and(|ip| classify(ip) == IpClass::Private)
    }

    /// 利用者が許可した私設アドレスを、指定した相手ピアの正確な宛先として足す（上限超過時は最古を追い出す）
    pub fn allow_private_for(&self, peer: Option<PeerId>, addr: &Multiaddr) {
        if self.relay_only || !Self::is_private(addr) {
            return;
        }
        let base = without_peer_id(addr);
        let entry = (peer, base);
        let mut state = lock(&self.state);
        if !state.allowed_private.contains(&entry) {
            if state.allowed_private.len() >= MAX_ALLOWED_PRIVATE {
                state.allowed_private.pop_front();
            }
            state.allowed_private.push_back(entry);
        }
    }

    /// テスト・互換用: ピア指定なしの私設アドレス許可
    #[cfg(test)]
    pub fn allow_private(&self, addr: &Multiaddr) {
        self.allow_private_for(None, addr);
    }

    /// 届いた接続の接続元を受け付けるか。ローカル（同じPC・同じLAN）では、loopback と私設アドレスからだけ受け付ける。
    /// 待受は LAN 側にも開くので、インターネット上のアドレスから届いた接続は、暗号の手続きを始める前に閉じる。
    /// 中継経由の接続は接続元の IP を持たないので、ここでは断らない
    pub fn accepts_source(&self, addr: &Multiaddr) -> bool {
        match (self.profile, first_ip(addr)) {
            (Profile::Local, Some(ip)) => matches!(classify(ip), IpClass::Loopback | IpClass::Private),
            _ => true,
        }
    }

    /// 招待に入れる順番（小さいほど先）。同じ LAN の相手が使う私設アドレスを先にし、同じ PC でしか使えない
    /// loopback を最後にする（招待に入るのは8件までなので、LAN のアドレスが切り捨てられないように）
    pub fn invite_rank(addr: &Multiaddr) -> u8 {
        if is_circuit(addr) {
            return 1;
        }
        match first_ip(addr).map(classify) {
            Some(IpClass::Loopback) => 2,
            _ => 0,
        }
    }

    /// 招待に入れる宛先を候補から選ぶ。同じ LAN の相手が使う宛先を先にし（invite_rank）、PeerId を外し、広告して
    /// よい宛先だけを、重複なく、招待の上限まで入れる
    pub fn invite_addrs(&self, mut candidates: Vec<Multiaddr>) -> Vec<Vec<u8>> {
        candidates.sort_by_key(AddrPolicy::invite_rank);
        let mut out: Vec<Vec<u8>> = Vec::new();
        for a in candidates {
            let a = without_peer_id(&a);
            if !self.advertisable(&a) {
                continue;
            }
            let bytes = a.to_vec();
            if bytes.len() > invite::MAX_ADDR_BYTES || out.contains(&bytes) {
                continue;
            }
            out.push(bytes);
            if out.len() >= invite::MAX_ADDRS {
                break;
            }
        }
        out
    }

    /// 「直接接続を使わない」か
    pub fn relay_only(&self) -> bool {
        self.relay_only
    }

    /// 自分のアドレスとして広告してよいか（「直接接続を使わない」のときは中継経由のアドレスだけ）
    pub fn advertisable(&self, addr: &Multiaddr) -> bool {
        if is_circuit(addr) {
            return !has_dns(addr);
        }
        if self.relay_only {
            return false;
        }
        matches!(
            (self.profile, first_ip(addr).map(classify)),
            (Profile::Local, Some(IpClass::Loopback | IpClass::Private)) | (Profile::Internet, Some(IpClass::Public))
        )
    }

    /// 待受のアドレスを、そのまま自分のアドレス（外から届く宛先。Identify に載る）にしてよいか。協力ノードの
    /// インターネットのグローバルなアドレスだけにする（協力ノードは中継の予約の応答で自分のアドレスを返す。到達性の
    /// 確認を待つと、起動した直後の予約を断ることになる）。ふつうのプレイヤーのインターネットのアドレスは、到達性の
    /// 確認（AutoNAT）で決める。ローカル（同じPC・同じLAN）では載せない。Identify は招待を持たない相手にも届くので、
    /// 待受のポートにつないだだけの LAN の機器に、この PC の私設アドレスの一覧（VPN・仮想の NIC を含む）を配らない
    /// （監査 2026-11-13 P10。相手への宛先は招待で渡し、つなぎ直すのは招待で接続した側）
    pub fn listen_is_external(&self, service: bool, addr: &Multiaddr) -> bool {
        service && !is_circuit(addr) && self.advertisable(addr)
    }

    /// ダイヤルしてよいか（失敗の待ちも見る）
    pub fn allows_dial(&self, addr: &Multiaddr) -> bool {
        let state = lock(&self.state);
        if !self.usable_in(&state, peer_id_of(addr), addr) {
            return false;
        }
        let key = without_peer_id(addr);
        match state.failed.get(&key) {
            Some(at) => at.elapsed() >= FAILED_ADDR_BACKOFF,
            None => true,
        }
    }

    /// 失敗した宛先を覚える
    pub fn record_failure(&self, addr: &Multiaddr) {
        let mut state = lock(&self.state);
        state.failed.retain(|_, at| at.elapsed() < FAILED_ADDR_BACKOFF);
        if state.failed.len() < MAX_FAILED_ENTRIES {
            state.failed.insert(without_peer_id(addr), Instant::now());
        }
    }

    /// 使える宛先だけを、上限まで残す
    pub fn filter_addrs(&self, addrs: impl IntoIterator<Item = Multiaddr>) -> Vec<Multiaddr> {
        self.filter_addrs_inner(None, addrs)
    }

    /// 特定の相手ピアに対して使える宛先だけを、上限まで残す
    pub fn filter_addrs_for(&self, peer: PeerId, addrs: impl IntoIterator<Item = Multiaddr>) -> Vec<Multiaddr> {
        self.filter_addrs_inner(Some(peer), addrs)
    }

    fn filter_addrs_inner(&self, peer: Option<PeerId>, addrs: impl IntoIterator<Item = Multiaddr>) -> Vec<Multiaddr> {
        let state = lock(&self.state);
        let mut out: Vec<Multiaddr> = Vec::new();
        for a in addrs {
            let a = without_peer_id(&a);
            if self.usable_in(&state, peer, &a) && !out.contains(&a) {
                out.push(a);
                if out.len() >= MAX_ADDRS_PER_PEER {
                    break;
                }
            }
        }
        out
    }
}

/// すべてのダイヤルに宛先の規則を掛ける Transport
pub struct FilteredTransport {
    inner: Boxed<(PeerId, StreamMuxerBox)>,
    policy: Arc<AddrPolicy>,
}

impl FilteredTransport {
    pub fn new(inner: Boxed<(PeerId, StreamMuxerBox)>, policy: Arc<AddrPolicy>) -> FilteredTransport {
        FilteredTransport { inner, policy }
    }
}

impl Transport for FilteredTransport {
    type Output = (PeerId, StreamMuxerBox);
    type Error = std::io::Error;
    type ListenerUpgrade = <Boxed<(PeerId, StreamMuxerBox)> as Transport>::ListenerUpgrade;
    type Dial = <Boxed<(PeerId, StreamMuxerBox)> as Transport>::Dial;

    fn listen_on(&mut self, id: ListenerId, addr: Multiaddr) -> Result<(), TransportError<Self::Error>> {
        self.inner.listen_on(id, addr)
    }

    fn remove_listener(&mut self, id: ListenerId) -> bool {
        self.inner.remove_listener(id)
    }

    fn dial(&mut self, addr: Multiaddr, opts: DialOpts) -> Result<Self::Dial, TransportError<Self::Error>> {
        if !self.policy.allows_dial(&addr) {
            return Err(TransportError::MultiaddrNotSupported(addr));
        }
        self.inner.dial(addr, opts)
    }

    fn poll(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<TransportEvent<Self::ListenerUpgrade, Self::Error>> {
        let this = self.get_mut();
        loop {
            match Pin::new(&mut this.inner).poll(cx) {
                // 受け付けない接続元から届いた接続は、暗号の手続きを始めずに捨てる（捨てると接続が閉じる）
                Poll::Ready(TransportEvent::Incoming { ref send_back_addr, .. })
                    if !this.policy.accepts_source(send_back_addr) =>
                {
                    continue
                }
                other => return other,
            }
        }
    }
}

#[cfg(test)]
#[allow(clippy::unwrap_used)]
mod tests {
    use super::*;

    fn ma(s: &str) -> Multiaddr {
        s.parse().unwrap()
    }

    /// 招待に入れる宛先: 同じ LAN の私設アドレスを先、loopback を後にし、広告できない宛先・重複・PeerId を除く
    #[test]
    fn invite_addrs_are_ordered_and_filtered() {
        let local = AddrPolicy::new(Profile::Local, false);
        let peer = "12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN";
        let out = local.invite_addrs(vec![
            ma("/ip4/127.0.0.1/tcp/1"),
            ma(&format!("/ip4/192.168.1.2/tcp/1/p2p/{peer}")),
            ma("/ip4/8.8.8.8/tcp/1"),
            ma("/ip4/192.168.1.2/tcp/1"),
        ]);
        let text: Vec<String> = out
            .into_iter()
            .map(|b| Multiaddr::try_from(b).unwrap().to_string())
            .collect();
        assert_eq!(text, vec!["/ip4/192.168.1.2/tcp/1", "/ip4/127.0.0.1/tcp/1"]);
        // 「直接接続を使わない」では中継経由の宛先だけ
        let relay_only = AddrPolicy::new(Profile::Internet, true);
        assert!(relay_only.invite_addrs(vec![ma("/ip4/8.8.8.8/tcp/1")]).is_empty());
        assert!(relay_only.relay_only());
    }

    #[test]
    fn internet_rules() {
        let p = AddrPolicy::new(Profile::Internet, false);
        assert!(p.usable(&ma("/ip4/8.8.8.8/tcp/4001")));
        assert!(p.usable(&ma("/ip6/2400:4050::1/udp/4001/quic-v1")));
        for bad in [
            "/ip4/127.0.0.1/tcp/1",
            "/ip4/10.0.0.1/tcp/1",
            "/ip4/172.16.0.1/tcp/1",
            "/ip4/192.168.1.1/tcp/1",
            "/ip4/169.254.1.1/tcp/1",
            "/ip4/100.64.0.1/tcp/1",
            "/ip4/224.0.0.1/tcp/1",
            "/ip4/0.0.0.0/tcp/1",
            "/ip4/240.0.0.1/tcp/1",
            "/ip4/255.255.255.255/tcp/1",
            "/ip4/192.0.2.1/tcp/1",
            "/ip4/198.51.100.1/tcp/1",
            "/ip4/203.0.113.1/tcp/1",
            "/ip4/198.18.0.1/tcp/1",
            "/ip6/::1/tcp/1",
            "/ip6/::/tcp/1",
            "/ip6/fd00::1/tcp/1",
            "/ip6/fe80::1/tcp/1",
            "/ip6/ff02::1/tcp/1",
            "/ip6/::ffff:127.0.0.1/tcp/1",
            "/ip6/2001:db8::1/tcp/1",
            "/dns4/example.com/tcp/1",
        ] {
            assert!(!p.usable(&ma(bad)), "{bad}");
        }
        let private = ma("/ip4/192.168.1.5/tcp/4001");
        p.allow_private(&private);
        assert!(p.usable(&private));
        assert!(!p.usable(&ma("/ip4/192.168.1.6/tcp/4001")));
    }

    /// IP を2つ重ねた宛先など、決めた並びでない宛先は使わない。libp2p-tcp は末尾の IP へつなぐので、先頭だけを
    /// 確かめると loopback・LAN・インターネットへ抜けられた（監査 2026-11-13 P3）
    #[test]
    fn only_known_shapes_are_usable() {
        let relay = "12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN";
        let dest = "12D3KooWQYhTNQdmr3ArTeUHRYzFg94BKyTkoWBDWez9kSCVe2Xo";
        let internet = AddrPolicy::new(Profile::Internet, false);
        let local = AddrPolicy::new(Profile::Local, false);
        for good in [
            "/ip4/8.8.8.8/tcp/4001".to_owned(),
            format!("/ip4/8.8.8.8/tcp/4001/p2p/{dest}"),
            "/ip6/2400:4050::1/udp/4001/quic-v1".to_owned(),
            format!("/ip4/8.8.8.8/udp/4001/quic-v1/p2p/{relay}/p2p-circuit"),
            format!("/ip4/8.8.8.8/tcp/4001/p2p/{relay}/p2p-circuit/p2p/{dest}"),
            format!("/p2p/{relay}/p2p-circuit/p2p/{dest}"),
        ] {
            assert!(has_known_shape(&ma(&good)), "{good}");
        }
        for stacked in [
            "/ip4/1.2.3.4/tcp/1/ip4/127.0.0.1/tcp/4001".to_owned(),
            "/ip4/1.2.3.4/tcp/1/ip4/192.168.1.2/tcp/4001".to_owned(),
            "/ip4/1.2.3.4/udp/1/quic-v1/ip4/10.0.0.1/tcp/4001".to_owned(),
            "/ip4/8.8.8.8/tcp/4001/tcp/5000".to_owned(),
            "/ip4/8.8.8.8/udp/4001".to_owned(),
            format!("/ip4/1.2.3.4/tcp/1/ip4/127.0.0.1/tcp/4001/p2p/{relay}/p2p-circuit"),
            format!("/ip4/8.8.8.8/tcp/4001/p2p/{relay}/p2p-circuit/p2p/{relay}/p2p-circuit/p2p/{dest}"),
            format!("/ip4/8.8.8.8/tcp/4001/p2p-circuit/p2p/{dest}"),
        ] {
            assert!(!has_known_shape(&ma(&stacked)), "{stacked}");
            assert!(!internet.usable(&ma(&stacked)), "{stacked}");
        }
        // ローカルでも、loopback の後ろにインターネット上のアドレスを重ねた宛先は使わない
        assert!(!local.usable(&ma("/ip4/127.0.0.1/tcp/1/ip6/2400:4050::1/tcp/4001")));
        assert!(local.usable(&ma("/ip4/127.0.0.1/tcp/4001")));
    }

    /// 私設の IPv4 を包んだ IPv6 と、廃止・トンネルの範囲は使わない
    #[test]
    fn wrapped_and_deprecated_v6_ranges() {
        let ip = |s: &str| classify(s.parse::<IpAddr>().unwrap());
        assert_eq!(ip("2002:c0a8:0102::1"), IpClass::Forbidden); // 6to4 に 192.168.1.2
        assert_eq!(ip("2002:7f00:0001::1"), IpClass::Forbidden); // 6to4 に 127.0.0.1
        assert_eq!(ip("2002:0808:0808::1"), IpClass::Public); // 6to4 に 8.8.8.8
        assert_eq!(ip("2001:0:4136:e378::1"), IpClass::Forbidden); // Teredo
        assert_eq!(ip("fec0::1"), IpClass::Forbidden); // サイトローカル
        assert_eq!(ip("100::1"), IpClass::Forbidden); // 捨てるためのアドレス
        assert_eq!(ip("64:ff9b:1::c0a8:102"), IpClass::Forbidden); // ローカル用の NAT64
        assert_eq!(ip("2001:4860::8888"), IpClass::Public);
        assert_eq!(ip("192.88.99.1"), IpClass::Forbidden); // 廃止された 6to4 の中継
        assert_eq!(ip("11.88.99.1"), IpClass::Public); // 撮影用コンテナの「インターネット」
    }

    #[test]
    fn public_direct_candidates() {
        assert!(is_public_direct(&ma("/ip4/8.8.8.8/tcp/4001")));
        assert!(is_public_direct(&ma("/ip6/2400:4050::1/udp/4001/quic-v1")));
        for bad in [
            "/ip4/192.168.1.2/tcp/4001",
            "/ip4/127.0.0.1/tcp/4001",
            "/ip6/fe80::1/tcp/4001",
            "/ip4/1.2.3.4/tcp/1/ip4/192.168.1.2/tcp/4001",
        ] {
            assert!(!is_public_direct(&ma(bad)), "{bad}");
        }
    }

    #[test]
    fn local_rules() {
        let p = AddrPolicy::new(Profile::Local, false);
        assert!(p.usable(&ma("/ip4/127.0.0.1/tcp/4001")));
        assert!(p.usable(&ma("/ip4/192.168.1.1/tcp/4001")));
        assert!(!p.usable(&ma("/ip4/8.8.8.8/tcp/4001")));
        assert!(!p.usable(&ma("/ip4/169.254.1.1/tcp/4001")));
    }

    /// 「直接接続を使わない」: 直接つなぐのは利用者が指定した協力ノードだけ。相手の直接のアドレスにも、
    /// 指定していない中継にもつながない（自分の IP を見せない）。自分の直接のアドレスは広告しない
    #[test]
    fn listen_addresses_that_are_external() {
        // 協力ノードは、インターネットのグローバルな待受をすぐ自分のアドレスにする（予約の応答に載せる）
        let internet = AddrPolicy::new(Profile::Internet, false);
        assert!(internet.listen_is_external(true, &ma("/ip4/8.8.8.8/tcp/4001")));
        assert!(!internet.listen_is_external(true, &ma("/ip4/192.168.1.2/tcp/4001")));
        assert!(!internet.listen_is_external(true, &ma("/ip4/127.0.0.1/tcp/4001")));
        // ふつうのプレイヤーは、到達性の確認で決める
        assert!(!internet.listen_is_external(false, &ma("/ip4/8.8.8.8/tcp/4001")));
        // ローカルは載せない（Identify は招待を持たない LAN の機器にも届く。監査 2026-11-13 P10）
        let local = AddrPolicy::new(Profile::Local, false);
        assert!(!local.listen_is_external(false, &ma("/ip4/192.168.1.2/tcp/48210")));
        assert!(!local.listen_is_external(false, &ma("/ip4/127.0.0.1/tcp/48210")));
        assert!(!local.listen_is_external(false, &ma("/ip4/8.8.8.8/tcp/48210")));
        let local_relay_only = AddrPolicy::new(Profile::Local, true);
        assert!(!local_relay_only.listen_is_external(false, &ma("/ip4/192.168.1.2/tcp/48210")));
        // 中継経由のアドレスは待受の規則に掛けない
        let circuit = ma("/ip4/8.8.8.8/tcp/4001/p2p/12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN/p2p-circuit");
        assert!(!internet.listen_is_external(true, &circuit));
    }

    #[test]
    fn relay_only_rules() {
        let p = AddrPolicy::new(Profile::Internet, true);
        let node = ma("/ip4/8.8.8.8/udp/4001/quic-v1");
        let node_peer: PeerId = "12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN".parse().unwrap();
        let other_peer: PeerId = "12D3KooWRBhwfeP2Y4TCx1SM6s9rUoHhR5STiGwxBhgFRcw3UERE".parse().unwrap();
        let dest = "12D3KooWQYhTNQdmr3ArTeUHRYzFg94BKyTkoWBDWez9kSCVe2Xo";
        // 協力ノードを指定する前は、どこへもつながない
        assert!(!p.usable(&node));
        assert!(!p.allows_dial(&node));
        p.allow_node(node_peer, &node);
        // 協力ノードの宛先へは直接つなぐ（末尾の /p2p/ は見ない）
        assert!(p.usable(&node));
        assert!(p.allows_dial(&ma(&format!("/ip4/8.8.8.8/udp/4001/quic-v1/p2p/{node_peer}"))));
        // 相手の直接のアドレスへはつながない（協力ノードと同じ IP の別のポートも）
        assert!(!p.usable(&ma("/ip4/1.1.1.1/udp/4001/quic-v1")));
        assert!(!p.allows_dial(&ma("/ip4/1.1.1.1/tcp/4001")));
        assert!(!p.allows_dial(&ma("/ip6/2400:4050::1/udp/4001/quic-v1")));
        assert!(!p.allows_dial(&ma("/ip4/8.8.8.8/udp/4002/quic-v1")));
        // 協力ノードの中継を経由するアドレスは使える
        let via_node = ma(&format!(
            "/ip4/8.8.8.8/udp/4001/quic-v1/p2p/{node_peer}/p2p-circuit/p2p/{dest}"
        ));
        assert!(p.usable(&via_node));
        assert!(p.allows_dial(&via_node));
        assert!(p.usable(&ma(&format!("/p2p/{node_peer}/p2p-circuit/p2p/{dest}"))));
        // 指定していない中継を経由するアドレスは使わない（その中継に自分の IP が見える）
        let via_other = ma(&format!(
            "/ip4/1.1.1.1/udp/4001/quic-v1/p2p/{other_peer}/p2p-circuit/p2p/{dest}"
        ));
        assert!(!p.usable(&via_other));
        assert!(!p.allows_dial(&via_other));
        assert!(!p.usable(&ma(&format!("/p2p/{other_peer}/p2p-circuit/p2p/{dest}"))));
        assert_eq!(
            p.filter_addrs([via_other, ma("/ip4/1.1.1.1/tcp/4001"), via_node.clone()])
                .len(),
            1
        );
        // profile で使えない宛先は、協力ノードとして覚えない
        p.allow_node(other_peer, &ma("/ip4/192.168.1.9/tcp/4001"));
        assert!(!p.usable(&ma("/ip4/192.168.1.9/tcp/4001")));
        assert!(!p.usable(&ma(&format!("/p2p/{other_peer}/p2p-circuit/p2p/{dest}"))));
        // 自分のアドレスとして出すのは中継経由のアドレスだけ
        assert!(p.advertisable(&via_node));
        assert!(!p.advertisable(&ma("/ip4/9.9.9.9/udp/4001/quic-v1")));
        // 設定が無効なら、どちらも使える
        let direct = AddrPolicy::new(Profile::Internet, false);
        assert!(direct.usable(&ma("/ip4/1.1.1.1/udp/4001/quic-v1")));
        assert!(direct.advertisable(&ma("/ip4/9.9.9.9/udp/4001/quic-v1")));
    }

    /// ローカル（同じPC・同じLAN）は LAN 側でも待ち受けるので、インターネット上のアドレスからの接続を受け付けない
    #[test]
    fn local_accepts_only_local_sources() {
        let p = AddrPolicy::new(Profile::Local, false);
        assert!(p.accepts_source(&ma("/ip4/127.0.0.1/tcp/50000")));
        assert!(p.accepts_source(&ma("/ip4/192.168.1.20/tcp/50000")));
        assert!(p.accepts_source(&ma("/ip4/10.1.2.3/udp/50000/quic-v1")));
        assert!(!p.accepts_source(&ma("/ip4/8.8.8.8/tcp/50000")));
        assert!(!p.accepts_source(&ma("/ip6/2400:4050::1/tcp/50000")));
        assert!(!p.accepts_source(&ma("/ip4/169.254.1.1/tcp/50000")));
        // 中継経由で届いた接続（接続元の IP が無い）は、ここでは断らない
        assert!(p.accepts_source(&ma("/p2p/12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN")));
        // インターネットの profile は接続元で絞らない（私設アドレスの相手も、招待で許可すればつながる）
        let internet = AddrPolicy::new(Profile::Internet, false);
        assert!(internet.accepts_source(&ma("/ip4/8.8.8.8/tcp/50000")));
        assert!(internet.accepts_source(&ma("/ip4/192.168.1.20/tcp/50000")));
        // 招待には LAN のアドレスを先に、loopback を最後に入れる
        assert!(
            AddrPolicy::invite_rank(&ma("/ip4/192.168.1.20/tcp/1"))
                < AddrPolicy::invite_rank(&ma("/ip4/127.0.0.1/tcp/1"))
        );
        assert!(
            AddrPolicy::invite_rank(&ma(
                "/ip4/192.168.1.20/tcp/1/p2p/12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN/p2p-circuit"
            )) < AddrPolicy::invite_rank(&ma("/ip4/127.0.0.1/tcp/1"))
        );
    }

    /// 接続元の2段: IPv4 はアドレスと /24、IPv6 は /64 と /48。IPv4 射影は IPv4 として数える。ローカルでは IP そのもの
    #[test]
    fn source_keys_have_two_tiers() {
        let key = |s: &str, profile| SourceKey::of_ip(s.parse::<IpAddr>().unwrap(), profile);
        let v4 = key("203.0.114.7", Profile::Internet);
        assert_eq!(v4.strict, vec![203, 0, 114, 7]);
        assert_eq!(v4.wide, vec![203, 0, 114]);
        assert_eq!(key("::ffff:203.0.114.7", Profile::Internet), v4);
        let v6 = key("2400:4050:1:2:3:4:5:6", Profile::Internet);
        assert_eq!(v6.strict, vec![0x24, 0x00, 0x40, 0x50, 0, 1, 0, 2]);
        assert_eq!(v6.wide, vec![0x24, 0x00, 0x40, 0x50, 0, 1]);
        // 同じ /64 の中で替えたアドレスは、同じ接続元
        assert_eq!(key("2400:4050:1:2:ffff::1", Profile::Internet), v6);
        // 同じ /48 の別の /64 は、別の接続元で同じアドレス帯
        let neighbour = key("2400:4050:1:3::1", Profile::Internet);
        assert_ne!(neighbour.strict, v6.strict);
        assert_eq!(neighbour.wide, v6.wide);
        // ローカルでは、どちらの段も IP そのもの（LAN 全体が同じ /24 に入る）
        let lan = key("192.168.1.20", Profile::Local);
        assert_eq!(
            (lan.strict.as_slice(), lan.wide.as_slice()),
            (&[192, 168, 1, 20][..], &[192, 168, 1, 20][..])
        );
        // 中継経由（IP が無い）の接続元は分からない
        let relayed = ma("/p2p/12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN");
        assert_eq!(SourceKey::of_addr(&relayed, Profile::Internet), None);
        assert_eq!(
            SourceKey::of_addr(&ma("/ip4/203.0.114.7/udp/1/quic-v1"), Profile::Internet),
            Some(v4)
        );
        // 分からない接続元をまとめる値は、どの接続元とも重ならない
        assert!(SourceKey::unknown().strict.is_empty() && SourceKey::unknown().wide.is_empty());
    }

    /// この PC 自身を指す宛先（loopback のほかのアドレス・未指定・IPv4 射影・IPv4 互換）へは、インターネットの profile
    /// ではつながない（macOS のサンドボックスの `--no-loopback` は 127.0.0.1 と ::1 しか確かめられないので、
    /// ほかの形はこの規則だけが止める。監査 2026-11-21 S14）。ローカルの profile でも、未指定と射影は使わない
    #[test]
    fn self_pointing_destinations_are_refused() {
        let internet = AddrPolicy::new(Profile::Internet, false);
        let local = AddrPolicy::new(Profile::Local, false);
        for bad in [
            "/ip4/127.0.0.2/tcp/9",
            "/ip4/127.255.255.254/udp/9/quic-v1",
            "/ip4/0.0.0.0/tcp/9",
            "/ip4/0.0.0.0/udp/9/quic-v1",
            "/ip4/0.1.2.3/tcp/9",
            "/ip6/::/tcp/9",
            "/ip6/::/udp/9/quic-v1",
            "/ip6/::1/udp/9/quic-v1",
            "/ip6/::ffff:127.0.0.1/tcp/9",
            "/ip6/::ffff:127.0.0.1/udp/9/quic-v1",
            "/ip6/::ffff:0.0.0.0/tcp/9",
            "/ip6/::ffff:8.8.8.8/tcp/9",
            "/ip6/::127.0.0.1/tcp/9",
        ] {
            assert!(!internet.usable(&ma(bad)), "{bad}");
            assert!(!internet.allows_dial(&ma(bad)), "{bad}");
        }
        for bad in [
            "/ip4/0.0.0.0/tcp/9",
            "/ip6/::/tcp/9",
            "/ip6/::ffff:127.0.0.1/tcp/9",
            "/ip6/::ffff:192.168.1.2/tcp/9",
        ] {
            assert!(!local.usable(&ma(bad)), "{bad}");
        }
        // 中継経由の宛先の先頭が、この PC 自身を指すものも使わない
        let relay = "12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN";
        assert!(!internet.usable(&ma(&format!("/ip4/127.0.0.2/tcp/1/p2p/{relay}/p2p-circuit"))));
        assert!(!internet.usable(&ma(&format!("/ip6/::/tcp/1/p2p/{relay}/p2p-circuit"))));
    }

    #[test]
    fn backoff() {
        let p = AddrPolicy::new(Profile::Local, false);
        let a = ma("/ip4/127.0.0.1/tcp/4001");
        assert!(p.allows_dial(&a));
        p.record_failure(&a);
        assert!(!p.allows_dial(&a));
    }

    #[test]
    fn allowed_private_is_bounded() {
        let p = AddrPolicy::new(Profile::Internet, false);
        for i in 1..=(MAX_ALLOWED_PRIVATE + 5) {
            let a = ma(&format!("/ip4/10.0.0.{}/tcp/4001", i));
            p.allow_private(&a);
        }
        // 最古の5件は追い出され、新しい上限件数だけが残る
        assert!(!p.usable(&ma("/ip4/10.0.0.1/tcp/4001")));
        assert!(!p.usable(&ma("/ip4/10.0.0.5/tcp/4001")));
        assert!(p.usable(&ma("/ip4/10.0.0.6/tcp/4001")));
        assert!(p.usable(&ma(&format!("/ip4/10.0.0.{}/tcp/4001", MAX_ALLOWED_PRIVATE + 5))));
    }

    /// allowPrivate は相手ピアと正確なエンドポイント（IP+プロトコル+ポート）に限定され、
    /// relay_only 時は一切許可しない（監査 2026-12-06 M7）
    #[test]
    fn allowed_private_is_scoped_and_blocked_in_relay_only() {
        let peer_a = PeerId::random();
        let peer_b = PeerId::random();
        let allowed = ma("/ip4/10.0.0.1/tcp/4001");
        let other_port = ma("/ip4/10.0.0.1/tcp/22");
        let unknown_shape = ma("/ip4/10.0.0.1/tcp/4001/ws");

        assert!(AddrPolicy::is_private(&allowed));
        assert!(!AddrPolicy::is_private(&unknown_shape));

        let direct = AddrPolicy::new(Profile::Internet, false);
        direct.allow_private_for(Some(peer_a), &allowed);
        assert!(direct.usable_for(Some(peer_a), &allowed));
        assert!(!direct.usable_for(Some(peer_a), &other_port));
        assert!(!direct.usable_for(Some(peer_b), &allowed));

        let relay_only = AddrPolicy::new(Profile::Internet, true);
        relay_only.allow_private_for(Some(peer_a), &allowed);
        assert!(!relay_only.usable_for(Some(peer_a), &allowed));
    }
}
