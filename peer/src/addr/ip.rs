//! IP アドレス分類と 0 アロケーション Copy 値型の接続元キー（PrefixKey / SourceKey）

use std::net::{IpAddr, Ipv4Addr, Ipv6Addr};

use libp2p::Multiaddr;
use sbq_protocol::network::Profile;

use super::shape::first_ip;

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
    // 6to4（2002::/16）は、埋め込んだ IPv4 がインターネット上のアドレスのときだけ使う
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

/// ゼロアロケーションの接続元プレフィックスキー（最大 16 バイト、Copy・Eq・Hash）
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct PrefixKey {
    bytes: [u8; 16],
    len: u8,
}

impl PrefixKey {
    pub const EMPTY: PrefixKey = PrefixKey {
        bytes: [0u8; 16],
        len: 0,
    };

    pub fn from_slice(slice: &[u8]) -> PrefixKey {
        let mut bytes = [0u8; 16];
        let n = slice.len().min(16);
        if let (Some(dst), Some(src)) = (bytes.get_mut(..n), slice.get(..n)) {
            dst.copy_from_slice(src);
        }
        PrefixKey {
            bytes,
            len: u8::try_from(n).unwrap_or(16),
        }
    }

    #[cfg(test)]
    pub fn as_slice(&self) -> &[u8] {
        let n = usize::from(self.len).min(16);
        self.bytes.get(..n).unwrap_or(&[])
    }

    #[cfg(test)]
    pub fn is_empty(&self) -> bool {
        self.len == 0
    }
}

/// 接続元を数える単位（2段・ゼロアロケーション Copy 値型）
///
/// strict は1つの接続元（IPv4 のアドレス、IPv6 の /64）。wide はアドレス帯（IPv4 の /24、IPv6 の /48）。
/// ローカルでは LAN 全体が同じ帯に入るため両段とも IP そのもの。
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct SourceKey {
    pub strict: PrefixKey,
    pub wide: PrefixKey,
}

impl SourceKey {
    /// 接続元の IP から作る。IPv4 射影の IPv6 は IPv4 として数える
    pub fn of_ip(ip: IpAddr, profile: Profile) -> SourceKey {
        match ip.to_canonical() {
            IpAddr::V4(v4) => {
                let octets = v4.octets();
                let (strict_len, wide_len) = match profile {
                    Profile::Local => (4, 4),
                    Profile::Internet => (4, 3),
                };
                SourceKey {
                    strict: PrefixKey::from_slice(octets.get(..strict_len).unwrap_or(&[])),
                    wide: PrefixKey::from_slice(octets.get(..wide_len).unwrap_or(&[])),
                }
            }
            IpAddr::V6(v6) => {
                let octets = v6.octets();
                let (strict_len, wide_len) = match profile {
                    Profile::Local => (16, 16),
                    Profile::Internet => (8, 6),
                };
                SourceKey {
                    strict: PrefixKey::from_slice(octets.get(..strict_len).unwrap_or(&[])),
                    wide: PrefixKey::from_slice(octets.get(..wide_len).unwrap_or(&[])),
                }
            }
        }
    }

    /// 接続元のアドレス（先頭の IP）から作る。IP を持たない（中継経由の）接続は None
    pub fn of_addr(addr: &Multiaddr, profile: Profile) -> Option<SourceKey> {
        first_ip(addr).map(|ip| SourceKey::of_ip(ip, profile))
    }

    /// 接続元の分からない要求をまとめて数える値（どの接続元の値とも重ならない）
    pub const fn unknown() -> SourceKey {
        SourceKey {
            strict: PrefixKey::EMPTY,
            wide: PrefixKey::EMPTY,
        }
    }
}
