//! プレイヤー通信プロセス専用の Swarm・NetworkBehaviour・公開アドレス限定 AutoNAT クライアント

// derive(NetworkBehaviour) が作るコードには、イベントを出さない振る舞い（イベントの型が値を持たない）の分岐があり、
// 新しい rustc はそこを「届かないコード」と警告する。生成されたコードなので、このファイルでは警告にしない
#![allow(unreachable_code)]

use std::sync::Arc;
use std::task::{Context, Poll};

use futures::future::Either;
use libp2p::autonat::v2::client;
use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::{PortUse, Transport as _};
use libp2p::core::upgrade::Version;
use libp2p::core::Endpoint;
use libp2p::identity::Keypair;
use libp2p::swarm::behaviour::toggle::Toggle;
use libp2p::swarm::{
    ConnectionDenied, ConnectionId, FromSwarm, NetworkBehaviour, THandler, THandlerInEvent, THandlerOutEvent, ToSwarm,
};
use libp2p::{connection_limits, dcutr, identify, noise, ping, quic, relay, tcp, Multiaddr, PeerId, Swarm};
use sbq_protocol::network::Profile;

use crate::addr::{self, AddrPolicy};
use crate::behaviours::{OutboundAddrGuard, PendingPerSource};
use crate::stream;
use crate::swarm::{
    connection_limits_config, identify_behaviour, io_err, ping_behaviour, swarm_config, wrap_transport, yamux_config,
    Role,
};

/// 到達性の確認（AutoNAT v2）のクライアント。確かめてもらう自分のアドレスの候補を、インターネット上の直接の
/// アドレスだけにする。
///
/// AutoNAT v2 は、相手が観測した自分のアドレスの候補を1件ずつ、確かめる側（協力ノード）へ送る。v1 は待受の
/// アドレス（私設・loopback・link-local を含む）を全部送っていた（監査 2026-11-13 P2）。候補は Identify が
/// 相手の観測から作るので、LAN の相手に観測された私設アドレスなども混ざりうる。それをここで落とす。
pub struct PublicAutonatClient {
    inner: client::Behaviour,
}

impl PublicAutonatClient {
    pub fn new() -> PublicAutonatClient {
        PublicAutonatClient {
            inner: client::Behaviour::default(),
        }
    }
}

impl NetworkBehaviour for PublicAutonatClient {
    type ConnectionHandler = <client::Behaviour as NetworkBehaviour>::ConnectionHandler;
    type ToSwarm = <client::Behaviour as NetworkBehaviour>::ToSwarm;

    fn handle_pending_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        local_addr: &Multiaddr,
        remote_addr: &Multiaddr,
    ) -> Result<(), ConnectionDenied> {
        self.inner
            .handle_pending_inbound_connection(connection_id, local_addr, remote_addr)
    }

    fn handle_established_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        local_addr: &Multiaddr,
        remote_addr: &Multiaddr,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        self.inner
            .handle_established_inbound_connection(connection_id, peer, local_addr, remote_addr)
    }

    fn handle_pending_outbound_connection(
        &mut self,
        connection_id: ConnectionId,
        maybe_peer: Option<PeerId>,
        addresses: &[Multiaddr],
        effective_role: Endpoint,
    ) -> Result<Vec<Multiaddr>, ConnectionDenied> {
        self.inner
            .handle_pending_outbound_connection(connection_id, maybe_peer, addresses, effective_role)
    }

    fn handle_established_outbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        addr: &Multiaddr,
        role_override: Endpoint,
        port_use: PortUse,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        self.inner
            .handle_established_outbound_connection(connection_id, peer, addr, role_override, port_use)
    }

    fn on_swarm_event(&mut self, event: FromSwarm) {
        if let FromSwarm::NewExternalAddrCandidate(candidate) = &event {
            if !addr::is_public_direct(candidate.addr) {
                return;
            }
        }
        self.inner.on_swarm_event(event);
    }

    fn on_connection_handler_event(
        &mut self,
        peer_id: PeerId,
        connection_id: ConnectionId,
        event: THandlerOutEvent<Self>,
    ) {
        self.inner.on_connection_handler_event(peer_id, connection_id, event);
    }

    fn poll(&mut self, cx: &mut Context<'_>) -> Poll<ToSwarm<Self::ToSwarm, THandlerInEvent<Self>>> {
        self.inner.poll(cx)
    }
}

/// DCUtR（穴あけ）ラッパー。未フィルタの `NewExternalAddrCandidate` による私設 IP・偽装 IP 広告を防ぐ（L9）。
pub struct PublicDcutr {
    inner: dcutr::Behaviour,
    policy: Arc<AddrPolicy>,
}

impl PublicDcutr {
    pub fn new(local_peer: PeerId, policy: Arc<AddrPolicy>) -> Self {
        Self {
            inner: dcutr::Behaviour::new(local_peer),
            policy,
        }
    }
}

impl NetworkBehaviour for PublicDcutr {
    type ConnectionHandler = <dcutr::Behaviour as NetworkBehaviour>::ConnectionHandler;
    type ToSwarm = <dcutr::Behaviour as NetworkBehaviour>::ToSwarm;

    fn handle_pending_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        local_addr: &Multiaddr,
        remote_addr: &Multiaddr,
    ) -> Result<(), ConnectionDenied> {
        self.inner
            .handle_pending_inbound_connection(connection_id, local_addr, remote_addr)
    }

    fn handle_established_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        local_addr: &Multiaddr,
        remote_addr: &Multiaddr,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        self.inner
            .handle_established_inbound_connection(connection_id, peer, local_addr, remote_addr)
    }

    fn handle_pending_outbound_connection(
        &mut self,
        connection_id: ConnectionId,
        maybe_peer: Option<PeerId>,
        addresses: &[Multiaddr],
        effective_role: Endpoint,
    ) -> Result<Vec<Multiaddr>, ConnectionDenied> {
        self.inner
            .handle_pending_outbound_connection(connection_id, maybe_peer, addresses, effective_role)
    }

    fn handle_established_outbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        addr: &Multiaddr,
        role_override: Endpoint,
        port_use: PortUse,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        self.inner
            .handle_established_outbound_connection(connection_id, peer, addr, role_override, port_use)
    }

    fn on_swarm_event(&mut self, event: FromSwarm) {
        match &event {
            FromSwarm::NewExternalAddrCandidate(candidate)
                if addr::is_circuit(candidate.addr) || !self.policy.advertisable(candidate.addr) =>
            {
                return;
            }
            FromSwarm::ExternalAddrConfirmed(confirmed)
                if addr::is_circuit(confirmed.addr) || !self.policy.advertisable(confirmed.addr) =>
            {
                return;
            }
            _ => {}
        }
        self.inner.on_swarm_event(event);
    }

    fn on_connection_handler_event(
        &mut self,
        peer_id: PeerId,
        connection_id: ConnectionId,
        event: THandlerOutEvent<Self>,
    ) {
        self.inner.on_connection_handler_event(peer_id, connection_id, event);
    }

    fn poll(&mut self, cx: &mut Context<'_>) -> Poll<ToSwarm<Self::ToSwarm, THandlerInEvent<Self>>> {
        self.inner.poll(cx)
    }
}

/// プレイヤー通信プロセスの振る舞い（中継サーバ・待ち合わせサーバ・AutoNAT サーバを持たない）
#[derive(NetworkBehaviour)]
pub struct PlayerBehaviour {
    pub limits: connection_limits::Behaviour,
    pub outbound_addr_guard: OutboundAddrGuard,
    pub pending_per_source: PendingPerSource,
    pub identify: identify::Behaviour,
    pub ping: ping::Behaviour,
    pub relay_client: relay::client::Behaviour,
    pub dcutr: Toggle<PublicDcutr>,
    /// 到達性の確認のクライアント（AutoNAT v2。確かめてもらう候補はインターネット上のアドレスだけ）
    pub autonat_client: Toggle<PublicAutonatClient>,
    pub game: stream::Behaviour,
}

/// プレイヤー Swarm の組み立て条件
pub struct PlayerSwarmOptions {
    pub keypair: Keypair,
    pub policy: Arc<AddrPolicy>,
    pub relay_only: bool,
    pub profile: Profile,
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
        outbound_addr_guard: OutboundAddrGuard::new(Arc::clone(&options.policy)),
        pending_per_source: PendingPerSource::new(role_limits.pending_per_source, options.profile),
        identify: identify_behaviour(&keypair),
        ping: ping_behaviour(),
        relay_client,
        dcutr: Toggle::from(role.uses_direct().then(|| PublicDcutr::new(local_peer, options.policy))),
        autonat_client: Toggle::from((internet && role.uses_direct()).then(PublicAutonatClient::new)),
        game: stream::Behaviour::new(),
    };

    Ok(Swarm::new(transport, behaviour, local_peer, swarm_config()))
}

#[cfg(test)]
#[allow(clippy::unwrap_used)]
mod tests {
    use super::*;
    use libp2p::swarm::NewExternalAddrCandidate;

    #[test]
    fn public_dcutr_filters_non_public_and_circuit_candidates() {
        let local_peer = PeerId::random();
        let policy = Arc::new(AddrPolicy::new(Profile::Internet, false));
        let mut dcutr = PublicDcutr::new(local_peer, Arc::clone(&policy));

        let private: Multiaddr = "/ip4/192.168.1.10/tcp/4001".parse().unwrap();
        let loopback: Multiaddr = "/ip4/127.0.0.1/tcp/4001".parse().unwrap();
        let circuit: Multiaddr = format!("/ip4/8.8.8.8/tcp/4001/p2p/{local_peer}/p2p-circuit")
            .parse()
            .unwrap();
        let public: Multiaddr = "/ip4/8.8.8.8/tcp/4001".parse().unwrap();

        assert!(!policy.advertisable(&private));
        assert!(!policy.advertisable(&loopback));
        assert!(addr::is_circuit(&circuit));
        assert!(policy.advertisable(&public));

        // フィルタ経由で各種イベントを受け取ってもパニックせず安全に処理される
        for addr in [&private, &loopback, &circuit, &public] {
            dcutr.on_swarm_event(FromSwarm::NewExternalAddrCandidate(NewExternalAddrCandidate { addr }));
        }
    }
}
