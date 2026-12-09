#ifndef TSUMEDIVERSITYREGISTRY_H
#define TSUMEDIVERSITYREGISTRY_H

/// @file tsumediversityregistry.h
/// @brief 既出局面（SFEN）および類似作（構造多様性キー）の一元登録・照合レジストリ

#include <QSet>
#include <QString>
#include <QStringList>

/**
 * @brief TsumeRetrogradeBeam と TsumeSpliceRunner で共有する既出・類似作フィルタ
 *
 * 正規化済み SFEN の既出集合と、TsumeLineMetrics::diversityKeys() に基づく類似作キー集合を
 * 単一の責務として管理する。
 */
class TsumeDiversityRegistry
{
public:
    void clear();

    bool containsSfen(const QString& sfen) const { return m_seenSfens.contains(sfen); }
    void markSfen(const QString& sfen);

    /// ExonIndex::splice* へ外部既出集合として渡すための参照
    QSet<QString>& seenSfens() { return m_seenSfens; }
    const QSet<QString>& seenSfens() const { return m_seenSfens; }
    const QSet<QString>& diversityKeys() const { return m_diversityKeys; }

    /// 既登録の類似作キーと重複していれば true（enabled==false や pv 空なら false）
    bool isSimilar(const QString& sfen, const QStringList& pv, bool enabled = true) const;

    /// 採択・既出局面と（任意で）その類似作キーを登録する
    void registerAccepted(const QString& sfen, const QStringList& pv, bool trackSimilarity = true);

    /// "SFEN" または "SFEN moves PV" の 1 行を正規化して登録し、正規化済み SFEN を返す
    QString registerLine(const QString& rawLine, bool addRemainingToDefenderHand,
                         bool trackSimilarity, QStringList* pvOut = nullptr);

private:
    QSet<QString> m_seenSfens;
    QSet<QString> m_diversityKeys;
};

#endif // TSUMEDIVERSITYREGISTRY_H
