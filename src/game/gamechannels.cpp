/// @file gamechannels.cpp
/// @brief ローカル対局・通信対局・P2P対局の窓口の組の実装

#include "gamechannels.h"

#include "appactivitystate.h"

GameChannels::GameChannels(const AppActivityState* activity,
                           std::unique_ptr<GameChannel> localChannel,
                           std::unique_ptr<GameChannel> csaChannel,
                           std::unique_ptr<GameChannel> p2pChannel,
                           QObject* parent)
    : QObject(parent)
    , m_activity(activity)
    , m_local(std::move(localChannel))
    , m_csa(std::move(csaChannel))
    , m_p2p(std::move(p2pChannel))
{
    forwardChannelSignals(m_local.get());
    forwardChannelSignals(m_csa.get());
    forwardChannelSignals(m_p2p.get());
}

void GameChannels::forwardChannelSignals(GameChannel* channel)
{
    if (!channel) return;
    connect(channel, &GameChannel::engineMovePlayed, this, &GameChannels::engineMovePlayed);
    connect(channel, &GameChannel::matchEngineStarted, this, &GameChannels::matchEngineStarted);
    connect(channel, &GameChannel::engineStarting, this, &GameChannels::engineStarting);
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

bool GameChannels::activeHasHumanPlayer() const
{
    const GameChannel* channel = active();
    return channel && channel->hasHumanPlayer();
}

bool GameChannels::canResumeGame() const
{
    return (m_local && m_local->canResume())
        || (m_csa && m_csa->canResume())
        || (m_p2p && m_p2p->canResume());
}

bool GameChannels::activeUsesEnginePlayer() const
{
    const GameChannel* channel = active();
    return channel && channel->usesEnginePlayer();
}
