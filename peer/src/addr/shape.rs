//! 1 パス・ゼロアロケーションの Multiaddr 構造解析

use std::net::IpAddr;

use libp2p::multiaddr::Protocol;
use libp2p::{Multiaddr, PeerId};
use sbq_protocol::network::Profile;

use super::ip::{classify, IpClass, SourceKey};

/// 受け付ける既知の Multiaddr 形状を 1 パスで分解した結果
///
/// - Direct: `ip/tcp[/p2p/<dest>]` または `ip/udp/quic-v1[/p2p/<dest>]`
/// - Circuit: `[ip/tcp|ip/udp/quic-v1]/p2p/<relay>/p2p-circuit[/p2p/<dest>]`
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ParsedAddr {
    Direct {
        ip: IpAddr,
        is_quic: bool,
        port: u16,
        target_peer: Option<PeerId>,
    },
    Circuit {
        relay_ip: Option<IpAddr>,
        relay_peer: PeerId,
        target_peer: Option<PeerId>,
    },
}

impl ParsedAddr {
    /// Multiaddr をヒープ確保なしで 1 パス解析する。既知の形状でなければ None
    pub fn parse(addr: &Multiaddr) -> Option<ParsedAddr> {
        let mut it = addr.iter();
        match it.next()? {
            Protocol::P2p(relay_peer) => {
                if !matches!(it.next(), Some(Protocol::P2pCircuit)) {
                    return None;
                }
                let target_peer = match it.next() {
                    None => None,
                    Some(Protocol::P2p(dest)) if it.next().is_none() => Some(dest),
                    _ => return None,
                };
                Some(ParsedAddr::Circuit {
                    relay_ip: None,
                    relay_peer,
                    target_peer,
                })
            }
            Protocol::Ip4(v4) => Self::parse_after_ip(IpAddr::V4(v4), it),
            Protocol::Ip6(v6) => Self::parse_after_ip(IpAddr::V6(v6), it),
            _ => None,
        }
    }

    fn parse_after_ip<'a>(ip: IpAddr, mut it: impl Iterator<Item = Protocol<'a>>) -> Option<ParsedAddr> {
        let (is_quic, port) = match it.next()? {
            Protocol::Tcp(p) => (false, p),
            Protocol::Udp(p) => {
                if !matches!(it.next(), Some(Protocol::QuicV1)) {
                    return None;
                }
                (true, p)
            }
            _ => return None,
        };
        match it.next() {
            None => Some(ParsedAddr::Direct {
                ip,
                is_quic,
                port,
                target_peer: None,
            }),
            Some(Protocol::P2p(p1)) => match it.next() {
                None => Some(ParsedAddr::Direct {
                    ip,
                    is_quic,
                    port,
                    target_peer: Some(p1),
                }),
                Some(Protocol::P2pCircuit) => {
                    let target_peer = match it.next() {
                        None => None,
                        Some(Protocol::P2p(dest)) if it.next().is_none() => Some(dest),
                        _ => return None,
                    };
                    Some(ParsedAddr::Circuit {
                        relay_ip: Some(ip),
                        relay_peer: p1,
                        target_peer,
                    })
                }
                _ => None,
            },
            _ => None,
        }
    }

    pub fn is_circuit(&self) -> bool {
        matches!(self, ParsedAddr::Circuit { .. })
    }

    pub fn target_peer(&self) -> Option<PeerId> {
        match *self {
            ParsedAddr::Direct { target_peer, .. } | ParsedAddr::Circuit { target_peer, .. } => target_peer,
        }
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

/// 宛先として受け付ける形か（1 パス・ゼロアロケーション）
pub fn has_known_shape(addr: &Multiaddr) -> bool {
    ParsedAddr::parse(addr).is_some()
}

/// インターネット上の直接の宛先（到達性の確認に送ってよい自分のアドレスの候補）か
pub fn is_public_direct(addr: &Multiaddr) -> bool {
    matches!(
        ParsedAddr::parse(addr),
        Some(ParsedAddr::Direct { ip, .. }) if classify(ip) == IpClass::Public
    )
}

impl SourceKey {
    /// 接続元のアドレス（先頭の IP）から作る。IP を持たない（中継経由の）接続は None
    pub fn of_addr(addr: &Multiaddr, profile: Profile) -> Option<SourceKey> {
        first_ip(addr).map(|ip| SourceKey::of_ip(ip, profile))
    }
}

/// 中継経由のアドレスか
pub fn is_circuit(addr: &Multiaddr) -> bool {
    addr.iter().any(|p| matches!(p, Protocol::P2pCircuit))
}

/// DNS 名を含むか
pub(crate) fn has_dns(addr: &Multiaddr) -> bool {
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

/// 末尾の /p2p/<PeerId>
pub fn peer_id_of(addr: &Multiaddr) -> Option<PeerId> {
    match addr.iter().last()? {
        Protocol::P2p(peer) => Some(peer),
        _ => None,
    }
}

/// 中継アドレスの先頭ホップ（/p2p/<relay>/p2p-circuit より前のトランスポート部分）を返す。
/// 先頭 IP を含まない `/p2p/<relay>/p2p-circuit` や直接アドレスは None。
pub fn relay_first_hop(addr: &Multiaddr) -> Option<Multiaddr> {
    let mut hop = Multiaddr::empty();
    let mut it = addr.iter();
    match it.next()? {
        p @ (Protocol::Ip4(_) | Protocol::Ip6(_)) => hop.push(p),
        _ => return None,
    }
    match it.next()? {
        p @ Protocol::Tcp(_) => hop.push(p),
        p @ Protocol::Udp(_) => {
            hop.push(p);
            match it.next()? {
                q @ Protocol::QuicV1 => hop.push(q),
                _ => return None,
            }
        }
        _ => return None,
    }
    if matches!(it.next(), Some(Protocol::P2p(_))) && matches!(it.next(), Some(Protocol::P2pCircuit)) {
        Some(hop)
    } else {
        None
    }
}
