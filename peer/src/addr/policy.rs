//! 宛先の規則（protocol/ipc.md 5章）

use std::collections::{HashMap, HashSet, VecDeque};
use std::net::IpAddr;
use std::sync::{Mutex, MutexGuard};
use std::time::{Duration, Instant};

use libp2p::{Multiaddr, PeerId};
use sbq_protocol::invite;
use sbq_protocol::network::Profile;

use super::ip::{classify, IpClass};
use super::shape::{first_ip, has_dns, is_circuit, peer_id_of, relay_first_hop, without_peer_id, ParsedAddr};

/// 1ピアあたりの宛先の上限
pub const MAX_ADDRS_PER_PEER: usize = 8;
/// 失敗した宛先を再試行しない時間
pub const FAILED_ADDR_BACKOFF: Duration = Duration::from_secs(60);
const MAX_FAILED_ENTRIES: usize = 1024;
/// 覚える協力ノードの宛先の上限（指定は16件まで。Identify で知った同じノードの別の宛先を含む）
const MAX_NODE_ADDRS: usize = 64;
/// 利用者が許可した私設アドレスの記憶上限（FIFO で古い項目から追い出す）
pub(super) const MAX_ALLOWED_PRIVATE: usize = 64;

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
                            (_, None) => true,
                            (None, Some(_)) => false,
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
        let Some(parsed) = ParsedAddr::parse(&base) else {
            return;
        };
        if parsed.is_circuit() {
            return;
        }
        let mut state = lock(&self.state);
        if !self.profile_allows_parsed(&state, Some(peer), &base, parsed) {
            return;
        }
        if state.node_addrs.len() < MAX_NODE_ADDRS {
            state.node_addrs.insert(base);
            state.node_peers.insert(peer);
        }
    }

    /// 利用者が指定した協力ノードとして登録済みのピアか
    pub fn is_allowed_node_peer(&self, peer: &PeerId) -> bool {
        lock(&self.state).node_peers.contains(peer)
    }

    /// 「直接接続を使わない」のとき、最初につなぐ相手が協力ノードか
    fn first_hop_allowed_in(&self, state: &PolicyState, addr: &Multiaddr, parsed: ParsedAddr) -> bool {
        if !self.relay_only {
            return true;
        }
        match parsed {
            ParsedAddr::Circuit {
                relay_ip: Some(_),
                relay_peer,
                ..
            } => {
                // リレーピア ID だけでなく先頭ホップのトランスポート宛先も登録済み協力ノードと一致させる（M14）
                state.node_peers.contains(&relay_peer)
                    && relay_first_hop(addr).is_some_and(|hop| state.node_addrs.contains(&hop))
            }
            ParsedAddr::Circuit {
                relay_ip: None,
                relay_peer,
                ..
            } => state.node_peers.contains(&relay_peer),
            ParsedAddr::Direct { .. } => state.node_addrs.contains(&without_peer_id(addr)),
        }
    }

    /// 解析済み宛先がこの profile の IP 区分に合うか
    fn profile_allows_parsed(&self, state: &PolicyState, peer: Option<PeerId>, addr: &Multiaddr, parsed: ParsedAddr) -> bool {
        match parsed {
            ParsedAddr::Direct { ip, .. } => self.ip_usable_in(state, peer, addr, ip),
            ParsedAddr::Circuit { relay_ip: Some(ip), .. } => self.ip_usable_in(state, peer, addr, ip),
            // /p2p/<relay>/p2p-circuit/... は中継ピアへの接続で規則を掛ける
            ParsedAddr::Circuit { relay_ip: None, .. } => true,
        }
    }

    fn usable_in(&self, state: &PolicyState, peer: Option<PeerId>, addr: &Multiaddr) -> bool {
        let Some(parsed) = ParsedAddr::parse(addr) else {
            return false;
        };
        let effective_peer = peer.or_else(|| parsed.target_peer());
        self.profile_allows_parsed(state, effective_peer, addr, parsed)
            && self.first_hop_allowed_in(state, addr, parsed)
    }

    /// 招待などで得た宛先を、この profile と設定で使えるか（失敗の待ちは見ない）
    pub fn usable(&self, addr: &Multiaddr) -> bool {
        let state = lock(&self.state);
        self.usable_in(&state, peer_id_of(addr), addr)
    }

    /// 特定の相手ピアに対する宛先として使えるか（私設アドレス許可はその相手ピアに限定する）
    pub fn usable_for(&self, peer: Option<PeerId>, addr: &Multiaddr) -> bool {
        let state = lock(&self.state);
        self.usable_in(&state, peer, addr)
    }

    /// 私設アドレスの直接の宛先か（internet の招待で利用者に見せるもの。既知の直接形に限る）
    pub fn is_private(addr: &Multiaddr) -> bool {
        matches!(
            ParsedAddr::parse(addr),
            Some(ParsedAddr::Direct { ip, .. }) if classify(ip) == IpClass::Private
        )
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

    /// 届いた接続の接続元を受け付けるか（relay_only のときは中継経由のみ許可し、直接着信は拒否する。M-2）
    pub fn accepts_source(&self, addr: &Multiaddr) -> bool {
        if is_circuit(addr) {
            return true;
        }
        if self.relay_only {
            return first_ip(addr).is_none();
        }
        match (self.profile, first_ip(addr)) {
            (Profile::Local, Some(ip)) => matches!(classify(ip), IpClass::Loopback | IpClass::Private),
            _ => true,
        }
    }

    /// 招待に入れる順番（小さいほど先）
    pub fn invite_rank(addr: &Multiaddr) -> u8 {
        if is_circuit(addr) {
            return 1;
        }
        match first_ip(addr).map(classify) {
            Some(IpClass::Loopback) => 2,
            _ => 0,
        }
    }

    /// 招待に入れる宛先を候補から選ぶ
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

    /// 待受のアドレスを、そのまま自分のアドレス（Identify に載る）にしてよいか
    pub fn listen_is_external(&self, service: bool, addr: &Multiaddr) -> bool {
        service && !is_circuit(addr) && self.advertisable(addr)
    }

    /// ダイヤルしてよいか（テスト用: 宛先ピア限定も含めて判定し、失敗の待ちも見る）
    #[cfg(test)]
    pub fn allows_dial(&self, addr: &Multiaddr) -> bool {
        self.allows_dial_for(peer_id_of(addr), addr)
    }

    /// 特定の相手ピアに対するダイヤルを許すか（テスト用: 私設アドレス許可はその相手ピアに限定し、失敗の待ちも見る）
    #[cfg(test)]
    pub fn allows_dial_for(&self, peer: Option<PeerId>, addr: &Multiaddr) -> bool {
        let state = lock(&self.state);
        if !self.usable_in(&state, peer, addr) {
            return false;
        }
        let key = without_peer_id(addr);
        match state.failed.get(&key) {
            Some(at) => at.elapsed() >= FAILED_ADDR_BACKOFF,
            None => true,
        }
    }

    /// Transport 層からのダイヤル許可判定（ピア限定は直前の OutboundAddrGuard で検証済み）
    pub(crate) fn allows_dial_transport(&self, addr: &Multiaddr) -> bool {
        let Some(parsed) = ParsedAddr::parse(addr) else {
            return false;
        };
        let state = lock(&self.state);
        let peer = parsed.target_peer();
        let allowed = if self.profile_allows_parsed(&state, peer, addr, parsed)
            && self.first_hop_allowed_in(&state, addr, parsed)
        {
            true
        } else if peer.is_none()
            && self.profile == Profile::Internet
            && !self.relay_only
            && matches!(parsed, ParsedAddr::Direct { ip, .. } if classify(ip) == IpClass::Private)
        {
            let base = without_peer_id(addr);
            state.allowed_private.iter().any(|(_, allowed_addr)| *allowed_addr == base)
        } else {
            false
        };
        if !allowed {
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
