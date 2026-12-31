/// @file josekiguidedline.cpp
/// @brief 定跡学習の解説モードでたどっている手順の実装

#include "josekiguidedline.h"

void JosekiGuidedLine::reset(const Position& start, const QStringList& mainMoves, const QList<Position>& mainPositions)
{
    m_mainPositions = mainPositions.isEmpty() ? QList<Position>{start} : mainPositions;
    m_mainMoves = mainMoves.mid(0, mainLength());
    useMainLine();
    m_ply = 0;
    m_detour.reset();
    m_arrivedAtMainEnd = false;
}

void JosekiGuidedLine::useMainLine()
{
    m_branchPly = -1;
    m_moves = m_mainMoves;
    m_positions = m_mainPositions;
}

QString JosekiGuidedLine::lastMove() const
{
    if (m_detour) return m_detour->move;
    return m_ply > 0 ? m_moves.value(m_ply - 1) : QString();
}

bool JosekiGuidedLine::seek(int ply)
{
    const int target = qBound(0, ply, length());
    m_detour.reset();
    const bool leavesBranch = target <= m_branchPly;
    if (leavesBranch) useMainLine();
    m_ply = target;
    return leavesBranch;
}

void JosekiGuidedLine::enterBranch(const QStringList& moves, const QList<Position>& positions)
{
    if (!isInBranch()) m_branchPly = m_ply;
    m_moves = moves;
    m_positions = positions;
}

bool JosekiGuidedLine::takeFirstArrivalAtMainEnd()
{
    if (m_arrivedAtMainEnd || isInBranch() || m_ply != mainLength()) return false;
    m_arrivedAtMainEnd = true;
    return true;
}
