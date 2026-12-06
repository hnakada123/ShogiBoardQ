/// @file gamechannels.cpp
/// @brief ローカル対局と通信対局の窓口の組の実装

#include "gamechannels.h"

#include "appactivitystate.h"

GameChannels::GameChannels(const AppActivityState* activity, MatchCoordinator* match, CsaGameCoordinator* csaGame,
                           std::unique_ptr<GameChannel> p2pChannel)
    : m_activity(activity)
    , m_local(match ? std::make_unique<LocalGameChannel>(match) : nullptr)
    , m_csa(csaGame ? std::make_unique<CsaGameChannel>(csaGame) : nullptr)
    , m_p2p(std::move(p2pChannel))
{
}

GameChannel* GameChannels::active() const
{
    if (!m_activity) return nullptr;
    if (m_activity->is(AppActivityState::Activity::DuringCsaGame)
        || m_activity->is(AppActivityState::Activity::DuringCsaConnection))
        return m_csa.get();
    if (m_activity->is(AppActivityState::Activity::DuringGame)) return m_local.get();
    if (m_activity->is(AppActivityState::Activity::DuringP2pGame)) return m_p2p.get();
    return nullptr;
}

void GameChannels::setRecordSinkAll(MatchRecordSink* sink)
{
    if (m_local) m_local->setRecordSink(sink);
    if (m_csa) m_csa->setRecordSink(sink);
    if (m_p2p) m_p2p->setRecordSink(sink);
}

void GameChannels::abandonAll()
{
    if (m_csa) m_csa->abandon();
    if (m_local) m_local->abandon();
    if (m_p2p) m_p2p->abandon();
}

bool GameChannels::localGameHasHuman() const
{
    return m_local && m_local->hasHumanPlayer();
}

bool GameChannels::canResumeGame() const
{
    return (m_local && m_local->canResume())
        || (m_csa && m_csa->canResume())
        || (m_p2p && m_p2p->canResume());
}

bool GameChannels::p2pGameUsesEngine() const
{
    return m_p2p && m_p2p->usesEnginePlayer();
}
