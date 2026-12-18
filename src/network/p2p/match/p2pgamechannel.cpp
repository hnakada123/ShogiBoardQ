/// @file p2pgamechannel.cpp
/// @brief P2P対局の窓口の実装

#include "p2pgamechannel.h"

#include "p2pgamecoordinator.h"

P2pGameChannel::P2pGameChannel(P2pGameCoordinator* coordinator)
    : m_coordinator(coordinator)
{
    Q_ASSERT(m_coordinator);
    connect(m_coordinator, &P2pGameCoordinator::engineMovePlayed, this, &GameChannel::engineMovePlayed);
    connect(m_coordinator, &P2pGameCoordinator::matchEngineStarted, this, &GameChannel::matchEngineStarted);
    connect(m_coordinator, &P2pGameCoordinator::engineStarting, this, &GameChannel::engineStarting);
}

GameChannel::MoveResult P2pGameChannel::playMove(const UsiMove& move)
{
    return m_coordinator->playMove(move);
}

void P2pGameChannel::resign()
{
    m_coordinator->resign();
}

void P2pGameChannel::breakOff()
{
    m_coordinator->offerAbort();
}

void P2pGameChannel::moveNow()
{
    m_coordinator->forceImmediateMove();
}

bool P2pGameChannel::isInProgress() const
{
    return m_coordinator->isInProgress();
}

bool P2pGameChannel::isHumanToMove() const
{
    return m_coordinator->isHumanToMove();
}

bool P2pGameChannel::canResign() const
{
    return m_coordinator->canResign();
}

Turn P2pGameChannel::sideToMove() const
{
    return m_coordinator->sideToMove();
}

void P2pGameChannel::setRecordSink(MatchRecordSink* sink)
{
    m_coordinator->setRecordSink(sink);
}

void P2pGameChannel::abandon()
{
    if (m_coordinator) m_coordinator->leaveGame();
}

bool P2pGameChannel::hasHumanPlayer() const
{
    return !m_coordinator->playsWithEngine();
}

bool P2pGameChannel::usesEnginePlayer() const
{
    return m_coordinator->playsWithEngine();
}
