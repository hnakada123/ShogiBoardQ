#ifndef JOSEKIDRILLRUN_H
#define JOSEKIDRILLRUN_H

/// @file josekidrillrun.h
/// @brief 定跡学習のドリル1回分（指した手・成績・ヒント）の値

#include "boardlocation.h"
#include "josekicoursetypes.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QList>
#include <QSet>
#include <QString>

/**
 * @brief 開始局面から完成まで、ドリルを1回通す間の記録
 *
 * 手が正解かどうかは JosekiStudySession が教材から決め、ここには結果だけを入れる。
 */
class JosekiDrillRun
{
public:
    /// 間違えた（ヒントを使った）局面
    struct MissedPosition {
        Position position;
        QString precedingMoveUsi;
    };
    struct Hint {
        int level = 0;   ///< 0 = なし、1 = 動かす駒、2 = 矢印
        QList<BoardLocation> locations;
        QList<JosekiArrowAnnotation> arrows;
    };

    /// 開始局面から始める（precedingMove は開始局面に至った手。なければ空）
    void reset(const Position& start, const QString& precedingMove);

    const Position& position() const { return m_steps.last().position; }
    QString lastMove() const { return m_steps.last().lastMove; }
    int ply() const { return static_cast<int>(m_steps.size()) - 1; }
    bool lastMoveByLearner() const { return m_steps.last().byLearner; }
    bool isCompleted() const { return m_completed; }
    void complete() { m_completed = true; }

    /// 自分の正解の手を指す（ヒントは消す）。間違えずヒントも見ずに指せたら true
    bool playLearnerMove(const QString& move, const Position& after);
    void playOpponentMove(const QString& move, const Position& after);
    /// 今の局面で間違えた（この局面は、後で正解しても一度で正解したことにしない）
    void markMissed() { m_missedKeys.insert(position().positionKey()); }

    /// 一度で正解した手の割合（自分の手がまだなければ 100）
    int accuracyPercent() const;
    /// 自分が指した手ごとに、間違えるかヒントを使ってから正解したか（指した順）
    QList<bool> missedByMove() const;
    /// 間違えるかヒントを使ってから正解した局面（指した順。同じ局面は1つ）
    QList<MissedPosition> missedPositions() const;

    const Hint& hint() const { return m_hint; }
    /// 正解の手 answer のヒントを1段階進める（1: 動かす駒、2: 矢印も）。ヒントを見た局面は間違えたのと同じに数える
    void advanceHint(const UsiMove& answer);

private:
    struct Step {
        Position position;
        QString lastMove;
        bool byLearner = false;
    };

    QList<Step> m_steps{Step{Position::hirate(), {}, false}};
    QSet<QString> m_missedKeys;   ///< 間違えるかヒントを使った局面のキー
    int m_learnerMoves = 0;
    int m_firstTryCorrect = 0;
    bool m_completed = false;
    Hint m_hint;
};

#endif // JOSEKIDRILLRUN_H
