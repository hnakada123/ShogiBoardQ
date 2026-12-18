#ifndef RETROGRADEVISITEDSET_H
#define RETROGRADEVISITEDSET_H

/// @file retrogradevisitedset.h
/// @brief 逆算探索向けの FIFO 容量制限付き既出局面ハッシュ集合

#include <QString>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <unordered_set>

/**
 * @brief 64-bit FNV-1a + SplitMix64 による SFEN 既出判定集合（FIFO 上限付き）
 */
class RetrogradeVisitedSet
{
public:
    static constexpr std::size_t kDefaultCapacity = 400000;

    explicit RetrogradeVisitedSet(std::size_t maxEntries = kDefaultCapacity)
        : m_maxEntries(maxEntries)
    {
    }

    static std::uint64_t hashSfen(const QString& sfen)
    {
        std::uint64_t h = 14695981039346656037ULL;
        const QChar* data = sfen.constData();
        const qsizetype len = sfen.size();
        for (qsizetype i = 0; i < len; ++i) {
            const std::uint16_t ch = data[i].unicode();
            h ^= static_cast<std::uint8_t>(ch & 0xFFU);
            h *= 1099511628211ULL;
            if (ch > 0xFFU) {
                h ^= static_cast<std::uint8_t>(ch >> 8);
                h *= 1099511628211ULL;
            }
        }
        h ^= h >> 30;
        h *= 0xbf58476d1ce4e5b9ULL;
        h ^= h >> 27;
        h *= 0x94d049bb133111ebULL;
        return h ^ (h >> 31);
    }

    void clear()
    {
        m_hashes.clear();
        m_order.clear();
    }

    /// 初見なら記録して true を返す
    bool markVisited(const QString& sfen)
    {
        return insertHash(hashSfen(sfen));
    }

    /// 計算済みハッシュを登録する（チェックポイント復元用）。重複なら false
    bool insertHash(std::uint64_t hash)
    {
        if (!m_hashes.insert(hash).second) return false;
        m_order.push_back(hash);
        while (m_order.size() > m_maxEntries) {
            m_hashes.erase(m_order.front());
            m_order.pop_front();
        }
        return true;
    }

    const std::deque<std::uint64_t>& order() const { return m_order; }
    std::size_t size() const { return m_order.size(); }

private:
    std::size_t m_maxEntries = kDefaultCapacity;
    std::unordered_set<std::uint64_t> m_hashes;
    std::deque<std::uint64_t> m_order;
};

#endif // RETROGRADEVISITEDSET_H
