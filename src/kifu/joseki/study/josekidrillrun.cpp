/// @file josekidrillrun.cpp
/// @brief 定跡学習のドリル1回分の記録の実装

#include "josekidrillrun.h"

void JosekiDrillRun::reset(const Position& start, const QString& precedingMove)
{
    *this = JosekiDrillRun{};
    m_steps = {Step{start, precedingMove, false}};
}

bool JosekiDrillRun::playLearnerMove(const QString& move, const Position& after)
{
    const bool clean = !m_missedKeys.contains(position().positionKey());
    ++m_learnerMoves;
    if (clean) ++m_firstTryCorrect;
    m_hint = Hint{};
    m_steps.append(Step{after, move, true});
    return clean;
}

void JosekiDrillRun::playOpponentMove(const QString& move, const Position& after)
{
    m_steps.append(Step{after, move, false});
}

int JosekiDrillRun::accuracyPercent() const
{
    if (m_learnerMoves <= 0) return 100;
    return qBound(0, (m_firstTryCorrect * 100 + m_learnerMoves / 2) / m_learnerMoves, 100);
}

QList<bool> JosekiDrillRun::missedByMove() const
{
    QList<bool> missed;
    for (qsizetype i = 1; i < m_steps.size(); ++i) {
        if (m_steps.at(i).byLearner) missed.append(m_missedKeys.contains(m_steps.at(i - 1).position.positionKey()));
    }
    return missed;
}

QList<JosekiDrillRun::MissedPosition> JosekiDrillRun::missedPositions() const
{
    QList<MissedPosition> missed;
    QSet<QString> known;
    for (qsizetype i = 1; i < m_steps.size(); ++i) {
        if (!m_steps.at(i).byLearner) continue;
        const Step& asked = m_steps.at(i - 1);
        const QString key = asked.position.positionKey();
        if (!m_missedKeys.contains(key) || known.contains(key)) continue;
        known.insert(key);
        missed.append({asked.position, asked.lastMove});
    }
    return missed;
}

void JosekiDrillRun::advanceHint(const UsiMove& answer)
{
    markMissed();
    const int level = qMin(2, m_hint.level + 1);
    m_hint = Hint{level, {}, {}};
    m_hint.locations.append(answer.isDrop()
                                ? BoardLocation::stand(answer.dropPieceFor(position().sideToMove()))
                                : BoardLocation::board(answer.from));
    if (level < 2) return;
    JosekiArrowAnnotation arrow;
    arrow.from = answer.from;
    arrow.to = answer.to;
    arrow.dropPiece = answer.drop;
    arrow.style = JosekiAnnotationStyle::Point;
    m_hint.arrows.append(arrow);
}
