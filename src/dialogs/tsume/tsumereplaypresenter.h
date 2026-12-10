#ifndef TSUMEREPLAYPRESENTER_H
#define TSUMEREPLAYPRESENTER_H

/// @file tsumereplaypresenter.h
/// @brief 詰将棋対局の手順再生表示・案内文・変化付き棋譜生成を lineRevision 単位でメモ化するプレゼンタ

#include "pvmovestrip.h"
#include "tsumekifuexport.h"
#include "tsumelinereplay.h"

#include <QString>
#include <QStringList>

/**
 * @brief 手順帯の語・見出し・案内文・終端持ち駒比較・棋譜エクスポートを受け持つ純粋 C++ プレゼンタ
 *
 * 表示中の手順（lineRevision）と元手順（baseMoves）を単位に PvText::play や終端持ち駒をキャッシュし、
 * updateState() のたびに再計算されるのを防ぐ。
 */
class TsumeReplayPresenter
{
public:
    struct LineUpdate {
        bool changed = false;
        QStringList labels;
        PvMoveStrip::Heading heading;
        QString ending;
    };

    void reset();

    /// lineRevision が変わったときだけ PvText を再構築して返す
    LineUpdate syncLine(const QString& problemSfen, const TsumeLineReplay& replay);
    const QStringList& lineLabels() const { return m_lineLabels; }

    QString replayHeading(const TsumeLineReplay& replay) const;
    QString replayGuide(const QString& problemSfen, bool attackerIsBlack, const TsumeLineReplay& replay);
    QString copyLineText(const QString& problemSfen, const TsumeLineReplay& replay) const;
    TsumeKifuExport::Record buildExaminedRecord(const QString& problemSfen, int number, int totalPlies,
                                                bool attackerIsBlack, const TsumeLineReplay& replay) const;

private:
    static QString attackerHand(const QString& mateSfen, bool attackerIsBlack);
    void ensureBaseCache(const QString& problemSfen, const QStringList& baseMoves, bool attackerIsBlack);

    int m_lineRevision = -1;
    QStringList m_lineLabels;

    // 同一元手順に対するキャッシュ（replayGuide の毎回 PvText::play / SfenValidator 再生を防ぐ）
    QString m_cachedBaseProblem;
    QStringList m_cachedBaseMoves;
    bool m_cachedBaseAttackerIsBlack = true;
    QStringList m_cachedBaseMoveLabels;
    QString m_cachedBaseTerminalHand;

    // 同一変化終端に対する持ち駒キャッシュ
    int m_cachedVarHandRev = -1;
    QString m_cachedVarTerminalHand;
};

#endif // TSUMEREPLAYPRESENTER_H
