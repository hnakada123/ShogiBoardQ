#ifndef BOUNDEDCACHE_H
#define BOUNDEDCACHE_H

/// @file boundedcache.h
/// @brief 上限付き汎用キャッシュ（FIFO / LRU・Qt 非依存ヘッダオンリー）

#include <cstddef>
#include <functional>
#include <list>
#include <unordered_map>
#include <utility>

enum class CacheEvictionPolicy {
    Fifo, ///< 登録の古い順に破棄（参照による順序更新なし）
    Lru,  ///< 最も長く参照・更新されていない項目から破棄
};

/**
 * @brief キーの重複保持を避けつつ O(1) で参照・更新・破棄を行う上限付きキャッシュ
 *
 * - maxEntries == 0 は上限なし（無制限）を表す。
 * - std::unordered_map のノード安定性を利用し、順序リストにはキーへのポインタのみを保持する。
 * - ポインタ参照を維持するためコピー禁止・ムーブ許可。
 */
template <typename K, typename V, CacheEvictionPolicy Policy = CacheEvictionPolicy::Lru, typename Hash = std::hash<K>>
class BoundedCache
{
public:
    explicit BoundedCache(std::size_t maxEntries = 0)
        : m_maxEntries(maxEntries)
    {
    }

    BoundedCache(const BoundedCache&) = delete;
    BoundedCache& operator=(const BoundedCache&) = delete;
    BoundedCache(BoundedCache&&) noexcept = default;
    BoundedCache& operator=(BoundedCache&&) noexcept = default;

    /// キーを検索する。見つからなければ nullptr。LRU の場合は参照順を最新へ更新する。
    V* find(const K& key)
    {
        const auto it = m_entries.find(key);
        if (it == m_entries.end()) return nullptr;
        touch(it->second);
        return &it->second.value;
    }

    const V* find(const K& key) const
    {
        const auto it = m_entries.find(key);
        if (it == m_entries.end()) return nullptr;
        touch(it->second);
        return &it->second.value;
    }

    /// キーが存在すれば値を上書きし、無ければ上限超過分を破棄して新規登録する。
    V& put(const K& key, V value)
    {
        const auto it = m_entries.find(key);
        if (it != m_entries.end()) {
            it->second.value = std::move(value);
            touch(it->second);
            return it->second.value;
        }
        evictIfNeeded();
        auto [inserted, ok] = m_entries.emplace(key, Entry{std::move(value), {}});
        (void)ok;
        m_order.push_back(&inserted->first);
        inserted->second.orderIt = std::prev(m_order.end());
        return inserted->second.value;
    }

    /// キーが未登録のときだけ登録する（既存なら値を変えず false を返す）。
    bool insertIfAbsent(const K& key, V value)
    {
        if (m_entries.find(key) != m_entries.end()) return false;
        evictIfNeeded();
        auto [inserted, ok] = m_entries.emplace(key, Entry{std::move(value), {}});
        (void)ok;
        m_order.push_back(&inserted->first);
        inserted->second.orderIt = std::prev(m_order.end());
        return true;
    }

    /// キーが存在すれば参照を返し、無ければ factory() で生成して登録する。
    template <typename Factory>
    V& getOrEmplace(const K& key, Factory&& factory)
    {
        if (V* existing = find(key)) return *existing;
        return put(key, factory());
    }

    void setMaxEntries(std::size_t maxEntries)
    {
        m_maxEntries = maxEntries;
        if (m_maxEntries > 0) {
            while (m_entries.size() > m_maxEntries && !m_order.empty()) {
                m_entries.erase(*m_order.front());
                m_order.pop_front();
            }
        }
    }

    std::size_t maxEntries() const { return m_maxEntries; }
    std::size_t size() const { return m_entries.size(); }
    bool empty() const { return m_entries.empty(); }
    bool isFull() const { return m_maxEntries > 0 && m_entries.size() >= m_maxEntries; }

    void clear()
    {
        m_entries.clear();
        m_order.clear();
    }

    /// 登録済みの全 (key, value) を走査する（順序は不定）。
    template <typename Fn>
    void forEach(Fn&& fn) const
    {
        for (const auto& [k, entry] : m_entries) {
            fn(k, entry.value);
        }
    }

private:
    struct Entry {
        V value;
        typename std::list<const K*>::iterator orderIt;
    };

    void touch(const Entry& entry) const
    {
        if constexpr (Policy == CacheEvictionPolicy::Lru) {
            m_order.splice(m_order.end(), m_order, entry.orderIt);
        } else {
            (void)entry;
        }
    }

    void evictIfNeeded()
    {
        if (m_maxEntries == 0) return;
        while (m_entries.size() >= m_maxEntries && !m_order.empty()) {
            m_entries.erase(*m_order.front());
            m_order.pop_front();
        }
    }

    std::unordered_map<K, Entry, Hash> m_entries;
    mutable std::list<const K*> m_order;
    std::size_t m_maxEntries = 0;
};

#endif // BOUNDEDCACHE_H
