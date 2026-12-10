/// @file networkengineplayer.cpp
/// @brief CSA・P2P 通信対局で共用する単一エンジン席（枠 E1）ライフサイクルアダプタの実装

#include "networkengineplayer.h"

#include "builtinengines.h"
#include "matchengineseat.h"

NetworkEnginePlayer::NetworkEnginePlayer(EngineSlots* engines, QObject* parent)
    : QObject(parent)
    , m_engines(engines)
{
}

NetworkEnginePlayer::~NetworkEnginePlayer() = default;

bool NetworkEnginePlayer::isReady() const
{
    return m_seat && m_seat->isReady();
}

bool NetworkEnginePlayer::isInitializing() const
{
    return m_seat && m_seat->isInitializing();
}

void NetworkEnginePlayer::ensureSeat()
{
    if (m_seat) return;
    m_seat = new MatchEngineSeat(m_engines, this);
    connect(m_seat, &MatchEngineSeat::initialized, this, &NetworkEnginePlayer::initialized);
    connect(m_seat, &MatchEngineSeat::moveReady, this, &NetworkEnginePlayer::moveReady);
    connect(m_seat, &MatchEngineSeat::resigned, this, &NetworkEnginePlayer::resigned);
    connect(m_seat, &MatchEngineSeat::declaredWin, this, &NetworkEnginePlayer::declaredWin);
    connect(m_seat, &MatchEngineSeat::errorOccurred, this, &NetworkEnginePlayer::errorOccurred);
}

void NetworkEnginePlayer::start(const LaunchConfig& config)
{
    ensureSeat();
    m_lastRequestedPly = -1;
    m_timeSource.setSnapshot(config.timingSnapshot);

    MatchEngineSeat::Params params;
    params.slot = 1;
    params.side = config.side;
    params.enginePath = config.enginePath;
    params.engineName = BuiltinEngines::displayName(config.engineName);
    params.profileName = config.engineName;
    params.role = config.role;
    params.timeSource = &m_timeSource;
    m_seat->start(params);
}

void NetworkEnginePlayer::requestMove(const UsiPosition& position)
{
    if (m_seat && m_seat->isReady()) m_seat->requestMove(position);
}

bool NetworkEnginePlayer::requestMoveForPly(qint64 ply, const UsiPosition& position)
{
    if (!m_seat || !m_seat->isReady() || ply == m_lastRequestedPly) return false;
    m_lastRequestedPly = ply;
    m_seat->requestMove(position);
    return true;
}

void NetworkEnginePlayer::moveNow()
{
    if (m_seat) m_seat->moveNow();
}

void NetworkEnginePlayer::cancelThinking()
{
    if (m_seat) m_seat->cancelThinking();
}

void NetworkEnginePlayer::finishMatch(const MatchGameEndInfo& info, Turn side, bool releaseSeat)
{
    if (m_seat) m_seat->finishMatch(info, side, releaseSeat);
    m_lastRequestedPly = -1;
}

void NetworkEnginePlayer::release()
{
    if (m_seat) m_seat->release();
    m_lastRequestedPly = -1;
}
