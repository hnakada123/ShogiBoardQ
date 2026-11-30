/// @file tsumematecache.cpp
/// @brief 手数なし正規化局面キーによる詰み判定結果の共有キャッシュの実装

#include "tsumematecache.h"

#include "tsumegeneratorlimits.h"

namespace {

QString replyToString(TsumeMateCacheEntry::Reply reply)
{
    switch (reply) {
    case TsumeMateCacheEntry::Reply::Mate: return QStringLiteral("m");
    case TsumeMateCacheEntry::Reply::NoMate: return QStringLiteral("n");
    case TsumeMateCacheEntry::Reply::Unknown: return QStringLiteral("u");
    }
    return QStringLiteral("u");
}

TsumeMateCacheEntry::Reply replyFromString(const QString& text)
{
    if (text == QLatin1String("m")) return TsumeMateCacheEntry::Reply::Mate;
    if (text == QLatin1String("n")) return TsumeMateCacheEntry::Reply::NoMate;
    return TsumeMateCacheEntry::Reply::Unknown;
}

} // namespace

std::string TsumeMateCache::normalizeKey(std::string_view sfen)
{
    while (!sfen.empty() && (sfen.front() == ' ' || sfen.front() == '\t')) sfen.remove_prefix(1);
    while (!sfen.empty() && (sfen.back() == ' ' || sfen.back() == '\t')) sfen.remove_suffix(1);

    // SFEN の先頭 3 トークン（盤面・手番・持駒）までを切り出し、第4トークン（手数）を除く
    int spaces = 0;
    bool inSpace = false;
    for (std::size_t i = 0; i < sfen.size(); ++i) {
        if (sfen[i] == ' ') {
            if (!inSpace) {
                ++spaces;
                if (spaces == 3) return std::string(sfen.substr(0, i));
                inSpace = true;
            }
        } else {
            inSpace = false;
        }
    }
    return std::string(sfen);
}

std::string TsumeMateCache::normalizeKey(const QString& sfen)
{
    return normalizeKey(sfen.toStdString());
}

const TsumeMateCache::Entry* TsumeMateCache::find(std::string_view keyOrSfen) const
{
    const std::string key = normalizeKey(keyOrSfen);
    const auto it = m_entries.find(key);
    return it != m_entries.end() ? &it->second : nullptr;
}

bool TsumeMateCache::insert(std::string_view keyOrSfen, Entry entry)
{
    if (entry.reply == Reply::Unknown) return false;
    // 詰みの手数は、調べる局面の残りの手数（目標手数まで）と照らすだけなので、その範囲の外は覚えない。
    // 途中保存の手数（2147483647 など）で、手数の和があふれない
    if (entry.reply == Reply::Mate && (entry.len < 1 || entry.len > TsumeGeneratorLimits::kMaxTargetMoves)) {
        return false;
    }
    if (entry.reply == Reply::NoMate) entry.len = 0;
    const std::string key = normalizeKey(keyOrSfen);
    if (key.empty()) return false;
    const auto existing = m_entries.find(key);
    if (existing != m_entries.end()) return true;
    while (isFull() && !m_order.empty()) {
        m_entries.erase(*m_order.front());
        m_order.pop_front();
    }
    const auto inserted = m_entries.emplace(key, entry).first;
    m_order.push_back(&inserted->first);
    return true;
}

void TsumeMateCache::importFromMap(const std::map<std::string, Entry>& entries)
{
    for (const auto& [k, v] : entries) {
        if (isFull()) break;
        insert(k, v);
    }
}

std::map<std::string, TsumeMateCache::Entry> TsumeMateCache::exportToMap() const
{
    std::map<std::string, Entry> out;
    for (const auto& [k, v] : m_entries) {
        if (v.reply != Reply::Unknown) out.emplace(k, v);
    }
    return out;
}

QJsonArray TsumeMateCache::toJson() const
{
    QJsonArray arr;
    for (const auto& [k, v] : m_entries) {
        if (v.reply == Reply::Unknown) continue;
        QJsonArray item;
        item.append(QString::fromStdString(k));
        item.append(replyToString(v.reply));
        item.append(v.len);
        arr.append(item);
    }
    return arr;
}

void TsumeMateCache::loadJson(const QJsonArray& array)
{
    for (const auto& raw : array) {
        if (isFull()) break;
        const QJsonArray arr = raw.toArray();
        if (arr.size() != 3) continue;
        const auto reply = replyFromString(arr.at(1).toString());
        if (reply == Reply::Unknown) continue;
        insert(arr.at(0).toString().toStdString(), Entry{reply, arr.at(2).toInt()});
    }
}
