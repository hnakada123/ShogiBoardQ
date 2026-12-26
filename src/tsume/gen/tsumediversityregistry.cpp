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

bool TsumeDiversityRegistry::isSimilar(const QString& sfen, const QStringList& pv, bool enabled) const
{
    if (!enabled || sfen.isEmpty() || pv.isEmpty()) return false;
    const QStringList keys = TsumeLineMetrics::diversityKeys(sfen, pv);
    for (const QString& key : keys) {
        if (m_diversityKeys.contains(key)) return true;
    }
    return false;
}

void TsumeDiversityRegistry::registerAccepted(const QString& sfen, const QStringList& pv, bool trackSimilarity)
{
    if (sfen.isEmpty()) return;
    m_seenSfens.insert(sfen);
    if (!trackSimilarity || pv.isEmpty()) return;
    const QStringList keys = TsumeLineMetrics::diversityKeys(sfen, pv);
    for (const QString& key : keys) {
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
            const QStringList keys = TsumeLineMetrics::diversityKeys(norm, parsed->pv);
            for (const QString& key : keys) {
                m_diversityKeys.insert(key);
            }
        }
    }
    return norm;
}
