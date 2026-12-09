//! 相手との libp2p の接続（相手ごとの接続と中継経由か・接続ができた時刻・受け付けた接続の接続元）
//!
//! 接続元ごとの数え上げには `TierCounts` を使い、O(1)・0 アロケーションで上限を判定する。

use std::collections::HashMap;
use std::time::{Duration, Instant};

use libp2p::swarm::ConnectionId;
use libp2p::PeerId;

use super::outbound::{self, Links};
use crate::addr::SourceKey;
use crate::ipc::Route;
use crate::limits::{TierCounts, TierLimits};

/// 相手との接続
#[derive(Default)]
pub struct PeerLinks {
    /// 相手ごとの接続と、中継経由か
    by_peer: HashMap<PeerId, HashMap<ConnectionId, bool>>,
    /// 接続ができた時刻（中継経由の接続で、直接の接続を待つ時間を測る）
    since: HashMap<ConnectionId, Instant>,
    /// 受け付けた接続の接続元（2段。addr::SourceKey）
    inbound_sources: HashMap<ConnectionId, SourceKey>,
    /// 受け付けた接続の 2 段カウンタ（O(1) 判定）
    inbound_counts: TierCounts,
}

impl PeerLinks {
    /// 届いた直接の接続を受け付けるか。接続元の分からない接続は受け付ける
    pub fn admit_inbound(&mut self, id: ConnectionId, key: Option<SourceKey>, limits: TierLimits) -> bool {
        let Some(key) = key else {
            return true;
        };
        if !self.inbound_counts.admits(&key, limits) {
            return false;
        }
        if let Some(prev) = self.inbound_sources.insert(id, key) {
            self.inbound_counts.down(&prev);
        }
        self.inbound_counts.up(&key);
        true
    }

    /// 相手から届いた（数に入れた）接続の接続元（どれか1つ。相手から届いた接続が無ければ None）
    pub fn source_of_peer(&self, peer: &PeerId) -> Option<SourceKey> {
        self.by_peer
            .get(peer)?
            .keys()
            .find_map(|id| self.inbound_sources.get(id).copied())
    }

    /// 接続を受け付けた（数に入れる）
    pub fn established(&mut self, peer: PeerId, id: ConnectionId, relayed: bool, now: Instant) {
        self.by_peer.entry(peer).or_default().insert(id, relayed);
        self.since.insert(id, now);
    }

    /// 接続が閉じた。数に入れていた接続なら、相手との接続がもう無いか（Some(true) で無い）。
    /// 数に入れていなかった接続（受け付けずに閉じた接続）は None
    pub fn closed(&mut self, peer: &PeerId, id: ConnectionId) -> Option<bool> {
        if let Some(key) = self.inbound_sources.remove(&id) {
            self.inbound_counts.down(&key);
        }
        self.since.remove(&id);
        let links = self.by_peer.get_mut(peer)?;
        links.remove(&id)?;
        if !links.is_empty() {
            return Some(false);
        }
        self.by_peer.remove(peer);
        Some(true)
    }

    /// 相手と接続しているか
    pub fn contains(&self, peer: &PeerId) -> bool {
        self.by_peer.contains_key(peer)
    }

    /// 接続している相手の数
    pub fn peer_count(&self) -> usize {
        self.by_peer.len()
    }

    /// 相手との接続から見た経路（1つでも直接の接続があれば直接。接続が無ければ直接）
    pub fn route_of(&self, peer: &PeerId) -> Route {
        match self.by_peer.get(peer) {
            Some(links) if links.values().any(|relayed| !relayed) => Route::Direct,
            Some(links) if !links.is_empty() => Route::Relay,
            _ => Route::Direct,
        }
    }

    /// 相手との中継経由の接続
    pub fn relayed_ids(&self, peer: &PeerId) -> Vec<ConnectionId> {
        self.by_peer
            .get(peer)
            .into_iter()
            .flatten()
            .filter(|(_, relayed)| **relayed)
            .map(|(id, _)| *id)
            .collect()
    }

    /// 中継経由のみでつながっている相手について、最も古い中継接続の開始時刻を返す（イベント駆動の穴あけ待機期限計算用）
    pub fn oldest_relayed_only_since(&self, peer: &PeerId) -> Option<Instant> {
        let links = self.by_peer.get(peer)?;
        let mut oldest: Option<Instant> = None;
        for (id, relayed) in links {
            if !*relayed {
                return None;
            }
            if let Some(&since) = self.since.get(id) {
                oldest = Some(oldest.map_or(since, |o| o.min(since)));
            }
        }
        oldest
    }

    /// 相手との接続の様子（対局ストリームを開く前に見る）
    pub fn summary(&self, peer: &PeerId, hole_punching: bool, now: Instant) -> Links {
        let mut links = Links {
            direct: 0,
            relayed: 0,
            relayed_for: Duration::ZERO,
            hole_punching,
        };
        for (id, relayed) in self.by_peer.get(peer).into_iter().flatten() {
            if *relayed {
                links.relayed = links.relayed.saturating_add(1);
                let age = self
                    .since
                    .get(id)
                    .map_or(outbound::HOLE_PUNCH_WAIT, |since| now.saturating_duration_since(*since));
                links.relayed_for = links.relayed_for.max(age);
            } else {
                links.direct = links.direct.saturating_add(1);
            }
        }
        links
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::addr::PrefixKey;

    fn id(n: usize) -> ConnectionId {
        ConnectionId::new_unchecked(n)
    }

    #[test]
    fn route_follows_the_links() {
        let now = Instant::now();
        let peer = PeerId::random();
        let mut links = PeerLinks::default();
        assert_eq!(links.route_of(&peer), Route::Direct);
        links.established(peer, id(1), true, now);
        assert_eq!(links.route_of(&peer), Route::Relay);
        assert_eq!(links.relayed_ids(&peer), vec![id(1)]);
        links.established(peer, id(2), false, now);
        assert_eq!(links.route_of(&peer), Route::Direct);
        assert_eq!(links.peer_count(), 1);
        assert_eq!(links.closed(&peer, id(2)), Some(false));
        assert_eq!(links.route_of(&peer), Route::Relay);
        assert_eq!(links.closed(&peer, id(1)), Some(true));
        assert!(!links.contains(&peer));
        assert_eq!(links.peer_count(), 0);
    }

    #[test]
    fn closing_an_untracked_connection_does_not_drop_the_peer() {
        let now = Instant::now();
        let peer = PeerId::random();
        let mut links = PeerLinks::default();
        assert_eq!(links.closed(&peer, id(1)), None);
        links.established(peer, id(2), true, now);
        assert_eq!(links.closed(&peer, id(3)), None);
        assert!(links.contains(&peer));
    }

    fn key(strict: &[u8], wide: &[u8]) -> SourceKey {
        SourceKey {
            strict: PrefixKey::from_slice(strict),
            wide: PrefixKey::from_slice(wide),
        }
    }

    #[test]
    fn inbound_connections_are_limited_per_source_and_prefix() {
        let limits = TierLimits {
            per_source: 2,
            per_prefix: 3,
        };
        let peer = PeerId::random();
        let mut links = PeerLinks::default();
        let home = key(&[203, 0, 114, 7], &[203, 0, 114]);
        let neighbour = key(&[203, 0, 114, 8], &[203, 0, 114]);
        assert!(links.admit_inbound(id(0), Some(home), limits));
        assert!(links.admit_inbound(id(1), Some(home), limits));
        assert!(!links.admit_inbound(id(100), Some(home), limits));
        assert!(links.admit_inbound(id(2), Some(neighbour), limits));
        assert!(!links.admit_inbound(id(101), Some(neighbour), limits));
        assert!(links.admit_inbound(id(3), Some(key(&[198, 51, 101, 1], &[198, 51, 101])), limits));
        assert!(links.admit_inbound(id(102), None, limits));
        assert_eq!(links.closed(&peer, id(0)), None);
        assert!(links.admit_inbound(id(103), Some(home), limits));
    }

    #[test]
    fn source_of_a_peer_comes_from_its_inbound_connections() {
        let limits = TierLimits {
            per_source: 8,
            per_prefix: 8,
        };
        let now = Instant::now();
        let peer = PeerId::random();
        let mut links = PeerLinks::default();
        assert_eq!(links.source_of_peer(&peer), None);
        links.established(peer, id(1), false, now);
        assert_eq!(links.source_of_peer(&peer), None);
        let home = key(&[192, 168, 1, 20], &[192, 168, 1, 20]);
        assert!(links.admit_inbound(id(2), Some(home), limits));
        links.established(peer, id(2), false, now);
        assert_eq!(links.source_of_peer(&peer), Some(home));
        assert_eq!(links.source_of_peer(&PeerId::random()), None);
        assert_eq!(links.closed(&peer, id(2)), Some(false));
        assert_eq!(links.source_of_peer(&peer), None);
    }

    #[test]
    fn summary_counts_the_links() {
        let now = Instant::now();
        let peer = PeerId::random();
        let mut links = PeerLinks::default();
        links.established(peer, id(1), true, now);
        links.established(peer, id(2), false, now);
        let later = now.checked_add(Duration::from_secs(2)).unwrap_or(now);
        links.established(peer, id(3), true, later);
        let summary = links.summary(&peer, true, later);
        assert_eq!(
            summary,
            Links {
                direct: 1,
                relayed: 2,
                relayed_for: later.saturating_duration_since(now),
                hole_punching: true
            }
        );
        let none = links.summary(&PeerId::random(), false, later);
        assert_eq!((none.direct, none.relayed, none.hole_punching), (0, 0, false));
    }
}
