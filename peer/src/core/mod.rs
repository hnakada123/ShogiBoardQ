//! プレイヤー通信プロセスと協力ノードで共有するネットワーク基盤（PeerCore / PeerLinks / Outbound）

pub mod outbound;
pub mod peerlinks;

use std::collections::HashMap;
use std::sync::Arc;

use libp2p::swarm::dial_opts::DialOpts;
use libp2p::swarm::{ConnectionId, DialError, NetworkBehaviour};
use libp2p::{Multiaddr, PeerId, Swarm};
use sbq_protocol::network::{self, NetworkSpec};

use self::peerlinks::PeerLinks;
use crate::addr::{self, AddrPolicy};
use crate::limits::TierLimits;

/// 覚える待受のアドレスの上限
const MAX_LISTEN_ADDRS: usize = 16;

/// プレイヤーと協力ノードが共通に持つネットワーク基盤状態（全フィールド非公開）
pub(crate) struct PeerCore {
    local_peer: PeerId,
    spec: NetworkSpec,
    network_id: [u8; 32],
    policy: Arc<AddrPolicy>,
    links: PeerLinks,
    bootstrap: HashMap<PeerId, Multiaddr>,
    listen_addrs: Vec<Multiaddr>,
}

impl PeerCore {
    pub(crate) fn new(local_peer: PeerId, spec: NetworkSpec, policy: Arc<AddrPolicy>) -> PeerCore {
        let network_id = network::network_id(spec.name);
        PeerCore {
            local_peer,
            spec,
            network_id,
            policy,
            links: PeerLinks::default(),
            bootstrap: HashMap::new(),
            listen_addrs: Vec::new(),
        }
    }

    pub(crate) fn local_peer(&self) -> PeerId {
        self.local_peer
    }

    pub(crate) fn spec(&self) -> NetworkSpec {
        self.spec
    }

    pub(crate) fn network_id(&self) -> [u8; 32] {
        self.network_id
    }

    pub(crate) fn policy(&self) -> &Arc<AddrPolicy> {
        &self.policy
    }

    pub(crate) fn links(&self) -> &PeerLinks {
        &self.links
    }

    pub(crate) fn links_mut(&mut self) -> &mut PeerLinks {
        &mut self.links
    }

    pub(crate) fn bootstrap(&self) -> &HashMap<PeerId, Multiaddr> {
        &self.bootstrap
    }

    pub(crate) fn listen_addrs(&self) -> &[Multiaddr] {
        &self.listen_addrs
    }

    /// 利用者が指定した協力ノードへ接続する
    pub(crate) fn connect_nodes<B: NetworkBehaviour>(&mut self, swarm: &mut Swarm<B>, bootstrap: &[String]) {
        for text in bootstrap {
            let Ok(full) = text.parse::<Multiaddr>() else { continue };
            let Some(peer) = addr::peer_id_of(&full) else { continue };
            if peer == self.local_peer {
                continue;
            }
            let base = addr::without_peer_id(&full);
            self.policy.allow_node(peer, &base);
            if !self.policy.usable(&base) {
                continue;
            }
            swarm.add_peer_address(peer, base.clone());
            self.bootstrap.insert(peer, base.clone());
            let opts = DialOpts::peer_id(peer)
                .addresses(vec![base])
                .allocate_new_port()
                .build();
            let _ = swarm.dial(opts);
        }
    }

    pub(crate) fn on_new_listen_addr<B: NetworkBehaviour>(
        &mut self,
        swarm: &mut Swarm<B>,
        is_service: bool,
        address: Multiaddr,
    ) {
        if !self.listen_addrs.contains(&address) && self.listen_addrs.len() < MAX_LISTEN_ADDRS {
            self.listen_addrs.push(address.clone());
        }
        if self.policy.listen_is_external(is_service, &address) {
            swarm.add_external_address(address);
        }
    }

    pub(crate) fn on_expired_listen_addr(&mut self, address: &Multiaddr) {
        self.listen_addrs.retain(|a| a != address);
    }

    pub(crate) fn admit_inbound(&mut self, connection: ConnectionId, addr: &Multiaddr, limits: TierLimits) -> bool {
        let key = addr::SourceKey::of_addr(addr, self.spec.profile);
        self.links.admit_inbound(connection, key, limits)
    }

    pub(crate) fn record_dial_error(&self, error: &DialError) {
        if let DialError::Transport(errors) = error {
            for (address, _) in errors {
                self.policy.record_failure(address);
            }
        }
    }
}
