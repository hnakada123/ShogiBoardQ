//! 宛先の規則（protocol/ipc.md 5章）と、すべてのダイヤルに規則を掛ける Transport の包み

mod ip;
mod policy;
mod shape;
mod transport;

pub use self::ip::{classify, IpClass, PrefixKey, SourceKey};
pub use self::policy::{AddrPolicy, MAX_ADDRS_PER_PEER};
pub use self::shape::{first_ip, has_known_shape, is_circuit, is_public_direct, peer_id_of, without_peer_id};
pub use self::transport::FilteredTransport;

#[cfg(test)]
#[allow(clippy::unwrap_used)]
mod tests {
    use std::net::IpAddr;

    use libp2p::{Multiaddr, PeerId};
    use sbq_protocol::network::Profile;

    use super::policy::MAX_ALLOWED_PRIVATE;
    use super::*;

    fn ma(s: &str) -> Multiaddr {
        s.parse().unwrap()
    }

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
        assert!(!local.usable(&ma("/ip4/127.0.0.1/tcp/1/ip6/2400:4050::1/tcp/4001")));
        assert!(local.usable(&ma("/ip4/127.0.0.1/tcp/4001")));
    }

    #[test]
    fn wrapped_and_deprecated_v6_ranges() {
        let ip = |s: &str| classify(s.parse::<IpAddr>().unwrap());
        assert_eq!(ip("2002:c0a8:0102::1"), IpClass::Forbidden);
        assert_eq!(ip("2002:7f00:0001::1"), IpClass::Forbidden);
        assert_eq!(ip("2002:0808:0808::1"), IpClass::Public);
        assert_eq!(ip("2001:0:4136:e378::1"), IpClass::Forbidden);
        assert_eq!(ip("fec0::1"), IpClass::Forbidden);
        assert_eq!(ip("100::1"), IpClass::Forbidden);
        assert_eq!(ip("64:ff9b:1::c0a8:102"), IpClass::Forbidden);
        assert_eq!(ip("2001:4860::8888"), IpClass::Public);
        assert_eq!(ip("192.88.99.1"), IpClass::Forbidden);
        assert_eq!(ip("11.88.99.1"), IpClass::Public);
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

    #[test]
    fn listen_addresses_that_are_external() {
        let internet = AddrPolicy::new(Profile::Internet, false);
        assert!(internet.listen_is_external(true, &ma("/ip4/8.8.8.8/tcp/4001")));
        assert!(!internet.listen_is_external(true, &ma("/ip4/192.168.1.2/tcp/4001")));
        assert!(!internet.listen_is_external(true, &ma("/ip4/127.0.0.1/tcp/4001")));
        assert!(!internet.listen_is_external(false, &ma("/ip4/8.8.8.8/tcp/4001")));
        let local = AddrPolicy::new(Profile::Local, false);
        assert!(!local.listen_is_external(false, &ma("/ip4/192.168.1.2/tcp/48210")));
        assert!(!local.listen_is_external(false, &ma("/ip4/127.0.0.1/tcp/48210")));
        assert!(!local.listen_is_external(false, &ma("/ip4/8.8.8.8/tcp/48210")));
        let local_relay_only = AddrPolicy::new(Profile::Local, true);
        assert!(!local_relay_only.listen_is_external(false, &ma("/ip4/192.168.1.2/tcp/48210")));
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
        assert!(!p.usable(&node));
        assert!(!p.allows_dial(&node));
        p.allow_node(node_peer, &node);
        assert!(p.usable(&node));
        assert!(p.allows_dial(&ma(&format!("/ip4/8.8.8.8/udp/4001/quic-v1/p2p/{node_peer}"))));
        assert!(!p.usable(&ma("/ip4/1.1.1.1/udp/4001/quic-v1")));
        assert!(!p.allows_dial(&ma("/ip4/1.1.1.1/tcp/4001")));
        assert!(!p.allows_dial(&ma("/ip6/2400:4050::1/udp/4001/quic-v1")));
        assert!(!p.allows_dial(&ma("/ip4/8.8.8.8/udp/4002/quic-v1")));
        let via_node = ma(&format!(
            "/ip4/8.8.8.8/udp/4001/quic-v1/p2p/{node_peer}/p2p-circuit/p2p/{dest}"
        ));
        assert!(p.usable(&via_node));
        assert!(p.allows_dial(&via_node));
        assert!(p.usable(&ma(&format!("/p2p/{node_peer}/p2p-circuit/p2p/{dest}"))));
        // 登録済みリレーの PeerId を偽装した別 IP への先頭ホップは拒否（M14）
        let spoofed_via_node = ma(&format!(
            "/ip4/1.1.1.1/udp/4001/quic-v1/p2p/{node_peer}/p2p-circuit/p2p/{dest}"
        ));
        assert!(!p.usable(&spoofed_via_node));
        assert!(!p.allows_dial(&spoofed_via_node));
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
        // M-2: relay_only は直接着信元をすべて拒否し、中継経由着信のみ許可する
        assert!(!p.accepts_source(&ma("/ip4/1.1.1.1/tcp/4001")));
        assert!(!AddrPolicy::new(Profile::Local, true).accepts_source(&ma("/ip4/127.0.0.1/tcp/4001")));
        assert!(p.accepts_source(&via_node));
        assert!(p.accepts_source(&ma(&format!("/p2p/{dest}"))));
        p.allow_node(other_peer, &ma("/ip4/192.168.1.9/tcp/4001"));
        assert!(!p.usable(&ma("/ip4/192.168.1.9/tcp/4001")));
        assert!(!p.usable(&ma(&format!("/p2p/{other_peer}/p2p-circuit/p2p/{dest}"))));
        assert!(p.advertisable(&via_node));
        assert!(!p.advertisable(&ma("/ip4/9.9.9.9/udp/4001/quic-v1")));
        let direct = AddrPolicy::new(Profile::Internet, false);
        assert!(direct.usable(&ma("/ip4/1.1.1.1/udp/4001/quic-v1")));
        assert!(direct.advertisable(&ma("/ip4/9.9.9.9/udp/4001/quic-v1")));
    }

    #[test]
    fn local_accepts_only_local_sources() {
        let p = AddrPolicy::new(Profile::Local, false);
        assert!(p.accepts_source(&ma("/ip4/127.0.0.1/tcp/50000")));
        assert!(p.accepts_source(&ma("/ip4/192.168.1.20/tcp/50000")));
        assert!(p.accepts_source(&ma("/ip4/10.1.2.3/udp/50000/quic-v1")));
        assert!(!p.accepts_source(&ma("/ip4/8.8.8.8/tcp/50000")));
        assert!(!p.accepts_source(&ma("/ip6/2400:4050::1/tcp/50000")));
        assert!(!p.accepts_source(&ma("/ip4/169.254.1.1/tcp/50000")));
        assert!(p.accepts_source(&ma("/p2p/12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN")));
        let internet = AddrPolicy::new(Profile::Internet, false);
        assert!(internet.accepts_source(&ma("/ip4/8.8.8.8/tcp/50000")));
        assert!(internet.accepts_source(&ma("/ip4/192.168.1.20/tcp/50000")));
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

    #[test]
    fn source_keys_have_two_tiers() {
        let key = |s: &str, profile| SourceKey::of_ip(s.parse::<IpAddr>().unwrap(), profile);
        let v4 = key("203.0.114.7", Profile::Internet);
        assert_eq!(v4.strict.as_slice(), &[203, 0, 114, 7]);
        assert_eq!(v4.wide.as_slice(), &[203, 0, 114]);
        assert_eq!(key("::ffff:203.0.114.7", Profile::Internet), v4);
        let v6 = key("2400:4050:1:2:3:4:5:6", Profile::Internet);
        assert_eq!(v6.strict.as_slice(), &[0x24, 0x00, 0x40, 0x50, 0, 1, 0, 2]);
        assert_eq!(v6.wide.as_slice(), &[0x24, 0x00, 0x40, 0x50, 0, 1]);
        assert_eq!(key("2400:4050:1:2:ffff::1", Profile::Internet), v6);
        let neighbour = key("2400:4050:1:3::1", Profile::Internet);
        assert_ne!(neighbour.strict, v6.strict);
        assert_eq!(neighbour.wide, v6.wide);
        let lan = key("192.168.1.20", Profile::Local);
        assert_eq!(
            (lan.strict.as_slice(), lan.wide.as_slice()),
            (&[192, 168, 1, 20][..], &[192, 168, 1, 20][..])
        );
        let relayed = ma("/p2p/12D3KooWDpJ7As7BWAwRMfu1VU2WCqNjvq387JEYKDBj4kx6nXTN");
        assert_eq!(SourceKey::of_addr(&relayed, Profile::Internet), None);
        assert_eq!(
            SourceKey::of_addr(&ma("/ip4/203.0.114.7/udp/1/quic-v1"), Profile::Internet),
            Some(v4)
        );
        assert!(SourceKey::unknown().strict.is_empty() && SourceKey::unknown().wide.is_empty());
    }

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
        assert!(!p.usable(&ma("/ip4/10.0.0.1/tcp/4001")));
        assert!(!p.usable(&ma("/ip4/10.0.0.5/tcp/4001")));
        assert!(p.usable(&ma("/ip4/10.0.0.6/tcp/4001")));
        assert!(p.usable(&ma(&format!("/ip4/10.0.0.{}/tcp/4001", MAX_ALLOWED_PRIVATE + 5))));
    }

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
        assert!(!direct.usable_for(None, &allowed));
        assert!(!direct.allows_dial(&allowed));
        assert!(direct.allows_dial_for(Some(peer_a), &allowed));
        assert!(!direct.allows_dial_for(Some(peer_b), &allowed));

        let relay_only = AddrPolicy::new(Profile::Internet, true);
        relay_only.allow_private_for(Some(peer_a), &allowed);
        assert!(!relay_only.usable_for(Some(peer_a), &allowed));
    }
}
