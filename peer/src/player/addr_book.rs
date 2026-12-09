//! ピアごとの宛先記憶（LRU 追い出し・対局相手保護）

use std::collections::HashMap;

use libp2p::{Multiaddr, PeerId};

use crate::addr;

/// 宛先を覚えるピアの上限
const MAX_ADDR_BOOK_PEERS: usize = 64;

/// 対局相手の再接続用宛先を LRU で保持するアドレス帳
#[derive(Default)]
pub(super) struct AddrBook {
    entries: HashMap<PeerId, (Vec<Multiaddr>, u64)>,
    seq: u64,
}

impl AddrBook {
    pub(super) fn contains(&self, peer: &PeerId) -> bool {
        self.entries.contains_key(peer)
    }

    /// ピアの宛先を覚える（重複を除き、上限到達時は protected 以外で最も古いエントリを LRU 追い出し）
    pub(super) fn remember(&mut self, peer: PeerId, addrs: &[Multiaddr], protected: Option<PeerId>) {
        if addrs.is_empty() {
            return;
        }
        if !self.entries.contains_key(&peer) && self.entries.len() >= MAX_ADDR_BOOK_PEERS {
            let victim = self
                .entries
                .iter()
                .filter(|(p, _)| Some(**p) != protected)
                .min_by_key(|(_, (_, seq))| *seq)
                .map(|(p, _)| *p);
            if let Some(old_peer) = victim {
                self.entries.remove(&old_peer);
            } else {
                return;
            }
        }
        self.seq = self.seq.saturating_add(1);
        let seq = self.seq;
        let (known, last_used) = self.entries.entry(peer).or_insert_with(|| (Vec::new(), seq));
        *last_used = seq;
        for a in addrs {
            if known.len() >= addr::MAX_ADDRS_PER_PEER {
                break;
            }
            if !known.contains(a) {
                known.push(a.clone());
            }
        }
    }

    /// 記憶しているピアの宛先一覧を取り出し、LRU 順位を更新する
    pub(super) fn lookup(&mut self, peer: &PeerId) -> Vec<Multiaddr> {
        self.seq = self.seq.saturating_add(1);
        let seq = self.seq;
        if let Some((addrs, last_used)) = self.entries.get_mut(peer) {
            *last_used = seq;
            addrs.clone()
        } else {
            Vec::new()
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

    #[test]
    fn lru_evicts_oldest_unprotected_and_keeps_game_peer() {
        let mut book = AddrBook::default();
        let game_peer = PeerId::random();
        let addr = [ma("/ip4/192.168.1.2/tcp/4001")];
        book.remember(game_peer, &addr, Some(game_peer));
        let mut others = Vec::new();
        for _ in 0..MAX_ADDR_BOOK_PEERS {
            let p = PeerId::random();
            book.remember(p, &addr, Some(game_peer));
            others.push(p);
        }
        assert!(book.contains(&game_peer));
        // 最古の非保護ピアが追い出され、新しいピアが入る
        assert!(!book.contains(others.first().unwrap()));
        assert!(book.contains(others.last().unwrap()));
        assert_eq!(book.lookup(&game_peer), addr);
    }
}
