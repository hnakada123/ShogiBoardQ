//! 数と頻度の上限の小さな部品（相手ごとにも数える同時の処理の枠・接続元の2段の上限・トークンバケット）
//!
//! Copy 値型の `PrefixKey` と `Entry` API により 0 アロケーション・O(1) で数える。

use std::collections::hash_map::Entry;
use std::collections::HashMap;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::Instant;

use libp2p::PeerId;

use crate::addr::{PrefixKey, SourceKey};

/// 接続元ごとの上限（2段。addr::SourceKey）
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct TierLimits {
    pub per_source: usize,
    pub per_prefix: usize,
}

fn count_up(map: &mut HashMap<PrefixKey, usize>, key: PrefixKey) {
    let entry = map.entry(key).or_insert(0);
    *entry = entry.saturating_add(1);
}

fn count_down(map: &mut HashMap<PrefixKey, usize>, key: PrefixKey) {
    if let Entry::Occupied(mut occ) = map.entry(key) {
        let next = occ.get().saturating_sub(1);
        if next == 0 {
            occ.remove();
        } else {
            *occ.get_mut() = next;
        }
    }
}

/// 接続元の2段ごとの数（0 アロケーション・O(1) 判定。数が 0 になった項目は消す）
#[derive(Default)]
pub struct TierCounts {
    per_source: HashMap<PrefixKey, usize>,
    per_prefix: HashMap<PrefixKey, usize>,
}

impl TierCounts {
    /// key の接続元と、同じアドレス帯の数
    pub fn of(&self, key: &SourceKey) -> (usize, usize) {
        (
            self.per_source.get(&key.strict).copied().unwrap_or(0),
            self.per_prefix.get(&key.wide).copied().unwrap_or(0),
        )
    }

    /// もう1つ数えても、どちらの段も上限の内か
    pub fn admits(&self, key: &SourceKey, limits: TierLimits) -> bool {
        let (source, prefix) = self.of(key);
        source < limits.per_source && prefix < limits.per_prefix
    }

    pub fn up(&mut self, key: &SourceKey) {
        count_up(&mut self.per_source, key.strict);
        count_up(&mut self.per_prefix, key.wide);
    }

    pub fn down(&mut self, key: &SourceKey) {
        count_down(&mut self.per_source, key.strict);
        count_down(&mut self.per_prefix, key.wide);
    }
}

/// 同時に処理しているものの数（全体と、接続元の2段。上限は使う側が決める）
#[derive(Default)]
pub struct SourceSlots {
    total: usize,
    counts: TierCounts,
}

impl SourceSlots {
    /// 全体と接続元の2段の上限の内なら、枠を1つ使って true
    pub fn enter(&mut self, key: &SourceKey, max_total: usize, limits: TierLimits) -> bool {
        if self.total >= max_total || !self.counts.admits(key, limits) {
            return false;
        }
        self.total = self.total.saturating_add(1);
        self.counts.up(key);
        true
    }

    /// 使った枠を1つ戻す
    pub fn leave(&mut self, key: &SourceKey) {
        self.total = self.total.saturating_sub(1);
        self.counts.down(key);
    }
}

/// 同時に処理しているものの数（全体と相手ごと。上限は使う側が決める）
#[derive(Default)]
pub struct PeerSlots {
    total: usize,
    per_peer: HashMap<PeerId, usize>,
}

impl PeerSlots {
    /// 全体と相手ごとの上限の内なら、枠を1つ使って true
    pub fn enter(&mut self, peer: &PeerId, max_total: usize, max_per_peer: usize) -> bool {
        let mine = self.per_peer.get(peer).copied().unwrap_or(0);
        if self.total >= max_total || mine >= max_per_peer {
            return false;
        }
        self.total = self.total.saturating_add(1);
        self.per_peer.insert(*peer, mine.saturating_add(1));
        true
    }

    /// 使った枠を1つ戻す
    pub fn leave(&mut self, peer: &PeerId) {
        self.total = self.total.saturating_sub(1);
        if let Entry::Occupied(mut occ) = self.per_peer.entry(*peer) {
            let left = occ.get().saturating_sub(1);
            if left == 0 {
                occ.remove();
            } else {
                *occ.get_mut() = left;
            }
        }
    }
}

/// 頻度の上限（トークンバケット。値はミリ単位のトークン）
pub struct TokenBucket {
    tokens_milli: u64,
    last: Instant,
}

impl TokenBucket {
    /// burst 件分を持って始める
    pub fn full(burst: u64, now: Instant) -> TokenBucket {
        TokenBucket {
            tokens_milli: burst.saturating_mul(1000),
            last: now,
        }
    }

    /// 前の時刻からの分だけ戻す（burst 件分まで）
    pub fn refill(&mut self, now: Instant, rate: u64, burst: u64) {
        let elapsed_ms = u64::try_from(now.saturating_duration_since(self.last).as_millis()).unwrap_or(u64::MAX);
        self.last = now;
        self.tokens_milli = self
            .tokens_milli
            .saturating_add(elapsed_ms.saturating_mul(rate))
            .min(burst.saturating_mul(1000));
    }

    /// 戻してから1件分を使う。足りなければ使わずに false
    pub fn take(&mut self, now: Instant, rate: u64, burst: u64) -> bool {
        self.refill(now, rate, burst);
        if !self.has_one() {
            return false;
        }
        self.spend_one();
        true
    }

    /// 1件分が残っているか
    pub fn has_one(&self) -> bool {
        self.tokens_milli >= 1000
    }

    /// 1件分を使う（残っていなければ 0 のまま）
    pub fn spend_one(&mut self) {
        self.tokens_milli = self.tokens_milli.saturating_sub(1000);
    }

    /// burst 件分まで戻っているか
    pub fn is_full(&self, burst: u64) -> bool {
        self.tokens_milli >= burst.saturating_mul(1000)
    }
}

/// 受信キューの保留バイト数を RAII で管理するガード（Drop で自動減算し、経路漏れによるリークを構造的に防ぐ）
pub struct PendingBytesGuard {
    counter: Arc<AtomicUsize>,
    bytes: usize,
}

impl PendingBytesGuard {
    /// CAS で上限検査と加算を原子的に行う（上限超過時は加算せず None）
    pub fn try_acquire(counter: Arc<AtomicUsize>, bytes: usize, limit: usize) -> Option<Self> {
        let mut current = counter.load(Ordering::Acquire);
        loop {
            let next = current.checked_add(bytes)?;
            if next > limit {
                return None;
            }
            match counter.compare_exchange_weak(current, next, Ordering::AcqRel, Ordering::Acquire) {
                Ok(_) => return Some(Self { counter, bytes }),
                Err(observed) => current = observed,
            }
        }
    }

    /// 最初のフレーム転送用（単一フレーム <= MAX_FRAME_BYTES で既検証）
    pub fn acquire_unbounded(counter: Arc<AtomicUsize>, bytes: usize) -> Self {
        counter.fetch_add(bytes, Ordering::AcqRel);
        Self { counter, bytes }
    }
}

impl Drop for PendingBytesGuard {
    fn drop(&mut self) {
        self.counter.fetch_sub(self.bytes, Ordering::AcqRel);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Duration;

    #[test]
    fn slots_are_limited_in_total_and_per_peer() {
        let mut slots = PeerSlots::default();
        let (a, b, c) = (PeerId::random(), PeerId::random(), PeerId::random());
        assert!(slots.enter(&a, 3, 2));
        assert!(slots.enter(&a, 3, 2));
        assert!(!slots.enter(&a, 3, 2));
        assert!(slots.enter(&b, 3, 2));
        assert!(!slots.enter(&c, 3, 2));
        slots.leave(&a);
        assert!(slots.enter(&c, 3, 2));
        let mut empty = PeerSlots::default();
        empty.leave(&a);
        assert!(empty.enter(&a, 1, 1));
        assert!(!empty.enter(&b, 1, 1));
    }

    fn source(strict: &[u8], wide: &[u8]) -> SourceKey {
        SourceKey {
            strict: PrefixKey::from_slice(strict),
            wide: PrefixKey::from_slice(wide),
        }
    }

    #[test]
    fn tier_counts_track_both_tiers_in_o1() {
        let limits = TierLimits {
            per_source: 2,
            per_prefix: 3,
        };
        let a = source(&[1, 2, 3, 4], &[1, 2, 3]);
        let b = source(&[1, 2, 3, 5], &[1, 2, 3]);
        let other = source(&[9, 9, 9, 9], &[9, 9, 9]);
        let mut counts = TierCounts::default();
        for _ in 0..2 {
            assert!(counts.admits(&a, limits));
            counts.up(&a);
        }
        assert!(!counts.admits(&a, limits));
        assert!(counts.admits(&b, limits));
        counts.up(&b);
        assert!(!counts.admits(&b, limits));
        assert!(counts.admits(&other, limits));
        counts.down(&a);
        assert!(counts.admits(&a, limits));
        assert!(counts.admits(&b, limits));
    }

    #[test]
    fn source_slots_are_limited_in_total_and_per_tier() {
        let limits = TierLimits {
            per_source: 2,
            per_prefix: 3,
        };
        let mut slots = SourceSlots::default();
        let a = source(&[1, 2, 3, 4], &[1, 2, 3]);
        let b = source(&[1, 2, 3, 5], &[1, 2, 3]);
        let c = source(&[5, 5, 5, 5], &[5, 5, 5]);
        assert!(slots.enter(&a, 4, limits));
        assert!(slots.enter(&a, 4, limits));
        assert!(!slots.enter(&a, 4, limits));
        assert!(slots.enter(&b, 4, limits));
        assert!(!slots.enter(&b, 4, limits));
        assert!(slots.enter(&c, 4, limits));
        assert!(!slots.enter(&source(&[7, 7, 7, 7], &[7, 7, 7]), 4, limits));
        slots.leave(&a);
        assert!(slots.enter(&b, 4, limits));
        let mut empty = SourceSlots::default();
        empty.leave(&a);
        assert!(empty.enter(&a, 1, limits));
    }

    #[test]
    fn bucket_allows_a_burst_then_the_rate() {
        let t0 = Instant::now();
        let mut bucket = TokenBucket::full(10, t0);
        let allowed = (0..20).filter(|_| bucket.take(t0, 5, 10)).count();
        assert_eq!(allowed, 10);
        assert!(!bucket.is_full(10));
        let t1 = t0.checked_add(Duration::from_secs(1)).unwrap_or(t0);
        let allowed = (0..20).filter(|_| bucket.take(t1, 5, 10)).count();
        assert_eq!(allowed, 5);
        let later = t0.checked_add(Duration::from_secs(60)).unwrap_or(t0);
        bucket.refill(later, 5, 10);
        assert!(bucket.is_full(10));
        let allowed = (0..20).filter(|_| bucket.take(later, 5, 10)).count();
        assert_eq!(allowed, 10);
    }

    #[test]
    fn pending_bytes_guard_enforces_limit_and_releases_on_drop() {
        let counter = Arc::new(AtomicUsize::new(0));
        let g1 = PendingBytesGuard::try_acquire(counter.clone(), 60, 100);
        assert!(g1.is_some());
        assert_eq!(counter.load(Ordering::Acquire), 60);
        // 上限を超える取得は加算せず None
        assert!(PendingBytesGuard::try_acquire(counter.clone(), 41, 100).is_none());
        assert_eq!(counter.load(Ordering::Acquire), 60);
        let g2 = PendingBytesGuard::try_acquire(counter.clone(), 40, 100);
        assert!(g2.is_some());
        assert_eq!(counter.load(Ordering::Acquire), 100);
        drop(g1);
        assert_eq!(counter.load(Ordering::Acquire), 40);
        drop(g2);
        assert_eq!(counter.load(Ordering::Acquire), 0);
    }
}
