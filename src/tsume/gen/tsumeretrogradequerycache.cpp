/// @file tsumeretrogradequerycache.cpp
/// @brief 逆算生成器の 2 層探索キャッシュと余詰免疫フィルタの統合管理の実装

#include "tsumeretrogradequerycache.h"

#include "tsumepositionops.h"

#include <QJsonArray>

namespace {

constexpr int kMaxExportedEpitopes = 512;

} // namespace

TsumeRetrogradeQueryCache::TsumeRetrogradeQueryCache(std::size_t fastCapacity, std::size_t strictCapacity)
    : m_fastCache(fastCapacity)
    , m_strictCache(strictCapacity)
{
}

void TsumeRetrogradeQueryCache::clear()
{
    m_fastCache.clear();
    m_strictCache.clear();
    m_immuneLib.clear();
    m_immuneSkipped = 0;
}

const MateAnswer* TsumeRetrogradeQueryCache::findFast(const QString& sfen) const
{
    return m_fastCache.find(TsumeMateCache::normalizeKey(sfen));
}

void TsumeRetrogradeQueryCache::recordLocalSolved(const QString& sfen, const MateAnswer& answer)
{
    m_fastCache.put(TsumeMateCache::normalizeKey(sfen), answer);
}

void TsumeRetrogradeQueryCache::recordOracleAnswer(const QString& sfen, const MateAnswer& answer, bool wasStrict)
{
    if (answer.kind != MateAnswer::Kind::Mate && answer.kind != MateAnswer::Kind::NoMate) {
        return;
    }
    const std::string key = TsumeMateCache::normalizeKey(sfen);
    const bool mate = answer.kind == MateAnswer::Kind::Mate;
    if (wasStrict && (!mate || TsumePositionOps::validateMateLine(sfen, answer.pv).valid)) {
        const auto reply = mate ? TsumeMateCache::Reply::Mate : TsumeMateCache::Reply::NoMate;
        m_strictCache.insert(key, TsumeMateCache::Entry{reply, static_cast<int>(answer.pv.size())});
    }
    m_fastCache.put(key, answer);
}

bool TsumeRetrogradeQueryCache::addImmuneEpitope(const QString& token)
{
    return m_immuneLib.addSerialized(token);
}

bool TsumeRetrogradeQueryCache::matchesImmuneLine(const QString& sfen, const QStringList& pv,
                                                  bool allowFinalMoveAlternatives)
{
    if (!m_immuneLib.matchesLine(sfen, pv, allowFinalMoveAlternatives)) return false;
    ++m_immuneSkipped;
    return true;
}

QString TsumeRetrogradeQueryCache::learnImmuneFromLine(const QString& sfen, const QStringList& path,
                                                       const QString& mainMove, const QString& cookMove)
{
    return m_immuneLib.learnFromLine(sfen, path, mainMove, cookMove);
}

void TsumeRetrogradeQueryCache::writeCheckpoint(QJsonObject& root) const
{
    root[QStringLiteral("strict_cache")] = m_strictCache.toJson();
    if (!m_immuneLib.isEmpty()) {
        root[QStringLiteral("immune_epitopes")] = QJsonArray::fromStringList(m_immuneLib.exportSerialized(kMaxExportedEpitopes));
    }
}

void TsumeRetrogradeQueryCache::readCheckpoint(const QJsonObject& root)
{
    m_strictCache.loadJson(root.value(QStringLiteral("strict_cache")).toArray());
    const QJsonArray epitopes = root.value(QStringLiteral("immune_epitopes")).toArray();
    for (const auto& ep : epitopes) {
        m_immuneLib.addSerialized(ep.toString());
    }
}
