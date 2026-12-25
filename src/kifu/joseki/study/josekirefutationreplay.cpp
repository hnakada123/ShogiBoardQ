/// @file josekirefutationreplay.cpp
/// @brief 定跡学習の反撃手順の再生の実装

#include "josekirefutationreplay.h"

#include "enginemovevalidator.h"
#include "shogiposition.h"

void JosekiRefutationReplay::setLine(const QString& startSfen, const QStringList& moves, Origin origin)
{
    clear();
    const auto start = Position::fromSfen(startSfen);
    if (!start) return;
    const QList<Position> positions = EngineMoveValidator::legalPositions(*start, moves);
    if (positions.size() < 2) return;
    for (const Position& position : positions) m_sfens.append(position.toSfen());
    m_moves = moves.mid(0, positions.size() - 1);
    m_origin = origin;
}

void JosekiRefutationReplay::clear()
{
    *this = JosekiRefutationReplay();
}

bool JosekiRefutationReplay::start()
{
    if (!hasLine()) return false;
    m_active = true;
    m_ply = 1;
    return true;
}

bool JosekiRefutationReplay::goBack()
{
    if (!canGoBack()) return false;
    --m_ply;
    return true;
}

bool JosekiRefutationReplay::goForward()
{
    if (!canGoForward()) return false;
    ++m_ply;
    return true;
}
