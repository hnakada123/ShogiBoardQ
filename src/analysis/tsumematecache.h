#ifndef TSUMEMATECACHE_H
#define TSUMEMATECACHE_H

/// @file tsumematecache.h
/// @brief 手数なし正規化局面キーによる詰み判定結果の共有キャッシュ

#include <QJsonArray>
#include <QString>

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>

/// 外部エンジンの詰み判定結果キャッシュ 1 件
struct TsumeMateCacheEntry {
    enum class Reply { Mate, NoMate, Unknown };
    Reply reply = Reply::Unknown;
    int len = 0;
};

/**
 * @brief 手数（ply）を除いた正規化 SFEN キーで詰み判定結果（Mate / NoMate）を共有保持するキャッシュ
 *
 * - Reply::Unknown は登録を拒否する（判定不能でキャッシュ上限枠を消費せず再問い合わせも阻害しない）
 * - 末尾の手数トークンを除いたキーで照合するため、異なる深さから合流した同一局面や
 *   成長フェーズと初手余詰検査・厳密証明・不要駒トリミングの間でヒットする
 * - TsumeshogiVerifier / TsumeStrictCertifier / TsumeRetrogradeGenerator 間で
 *   非所有ポインタにより直接共有でき、全件ディープコピーを発生させない
 */
class TsumeMateCache
{
public:
    using Reply = TsumeMateCacheEntry::Reply;
    using Entry = TsumeMateCacheEntry;

    explicit TsumeMateCache(std::size_t maxEntries = 0) : m_maxEntries(maxEntries) {}

    /// SFEN から末尾の手数トークン（第4トークン）を取り除いた正規化キーを返す
    static std::string normalizeKey(std::string_view sfen);
    static std::string normalizeKey(const QString& sfen);

    /// 確定済みの結果（Mate / NoMate）を引く。無ければ nullptr
    const Entry* find(std::string_view keyOrSfen) const;
    /// 確定済みの結果（Mate / NoMate）を登録する。Unknown や満杯時は false
    bool insert(std::string_view keyOrSfen, Entry entry);

    void setMaxEntries(std::size_t maxEntries) { m_maxEntries = maxEntries; }
    std::size_t maxEntries() const { return m_maxEntries; }
    std::size_t size() const { return m_entries.size(); }
    bool empty() const { return m_entries.empty(); }
    bool isFull() const { return m_maxEntries > 0 && m_entries.size() >= m_maxEntries; }
    void clear() { m_entries.clear(); }

    /// 既存の std::map キャッシュから取り込む（Unknown は無視、キーは正規化）
    void importFromMap(const std::map<std::string, Entry>& entries);
    /// 確定済みキャッシュを std::map として書き出す（互換 API 用）
    std::map<std::string, Entry> exportToMap() const;

    /// チェックポイント JSON 配列へ書き出し／読み込み
    QJsonArray toJson() const;
    void loadJson(const QJsonArray& array);

private:
    std::unordered_map<std::string, Entry> m_entries;
    std::size_t m_maxEntries = 0;
};

#endif // TSUMEMATECACHE_H
