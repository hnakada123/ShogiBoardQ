/// @file tsumeprooftable.cpp
/// @brief 証明数探索（df-pn）の置換表・証明駒表・世代管理見積もり表・フラット経路不詰表の実装

#include "tsumeprooftable.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace TsumeProof {

namespace {

/// 盤鍵チェイン付き結論配列（Proof / Refutation）の共通退避テンプレート
template <typename Entry, typename Meta, typename ScoreFn, typename KeepFn, typename BoardFn>
std::size_t pruneChainedEntries(HashTable<std::uint32_t>& heads,
                                std::vector<Entry>& entries,
                                std::vector<Meta>& metas,
                                std::size_t maxEntries,
                                std::size_t maxHeadSlots,
                                ScoreFn scoreOf,
                                KeepFn shouldKeep,
                                BoardFn boardOf)
{
    if (entries.empty()) {
        heads.clear();
        metas.clear();
        return 0;
    }
    using Score = decltype(scoreOf(entries[0], metas[0]));
    std::vector<Score> scores;
    scores.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        scores.push_back(scoreOf(entries[i], metas[i]));
    }
    const auto middle = scores.begin() + static_cast<std::ptrdiff_t>(scores.size() / 2);
    std::nth_element(scores.begin(), middle, scores.end());
    const Score threshold = *middle;

    const std::size_t before = entries.size();
    std::vector<Entry> kept;
    std::vector<Meta> keptMetas;
    kept.reserve(before / 2 + 1);
    keptMetas.reserve(before / 2 + 1);
    for (std::size_t i = 0; i < before; ++i) {
        if (shouldKeep(entries[i], metas[i], threshold)) {
            kept.push_back(entries[i]);
            keptMetas.push_back(metas[i]);
        }
    }
    if (kept.empty() && before > 1) {
        // すべて同一スコアだった場合は新しい側を一部だけ残して確実に空きを作る
        const std::size_t keepCount = std::max<std::size_t>(1, before / 4);
        const std::size_t start = before - keepCount;
        kept.insert(kept.end(), entries.begin() + static_cast<std::ptrdiff_t>(start), entries.end());
        keptMetas.insert(keptMetas.end(), metas.begin() + static_cast<std::ptrdiff_t>(start), metas.end());
    }

    heads.clear();
    entries.clear();
    metas.clear();
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (entries.size() >= maxEntries) break;
        std::uint32_t* head = heads.obtain(boardOf(keptMetas[i]), maxHeadSlots);
        if (!head) break;
        kept[i].next = *head;
        entries.push_back(kept[i]);
        metas.push_back(keptMetas[i]);
        *head = static_cast<std::uint32_t>(entries.size());
    }
    return before - entries.size();
}

} // namespace

void Dependencies::add(std::uint64_t key, int depth)
{
    shallowest = std::min(shallowest, depth);
    for (int i = 0; i < count; ++i) {
        if (keys[static_cast<std::size_t>(i)] == key) return;
    }
    if (count >= kMaxDependencies) {
        incomplete = true;
        return;
    }
    keys[static_cast<std::size_t>(count++)] = key;
}

void Dependencies::merge(const Dependencies& other)
{
    incomplete |= other.incomplete;
    const int otherShallowest = other.shallowest;
    for (int i = 0; i < other.count; ++i) add(other.keys[static_cast<std::size_t>(i)], otherShallowest);
    shallowest = std::min(shallowest, otherShallowest);
}

// ============================================================
// EstimateTable（世代管理 4-way セットアソシアティブ見積もり表）
// ============================================================

void EstimateTable::prepare()
{
    if (m_buckets.empty()) {
        m_buckets.assign(kInitialEstimateBuckets, Bucket{});
        m_generation = 1;
        m_prevGen = 0;
        m_used = 0;
        m_evictCursor = 0;
        return;
    }
    clear(false);
}

void EstimateTable::clear(bool keepPrevValid)
{
    if (m_buckets.empty()) {
        prepare();
        return;
    }
    const std::uint32_t oldGen = m_generation;
    m_used = 0;
    if (m_generation == std::numeric_limits<std::uint32_t>::max()) {
        for (Bucket& bucket : m_buckets) bucket.gens.fill(0);
        m_generation = 1;
        m_prevGen = 0;
    } else {
        ++m_generation;
        m_prevGen = keepPrevValid ? oldGen : 0;
    }
}

const Numbers* EstimateTable::find(std::uint64_t key) const
{
    if (m_buckets.empty() || m_used == 0) return nullptr;
    const Bucket& bucket = m_buckets[static_cast<std::size_t>(key) & (m_buckets.size() - 1)];
    for (std::size_t w = 0; w < kWays; ++w) {
        if (bucket.gens[w] == m_generation && bucket.keys[w] == key) return &bucket.values[w];
    }
    return nullptr;
}

const Numbers* EstimateTable::findOrPrev(std::uint64_t key, bool& isPrev) const
{
    isPrev = false;
    if (m_buckets.empty() || (m_used == 0 && m_prevGen == 0)) return nullptr;
    const Bucket& bucket = m_buckets[static_cast<std::size_t>(key) & (m_buckets.size() - 1)];
    const Numbers* prevHit = nullptr;
    for (std::size_t w = 0; w < kWays; ++w) {
        if (bucket.keys[w] == key) {
            if (bucket.gens[w] == m_generation) return &bucket.values[w];
            if (m_prevGen != 0 && bucket.gens[w] == m_prevGen) prevHit = &bucket.values[w];
        }
    }
    if (prevHit) isPrev = true;
    return prevHit;
}

void EstimateTable::grow()
{
    std::vector<Bucket> old = std::move(m_buckets);
    m_buckets.assign(old.size() * 2, Bucket{});
    const std::size_t mask = m_buckets.size() - 1;
    const std::uint32_t gen = m_generation;
    m_used = 0;
    m_prevGen = 0;
    for (const Bucket& src : old) {
        for (std::size_t w = 0; w < kWays; ++w) {
            if (src.gens[w] != gen) continue;
            Bucket& dst = m_buckets[static_cast<std::size_t>(src.keys[w]) & mask];
            for (std::size_t dw = 0; dw < kWays; ++dw) {
                if (dst.gens[dw] != gen) {
                    dst.keys[dw] = src.keys[w];
                    dst.values[dw] = src.values[w];
                    dst.gens[dw] = gen;
                    ++m_used;
                    break;
                }
            }
        }
    }
}

void EstimateTable::store(std::uint64_t key, Numbers numbers)
{
    if (m_buckets.empty()) prepare();
    const std::size_t capacity = m_buckets.size() * kWays;
    if (m_buckets.size() < kMaxEstimateBuckets && (m_used + 1) * 10 > capacity * 7) {
        grow();
    }
    Bucket& bucket = m_buckets[static_cast<std::size_t>(key) & (m_buckets.size() - 1)];
    std::size_t emptyWay = kWays;
    for (std::size_t w = 0; w < kWays; ++w) {
        if (bucket.gens[w] == m_generation) {
            if (bucket.keys[w] == key) {
                bucket.values[w] = numbers;
                return;
            }
        } else if (emptyWay == kWays) {
            emptyWay = w;
        }
    }
    if (emptyWay < kWays) {
        bucket.keys[emptyWay] = key;
        bucket.values[emptyWay] = numbers;
        bucket.gens[emptyWay] = m_generation;
        ++m_used;
        return;
    }
    // バケット内の全 4 ウェイが現役: 仮定詰み（pn==0）を避けつつ最小コストのエントリを局所置換
    std::size_t victim = (m_evictCursor++) & (kWays - 1);
    std::uint64_t minEffort = std::numeric_limits<std::uint64_t>::max();
    for (std::size_t i = 0; i < kWays; ++i) {
        const std::size_t w = (victim + i) & (kWays - 1);
        const Numbers& v = bucket.values[w];
        if (v.pn == 0) continue;
        const std::uint64_t effort = static_cast<std::uint64_t>(v.pn) + static_cast<std::uint64_t>(v.dn);
        if (effort < minEffort) {
            minEffort = effort;
            victim = w;
        }
    }
    bucket.keys[victim] = key;
    bucket.values[victim] = numbers;
    bucket.gens[victim] = m_generation;
}

// ============================================================
// PathDisproofTable（世代管理フラットオープンアドレス法）
// ============================================================

void PathDisproofTable::prepare()
{
    if (m_slots.empty()) {
        m_slots.assign(kInitialPathDisproofSlots, Slot{});
        m_generation = 1;
        m_used = 0;
        return;
    }
    clear();
}

void PathDisproofTable::clear()
{
    if (m_slots.empty()) {
        prepare();
        return;
    }
    if (m_used == 0) return;
    m_used = 0;
    if (m_generation == std::numeric_limits<std::uint32_t>::max()) {
        for (Slot& slot : m_slots) slot.gen = 0;
        m_generation = 1;
    } else {
        ++m_generation;
    }
}

const PathDisproof* PathDisproofTable::find(std::uint64_t key) const
{
    if (m_used == 0 || m_slots.empty()) return nullptr;
    const std::size_t mask = m_slots.size() - 1;
    for (std::size_t i = static_cast<std::size_t>(key) & mask;; i = (i + 1) & mask) {
        const Slot& slot = m_slots[i];
        if (slot.gen != m_generation) return nullptr;
        if (slot.key == key) return &slot.value;
    }
}

void PathDisproofTable::grow()
{
    std::vector<Slot> old = std::move(m_slots);
    m_slots.assign(old.size() * 2, Slot{});
    const std::uint32_t gen = m_generation;
    m_used = 0;
    for (const Slot& slot : old) {
        if (slot.gen == gen) insertInCurrent(slot.key, slot.value);
    }
}

void PathDisproofTable::insertInCurrent(std::uint64_t key, const PathDisproof& entry)
{
    const std::size_t mask = m_slots.size() - 1;
    for (std::size_t i = static_cast<std::size_t>(key) & mask;; i = (i + 1) & mask) {
        Slot& slot = m_slots[i];
        if (slot.gen != m_generation) {
            slot.key = key;
            slot.value = entry;
            slot.gen = m_generation;
            ++m_used;
            return;
        }
        if (slot.key == key) {
            slot.value = entry;
            return;
        }
    }
}

void PathDisproofTable::store(std::uint64_t key, const PathDisproof& entry)
{
    if (m_slots.empty()) prepare();
    if ((m_used + 1) * 10 > m_slots.size() * 7) {
        if (m_slots.size() < kMaxPathDisproofSlots) {
            grow();
        } else {
            // 覚えは探索を速くするだけなので、上限に達したら世代を進めて O(1) で一新する
            clear();
        }
    }
    insertInCurrent(key, entry);
}

// ============================================================
// ProofTable
// ============================================================

ProofTable::ProofTable(std::size_t verdictSlots)
{
    setVerdictSlots(verdictSlots);
}

void ProofTable::setVerdictSlots(std::size_t verdictSlots)
{
    std::size_t slots = kMinSlots;
    while (slots * 2 <= verdictSlots) slots *= 2;
    m_verdictSlots = slots;
}

void ProofTable::beginSearch(bool keepConclusions)
{
    if (!m_initialized || !keepConclusions) {
        m_verdicts.reset(std::min(kInitialSlots, m_verdictSlots));
        m_discardedVerdicts = 0;
        m_proofHeads.reset(kInitialSlots);
        m_proofs.clear();
        m_proofBoards.clear();
        m_refutationHeads.reset(std::min(kInitialSlots, m_verdictSlots));
        m_refutations.clear();
        m_refutationMeta.clear();
        m_initialized = true;
    } else {
        // 仮定詰み（assumedMate）は手数不定のため毎回消去し、確定済みの Proof / Refutation のみ継承する
        m_verdicts.reset(std::min(kInitialSlots, m_verdictSlots));
    }
    m_estimates.prepare();
    m_pathDisproofs.prepare();
}

void ProofTable::beginRun(bool keepPrevEstimatesValid)
{
    m_estimates.clear(keepPrevEstimatesValid);
    m_onPath.clear();
    m_pathDisproofs.clear();
}

std::uint64_t ProofTable::estimateKey(std::uint64_t key, int depth)
{
    const std::uint64_t mixed = key ^ ((static_cast<std::uint64_t>(depth) + 1) * 0x9E3779B97F4A7C15ULL);
    return mixed == 0 ? 1 : mixed;
}

const Proof* ProofTable::findProof(const Site& site, int remaining) const
{
    if (m_proofs.empty()) return nullptr;
    const std::uint32_t* head = m_proofHeads.find(site.board);
    if (!head) return nullptr;
    const Proof* best = nullptr;
    for (std::uint32_t index = *head; index != 0;) {
        const Proof& proof = m_proofs[index - 1];
        if (static_cast<int>(proof.length) <= remaining && site.hand.covers(proof.hand)
            && (!best || proof.length < best->length)) {
            best = &proof;
        }
        index = proof.next;
    }
    return best;
}

void ProofTable::pruneProofs()
{
    // 手数の短い証明は高頻度で再利用されるため優先的に残し、長い証明の半分を退避する
    m_discardedVerdicts += pruneChainedEntries(
        m_proofHeads, m_proofs, m_proofBoards, kMaxProofs, kMaxProofSlots,
        [](const Proof& proof, std::uint64_t) { return proof.length; },
        [](const Proof& proof, std::uint64_t, std::uint16_t threshold) { return proof.length < threshold; },
        [](std::uint64_t board) { return board; });
}

bool ProofTable::storeProof(const Site& site, Hand proofHand, int length, bool* storedNew)
{
    if (storedNew) *storedNew = false;
    std::uint32_t* head = m_proofHeads.obtain(site.board, kMaxProofSlots);
    if (!head) {
        pruneProofs();
        head = m_proofHeads.obtain(site.board, kMaxProofSlots);
        if (!head) return false;
    }
    const auto value = static_cast<std::uint16_t>(length);
    for (std::uint32_t index = *head; index != 0;) {
        Proof& proof = m_proofs[index - 1];
        // もっと少ない持ち駒で、同じか短い手数の結論がもうある
        if (proofHand.covers(proof.hand) && proof.length <= value) return true;
        // 今度の結論のほうが強い（少ない持ち駒で、同じか短い手数）: 置き換える
        if (proof.hand.covers(proofHand) && value <= proof.length) {
            proof.hand = proofHand;
            proof.length = value;
            if (storedNew) *storedNew = true;
            return true;
        }
        index = proof.next;
    }
    if (m_proofs.size() >= kMaxProofs) {
        pruneProofs();
        head = m_proofHeads.obtain(site.board, kMaxProofSlots);
        if (!head || m_proofs.size() >= kMaxProofs) return false;
    }
    m_proofs.push_back(Proof{proofHand, value, *head});
    m_proofBoards.push_back(site.board);
    *head = static_cast<std::uint32_t>(m_proofs.size());
    if (storedNew) *storedNew = true;
    return true;
}

const Refutation* ProofTable::findRefutation(const Site& site, int remaining) const
{
    if (m_refutations.empty()) return nullptr;
    const std::uint32_t* head = m_refutationHeads.find(site.board);
    if (!head) return nullptr;
    const Refutation* best = nullptr;
    for (std::uint32_t index = *head; index != 0;) {
        const Refutation& entry = m_refutations[index - 1];
        const bool always = entry.validUpTo == kRefutedAlways;
        if ((always || static_cast<int>(entry.validUpTo) >= remaining) && entry.hand.covers(site.hand)) {
            if (always) return &entry;
            best = &entry;
        }
        index = entry.next;
    }
    return best;
}

void ProofTable::pruneRefutations()
{
    const std::size_t maxEntries = std::max<std::size_t>(kMinSlots, m_verdictSlots);
    m_discardedVerdicts += pruneChainedEntries(
        m_refutationHeads, m_refutations, m_refutationMeta, maxEntries, m_verdictSlots,
        [](const Refutation&, const RefutationMeta& meta) { return meta.work; },
        [](const Refutation&, const RefutationMeta& meta, std::uint32_t threshold) { return meta.work > threshold; },
        [](const RefutationMeta& meta) { return meta.board; });
}

bool ProofTable::storeRefutation(const Site& site, Hand disproofHand, bool limited, int remaining, std::uint64_t work,
                                 bool* storedNew)
{
    if (storedNew) *storedNew = false;
    const std::uint16_t valid = limited
        ? static_cast<std::uint16_t>(std::clamp(remaining, 0, static_cast<int>(kRefutedAlways) - 1))
        : kRefutedAlways;
    const std::uint32_t workSat = saturated(work, kInfinite);

    std::uint32_t* head = m_refutationHeads.obtain(site.board, m_verdictSlots);
    if (!head) {
        pruneRefutations();
        head = m_refutationHeads.obtain(site.board, m_verdictSlots);
        if (!head) return false;
    }
    for (std::uint32_t index = *head; index != 0;) {
        Refutation& entry = m_refutations[index - 1];
        RefutationMeta& meta = m_refutationMeta[index - 1];
        if (entry.hand.covers(disproofHand) && entry.validUpTo >= valid) {
            meta.work = std::max(meta.work, workSat);
            return true;
        }
        if (disproofHand.covers(entry.hand) && valid >= entry.validUpTo) {
            entry.hand = disproofHand;
            entry.validUpTo = valid;
            meta.work = std::max(meta.work, workSat);
            if (storedNew) *storedNew = true;
            return true;
        }
        index = entry.next;
    }
    const std::size_t maxEntries = std::max<std::size_t>(kMinSlots, m_verdictSlots);
    if (m_refutations.size() >= maxEntries) {
        pruneRefutations();
        head = m_refutationHeads.obtain(site.board, m_verdictSlots);
        if (!head || m_refutations.size() >= maxEntries) return false;
    }
    m_refutations.push_back(Refutation{disproofHand, valid, *head});
    m_refutationMeta.push_back(RefutationMeta{site.board, workSat});
    *head = static_cast<std::uint32_t>(m_refutations.size());
    if (storedNew) *storedNew = true;
    return true;
}

Verdict* ProofTable::obtainVerdict(std::uint64_t key)
{
    if (Verdict* verdict = m_verdicts.obtain(key, m_verdictSlots)) return verdict;
    // 一杯: 調べた局面の数の少ない（調べ直しやすい）結論から半分ほど捨てる
    std::vector<std::uint32_t> works;
    works.reserve(m_verdicts.size());
    m_verdicts.forEach([&works](const Verdict& verdict) { works.push_back(verdict.work); });
    const auto middle = works.begin() + static_cast<std::ptrdiff_t>(works.size() / 2);
    std::nth_element(works.begin(), middle, works.end());
    const std::uint32_t threshold = works.empty() ? 0 : *middle;
    const std::size_t before = m_verdicts.size();
    m_verdicts.retain([threshold](const Verdict& verdict) { return verdict.work > threshold; });
    m_discardedVerdicts += before - m_verdicts.size();
    return m_verdicts.obtain(key, m_verdictSlots);
}

bool ProofTable::storeAssumedMate(std::uint64_t key, std::uint64_t work)
{
    Verdict* verdict = obtainVerdict(key);
    if (!verdict) return false;
    verdict->assumedMate = true;
    verdict->work = std::max(verdict->work, saturated(work, kInfinite));
    return true;
}

const Numbers* ProofTable::findEstimate(std::uint64_t key, int depth) const
{
    return m_estimates.find(estimateKey(key, depth));
}

const Numbers* ProofTable::findEstimateOrPrev(std::uint64_t key, int depth, bool& isPrev) const
{
    return m_estimates.findOrPrev(estimateKey(key, depth), isPrev);
}

void ProofTable::storeEstimate(std::uint64_t key, int depth, Numbers numbers)
{
    m_estimates.store(estimateKey(key, depth), numbers);
}

bool ProofTable::recallPathDisproof(std::uint64_t key, int remaining, Disproof& disproof) const
{
    const PathDisproof* found = m_pathDisproofs.find(key);
    if (!found || found->validUpTo < remaining) return false;
    Dependencies current;
    for (int i = 0; i < found->dependencies.count; ++i) {
        const std::uint64_t dependency = found->dependencies.keys[static_cast<std::size_t>(i)];
        const int* onPath = m_onPath.find(dependency);
        if (!onPath) return false;     // 頼っている局面が今の手順に無い: この覚えは使えない
        current.add(dependency, *onPath);
    }
    disproof.dependencies = current;
    disproof.limited = found->validUpTo != kUnlimited;
    return true;
}

void ProofTable::rememberPathDisproof(std::uint64_t key, const Dependencies& dependencies, int validUpTo)
{
    m_pathDisproofs.store(key, PathDisproof{dependencies, validUpTo});
}

} // namespace TsumeProof
