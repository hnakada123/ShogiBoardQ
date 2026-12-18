//! プレイヤー通信プロセスの Swarm イベント処理（接続・到達性・中継の予約）

use std::time::Instant;

use libp2p::core::ConnectedPoint;
use libp2p::multiaddr::Protocol;
use libp2p::swarm::SwarmEvent;
use libp2p::{autonat, dcutr, identify, ping, relay, PeerId};

use super::ipc;
use super::swarm::PlayerBehaviourEvent;
use super::{to_ipc_route, PlayerRuntime};
use crate::swarm::supports_relay_hop;

/// 確立した直接接続をそのまま閉じるべきか・受け入れ判定へ進むべきかの純粋判定
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum InboundAction {
    /// 中継経由の対局ストリームが既にあるため、後から来た直接接続は admit 前に閉じる
    CloseRedundantDirect,
    /// 接続元上限（admit_inbound）を検証した上で受け入れる
    CheckAdmitAndAccept,
    /// 中継経由または発信側接続のため admit 不要で受け入れる
    AcceptDirectly,
}

fn decide_established_action(
    relayed: bool,
    is_inbound: bool,
    has_relayed_stream: bool,
    relay_only: bool,
) -> InboundAction {
    if !relayed && (has_relayed_stream || (is_inbound && relay_only)) {
        return InboundAction::CloseRedundantDirect;
    }
    if !relayed && is_inbound {
        return InboundAction::CheckAdmitAndAccept;
    }
    InboundAction::AcceptDirectly
}

impl PlayerRuntime {
    pub(super) fn on_swarm_event(&mut self, event: SwarmEvent<PlayerBehaviourEvent>) {
        match event {
            SwarmEvent::NewListenAddr { address, .. } => {
                self.core.on_new_listen_addr(&mut self.swarm, false, address);
            }
            SwarmEvent::ListenerClosed { listener_id, .. } => {
                // 中継の待受が閉じた（予約を断られた・協力ノードとの接続が切れた）。少し待って頼み直す
                self.net.reservations.closed(listener_id, Instant::now());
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
                let inbound_addr = match &endpoint {
                    ConnectedPoint::Listener { send_back_addr, .. } => Some(send_back_addr),
                    ConnectedPoint::Dialer { .. } => None,
                };
                // 中継上の対局ストリームが既にある場合や relay_only の直接着信は、admit_inbound で枠を消費する前に閉じる
                match decide_established_action(
                    relayed,
                    inbound_addr.is_some(),
                    self.lobby.conns.has_relayed_stream_to(&peer_id),
                    self.core.policy().relay_only(),
                ) {
                    InboundAction::CloseRedundantDirect => {
                        self.swarm.close_connection(connection_id);
                        self.on_code_dial_failed(connection_id);
                        return;
                    }
                    InboundAction::CheckAdmitAndAccept => {
                        if let Some(addr) = inbound_addr {
                            if !self
                                .core
                                .admit_inbound(connection_id, addr, self.net.role.limits().inbound_per_source)
                            {
                                self.swarm.close_connection(connection_id);
                                return;
                            }
                        }
                    }
                    InboundAction::AcceptDirectly => {}
                }
                self.core
                    .links_mut()
                    .established(peer_id, connection_id, relayed, Instant::now());
                self.update_routes(&peer_id);
                self.advance_opening(&peer_id);
                // 合言葉の宛先へ、PeerId を決めずに始めたダイヤルなら、相手の PeerId がここで分かる
                self.on_code_dial_established(connection_id, peer_id);
            }
            SwarmEvent::ConnectionClosed {
                peer_id, connection_id, ..
            } => {
                // 確立した直後に受け付けずに閉じた接続（数に入れていない）は、相手とのほかの接続にも、開く途中の
                // 対局ストリームにも関わらない（監査 2026-11-21 U2）
                let Some(peer_left) = self.core.links_mut().closed(&peer_id, connection_id) else {
                    return;
                };
                if peer_left {
                    self.forget_meet_node(&peer_id);
                }
                self.update_routes(&peer_id);
                if peer_left {
                    self.fail_openings_of(&peer_id);
                } else {
                    self.advance_opening(&peer_id);
                }
            }
            SwarmEvent::OutgoingConnectionError {
                peer_id,
                connection_id,
                error,
            } => {
                self.core.record_dial_error(&error);
                self.on_code_dial_failed(connection_id);
                if let Some(peer) = peer_id {
                    if !self.core.links().contains(&peer) {
                        self.fail_openings_of(&peer);
                    }
                }
            }
            SwarmEvent::ExternalAddrConfirmed { address } => {
                // 「直接接続を使わない」のときは、中継経由のアドレスだけを自分のアドレスにする（advertisable が見る）
                if !self.core.policy().advertisable(&address) {
                    self.swarm.remove_external_address(&address);
                }
            }
            SwarmEvent::Behaviour(event) => self.on_behaviour_event(event),
            _ => {}
        }
    }

    /// 届いた側の対局ストリームの経路（直接・中継）が変わったら知らせる
    fn update_routes(&mut self, peer: &PeerId) {
        if !self.core.links().contains(peer) {
            return;
        }
        let route = to_ipc_route(self.core.links().route_of(peer));
        for id in self.lobby.conns.reroute(peer, route) {
            self.ipc
                .out
                .notify(ipc::Notification::ConnectionRoute { connection: id, route });
        }
    }

    fn on_behaviour_event(&mut self, event: PlayerBehaviourEvent) {
        match event {
            PlayerBehaviourEvent::Identify(identify::Event::Received { peer_id, info, .. }) => {
                self.on_identify(peer_id, info)
            }
            PlayerBehaviourEvent::Ping(ping::Event {
                connection,
                result: Err(_),
                ..
            }) => {
                self.swarm.close_connection(connection);
            }
            PlayerBehaviourEvent::RelayClient(relay::client::Event::ReservationReqAccepted {
                relay_peer_id,
                ..
            }) => {
                self.net.reservations.accepted(relay_peer_id);
            }
            PlayerBehaviourEvent::Dcutr(dcutr::Event {
                remote_peer_id,
                result: Err(_),
            }) => self.give_up_hole_punching(&remote_peer_id),
            PlayerBehaviourEvent::AutonatClient(autonat::v2::client::Event { result, .. }) => {
                self.net.reachability = match (result, self.net.reachability) {
                    (Ok(()), _) => ipc::Reachability::Public,
                    (Err(_), ipc::Reachability::Public) => ipc::Reachability::Public,
                    (Err(_), _) => ipc::Reachability::Private,
                };
            }
            _ => {}
        }
    }

    fn on_identify(&mut self, peer: PeerId, info: identify::Info) {
        let is_node = self.core.bootstrap().contains_key(&peer);
        // 協力ノードの直接接続先は利用者が bootstrap に明示指定した宛先だけに限り、
        // Identify.listen_addrs からの自動追加は行わない（A7: relay_only 迂回・node_addrs 枯渇対策）
        if self.net.addr_book.contains(&peer) || self.lobby.game_peer == Some(peer) {
            let addrs = self
                .core
                .policy()
                .filter_addrs_for(peer, info.listen_addrs.iter().cloned());
            self.net.addr_book.remember(peer, &addrs, self.lobby.game_peer);
        }
        if is_node {
            self.note_meet_node(peer, &info);
            if supports_relay_hop(&info) {
                self.net.reservations.add_hop_node(peer);
                self.request_reservation(peer);
            }
        }
    }

    /// 協力ノードに中継の予約を頼む（中継の待受を始める）
    pub(super) fn request_reservation(&mut self, peer: PeerId) {
        if !self.net.reservations.may_request(&peer, Instant::now()) {
            return;
        }
        let Some(base) = self.core.bootstrap().get(&peer).cloned() else {
            return;
        };
        let circuit = base.with(Protocol::P2p(peer)).with(Protocol::P2pCircuit);
        if let Ok(listener) = self.swarm.listen_on(circuit) {
            self.net.reservations.requested(peer, listener);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 中継上の対局ストリームが既にある場合や relay_only 時は、着信の直接接続を admit_inbound 前に即閉じる
    #[test]
    fn redundant_direct_connection_is_closed_before_inbound_admission() {
        assert_eq!(
            decide_established_action(false, true, true, false),
            InboundAction::CloseRedundantDirect
        );
        assert_eq!(
            decide_established_action(false, false, true, false),
            InboundAction::CloseRedundantDirect
        );
        assert_eq!(
            decide_established_action(false, true, false, false),
            InboundAction::CheckAdmitAndAccept
        );
        assert_eq!(
            decide_established_action(true, true, true, false),
            InboundAction::AcceptDirectly
        );
        assert_eq!(
            decide_established_action(false, false, false, false),
            InboundAction::AcceptDirectly
        );
        // M-2: relay_only 時の直接着信は閉じ、中継着信やリレーへの直接発信は許可
        assert_eq!(
            decide_established_action(false, true, false, true),
            InboundAction::CloseRedundantDirect
        );
        assert_eq!(
            decide_established_action(true, true, false, true),
            InboundAction::AcceptDirectly
        );
        assert_eq!(
            decide_established_action(false, false, false, true),
            InboundAction::AcceptDirectly
        );
    }
}
