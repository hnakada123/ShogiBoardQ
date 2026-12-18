#ifndef CACHEDONTHEFLYBOOKSOURCE_H
#define CACHEDONTHEFLYBOOKSOURCE_H

/// @file cachedontheflybooksource.h
/// @brief Mutex + LRU キャッシュ + QFile 保持を共通化するオンザフライ定跡ソース基底テンプレート

#include "boundedcache.h"
#include "josekibookio.h"
#include "josekibooksource.h"

#include <QFile>
#include <QMutex>
#include <QMutexLocker>

#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

/**
 * @brief オンザフライ読取専用定跡ソースの共通スレッドセーフ LRU キャッシュ基底
 *
 * .db / .ybb / .bin の各オンザフライ実装で共通するファイルハンドル所有・排他制御・
 * LRU キャッシュ照会を集約する。派生クラスは loadEntryLocked() のみを実装する。
 */
template <typename KeyT, typename EntryT, typename HashT = std::hash<KeyT>>
class CachedOnTheFlyBookSource : public JosekiBookSource
{
protected:
    explicit CachedOnTheFlyBookSource(std::unique_ptr<QFile> file,
                                      std::size_t cacheCapacity = JosekiBookLimits::kOnTheFlyCacheCapacity)
        : m_file(std::move(file))
        , m_cache(cacheCapacity)
    {
    }

    /// キャッシュを参照し、未登録なら排他ロック下で loadEntryLocked() を呼んでキャッシュへ格納する
    EntryT lookupCached(const KeyT &key) const
    {
        if (!m_file) return {};
        QMutexLocker locker(&m_mutex);
        if (const EntryT *cached = m_cache.find(key)) {
            return *cached;
        }
        EntryT loaded = loadEntryLocked(*m_file, key);
        m_cache.put(key, loaded);
        return loaded;
    }

    /// 排他ロック保持中にファイルから 1 局面分を読み取る（キャッシュミス時のみ呼ばれる）
    virtual EntryT loadEntryLocked(QFile &file, const KeyT &key) const = 0;

private:
    mutable QMutex m_mutex;
    mutable std::unique_ptr<QFile> m_file;
    mutable BoundedCache<KeyT, EntryT, CacheEvictionPolicy::Lru, HashT> m_cache;
};

#endif // CACHEDONTHEFLYBOOKSOURCE_H
