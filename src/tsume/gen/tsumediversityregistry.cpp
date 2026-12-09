/// @file tsumediversityregistry.cpp
/// @brief 既出局面・類似作フィルタレジストリの実装

#include "tsumediversityregistry.h"

#include "tsumelineio.h"
#include "tsumelinemetrics.h"
#include "tsumeretrogradeops.h"

void TsumeDiversityRegistry::clear()
{
    m_seenSfens.clear();
    m_diversityKeys.clear();
}

void TsumeDiversityRegistry::markSfen(const QString& sfen)
{
    if (!sfen.isEmpty()) m_seenSfens.insert(sfen);
}

bool TsumeDiversityRegistry::isSimilar(const QString& sfen, const QStringList& pv, bool enabled) const
{
    if (!enabled || sfen.isEmpty() || pv.isEmpty()) return false;
    for (const QString& key : TsumeLineMetrics::diversityKeys(sfen, pv)) {
        if (m_diversityKeys.contains(key)) return true;
    }
    return false;
}

void TsumeDiversityRegistry::registerAccepted(const QString& sfen, const QStringList& pv, bool trackSimilarity)
{
    if (sfen.isEmpty()) return;
    m_seenSfens.insert(sfen);
    if (!trackSimilarity || pv.isEmpty()) return;
    for (const QString& key : TsumeLineMetrics::diversityKeys(sfen, pv)) {
        m_diversityKeys.insert(key);
    }
}

QString TsumeDiversityRegistry::registerLine(const QString& rawLine, bool addRemainingToDefenderHand,
                                             bool trackSimilarity, QStringList* pvOut)
{
    if (pvOut) pvOut->clear();
    const auto parsed = TsumeLineIo::parseSfenMovesLine(rawLine);
    if (!parsed) return {};
    const QString norm = TsumeRetrogradeOps::normalizeProblemSfen(parsed->sfen, addRemainingToDefenderHand);
    if (norm.isEmpty()) return {};
    m_seenSfens.insert(norm);
    if (parsed->hasMoves && !parsed->pv.isEmpty()) {
        if (pvOut) *pvOut = parsed->pv;
        if (trackSimilarity) {
            for (const QString& key : TsumeLineMetrics::diversityKeys(norm, parsed->pv)) {
                m_diversityKeys.insert(key);
            }
        }
    }
    return norm;
}
