#ifndef TSUMEPROOFSHARED_H
#define TSUMEPROOFSHARED_H

/// @file tsumeproofshared.h
/// @brief 並列 df-pn 用の非同期結論共有ハブ（獲得免疫）と浅層混雑課金テーブル（空間ピグー税）

#include "tsumeprooftable.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace TsumeProof {

/// 並列 df-pn ワーカー間で経路非依存の確定結論（Proof / Refutation）を低頻度バッチ同期する共有ハブ。
/// 数学的健全性:
///   - SharedProof{board, hand, length}: 同一盤面かつ攻方持駒 >= hand なら length 手以内に詰み
///   - SharedRefutation{board, hand, validUpTo}: 同一盤面かつ攻方持駒 <= hand かつ残手数 <= validUpTo なら不詰
class SharedLemmaHub
{
public:
    struct SharedProof {
        std::uint64_t board = 0;
        Hand hand;
        std::uint16_t length = 0;
        std::uint16_t owner = 0;
    };

    struct SharedRefutation {
        std::uint64_t board = 0;
        Hand hand;
        std::uint16_t validUpTo = 0;
        std::uint16_t owner = 0;
        std::uint32_t work = 0;
    };

    static constexpr std::size_t kMaxSharedProofs = 131072;
    static constexpr std::size_t kMaxSharedRefs = 131072;

    void clear()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_proofs.clear();
        m_refs.clear();
        if (m_proofs.capacity() < 4096) m_proofs.reserve(4096);
        if (m_refs.capacity() < 4096) m_refs.reserve(4096);
        m_proofCount.store(0, std::memory_order_relaxed);
        m_refCount.store(0, std::memory_order_relaxed);
    }

    /// ワーカーの出庫バッファを一括登録し、他ワーカーの新着分を取り出す
    void sync(std::uint16_t workerId,
              std::vector<SharedProof>& outProofs,
              std::vector<SharedRefutation>& outRefs,
              std::size_t& proofCursor,
              std::size_t& refCursor,
              std::vector<SharedProof>& inProofs,
              std::vector<SharedRefutation>& inRefs)
    {
        inProofs.clear();
        inRefs.clear();
        const bool hasOut = !outProofs.empty() || !outRefs.empty();
        const bool hasIn = m_proofCount.load(std::memory_order_acquire) > proofCursor
                        || m_refCount.load(std::memory_order_acquire) > refCursor;
        if (!hasOut && !hasIn) return;

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!outProofs.empty() && m_proofs.size() < kMaxSharedProofs) {
            const std::size_t room = kMaxSharedProofs - m_proofs.size();
            const std::size_t count = std::min(room, outProofs.size());
            m_proofs.insert(m_proofs.end(), outProofs.begin(),
                            outProofs.begin() + static_cast<std::ptrdiff_t>(count));
            m_proofCount.store(m_proofs.size(), std::memory_order_release);
        }
        outProofs.clear();

        if (!outRefs.empty() && m_refs.size() < kMaxSharedRefs) {
            const std::size_t room = kMaxSharedRefs - m_refs.size();
            const std::size_t count = std::min(room, outRefs.size());
            m_refs.insert(m_refs.end(), outRefs.begin(),
                          outRefs.begin() + static_cast<std::ptrdiff_t>(count));
            m_refCount.store(m_refs.size(), std::memory_order_release);
        }
        outRefs.clear();

        while (proofCursor < m_proofs.size()) {
            const SharedProof& p = m_proofs[proofCursor++];
            if (p.owner != workerId) inProofs.push_back(p);
        }
        while (refCursor < m_refs.size()) {
            const SharedRefutation& r = m_refs[refCursor++];
            if (r.owner != workerId) inRefs.push_back(r);
        }
    }

private:
    std::mutex m_mutex;
    std::vector<SharedProof> m_proofs;
    std::vector<SharedRefutation> m_refs;
    std::atomic<std::size_t> m_proofCount{0};
    std::atomic<std::size_t> m_refCount{0};
};

/// 並列 df-pn 浅層ブランチの動的散開用・空間ピグー混雑課金テーブル（Virtual Loss、16KB）
class CongestionTable
{
public:
    static constexpr std::size_t kSize = 4096;
    static constexpr std::size_t kMask = kSize - 1;

    void clear()
    {
        for (auto& count : m_counts) count.store(0, std::memory_order_relaxed);
    }
    void enter(std::uint64_t key)
    {
        m_counts[indexOf(key)].fetch_add(1, std::memory_order_relaxed);
    }
    void leave(std::uint64_t key)
    {
        m_counts[indexOf(key)].fetch_sub(1, std::memory_order_relaxed);
    }
    std::uint32_t load(std::uint64_t key) const
    {
        return m_counts[indexOf(key)].load(std::memory_order_relaxed);
    }

private:
    static std::size_t indexOf(std::uint64_t key)
    {
        return static_cast<std::uint32_t>(key ^ (key >> 17)) & kMask;
    }

    std::array<std::atomic<std::uint32_t>, kSize> m_counts{};
};

/// 各ワーカーのバッチ共有入出力バッファとカーソル管理
struct WorkerSyncState {
    std::vector<SharedLemmaHub::SharedProof> outProofs;
    std::vector<SharedLemmaHub::SharedRefutation> outRefs;
    std::vector<SharedLemmaHub::SharedProof> inProofs;
    std::vector<SharedLemmaHub::SharedRefutation> inRefs;
    std::size_t proofCursor = 0;
    std::size_t refCursor = 0;

    void reset()
    {
        outProofs.clear();
        outRefs.clear();
        inProofs.clear();
        inRefs.clear();
        proofCursor = 0;
        refCursor = 0;
    }

    void syncInto(SharedLemmaHub& hub, std::uint16_t workerId, ProofTable& table)
    {
        hub.sync(workerId, outProofs, outRefs, proofCursor, refCursor, inProofs, inRefs);
        for (const auto& p : inProofs) {
            table.storeProof(Site{p.board, p.hand}, p.hand, static_cast<int>(p.length));
        }
        for (const auto& r : inRefs) {
            const bool limited = (r.validUpTo != kRefutedAlways);
            table.storeRefutation(Site{r.board, r.hand}, r.hand, limited, static_cast<int>(r.validUpTo), r.work);
        }
    }
};

} // namespace TsumeProof

#endif // TSUMEPROOFSHARED_H
