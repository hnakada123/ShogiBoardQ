/// @file csagamechannel.cpp
/// @brief 通信対局の窓口の実装

#include "csagamechannel.h"

#include "csagamecoordinator.h"

CsaGameChannel::CsaGameChannel(CsaGameCoordinator* coordinator)
    : m_coordinator(coordinator)
{
    Q_ASSERT(m_coordinator);
    connect(m_coordinator, &CsaGameCoordinator::engineMovePlayed, this, &GameChannel::engineMovePlayed);
    connect(m_coordinator, &CsaGameCoordinator::matchEngineStarted, this, &GameChannel::matchEngineStarted);
    connect(m_coordinator, &CsaGameCoordinator::engineStarting, this, &GameChannel::engineStarting);
}

GameChannel::MoveResult CsaGameChannel::playMove(const UsiMove& move)
{
    return m_coordinator->sendHumanMove(move) ? MoveResult::Sent : MoveResult::Rejected;
}

void CsaGameChannel::resign()
{
    m_coordinator->onResign();
}

void CsaGameChannel::breakOff()
{
    // 対局中はサーバーに中断を求め、局と局の間（次の対局を待つ間）は通信対局をやめる（ログアウト）
    if (m_coordinator->gameState() == CsaGameCoordinator::GameState::InGame) m_coordinator->requestChudan();
    else m_coordinator->stopGame();
}

void CsaGameChannel::moveNow()
{
    m_coordinator->forceImmediateMove();
}

bool CsaGameChannel::isInProgress() const
{
    return m_coordinator->gameState() == CsaGameCoordinator::GameState::InGame;
}

bool CsaGameChannel::isHumanToMove() const
{
    return isInProgress() && m_coordinator->isHumanPlayer() && m_coordinator->isMyTurn();
}

bool CsaGameChannel::canResign() const
{
    return m_coordinator->isMyTurn();
}

Turn CsaGameChannel::sideToMove() const
{
    return m_coordinator->progress().sideToMove();
}

std::optional<NyugyokuJudgement::Result> CsaGameChannel::declareNyugyoku()
{
    m_coordinator->declareWin();
    return std::nullopt;
}

void CsaGameChannel::setRecordSink(MatchRecordSink* sink)
{
    m_coordinator->setRecordSink(sink);
}

void CsaGameChannel::abandon()
{
    m_coordinator->stopGame();
}

bool CsaGameChannel::hasHumanPlayer() const
{
    return m_coordinator->isHumanPlayer();
}

bool CsaGameChannel::usesEnginePlayer() const
{
    return !m_coordinator->isHumanPlayer();
}
