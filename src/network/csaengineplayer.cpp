/// @file csaengineplayer.cpp
/// @brief CSA通信対局で自分の手を指すエンジンの実装

#include "csaengineplayer.h"

#include "builtinengines.h"
#include "matchending.h"
#include "matchengineseat.h"

CsaEnginePlayer::CsaEnginePlayer(EngineSlots* engines, QObject* parent)
    : QObject(parent)
    , m_seat(new MatchEngineSeat(engines, this))
{
    connect(m_seat, &MatchEngineSeat::initialized, this, &CsaEnginePlayer::initialized);
    connect(m_seat, &MatchEngineSeat::errorOccurred, this, &CsaEnginePlayer::errorOccurred);
    connect(m_seat, &MatchEngineSeat::moveReady, this, &CsaEnginePlayer::moveReady);
    connect(m_seat, &MatchEngineSeat::resigned, this, &CsaEnginePlayer::onResigned);
    connect(m_seat, &MatchEngineSeat::declaredWin, this, &CsaEnginePlayer::onDeclaredWin);
}

CsaEnginePlayer::~CsaEnginePlayer() = default;

void CsaEnginePlayer::start(const QString& enginePath, const QString& engineName, Turn side, TimingProvider timing)
{
    m_timing = std::move(timing);
    MatchEngineSeat::Params params;
    params.slot = 1;
    params.side = side;
    params.enginePath = enginePath;
    params.engineName = BuiltinEngines::displayName(engineName);
    params.profileName = engineName;
    params.role = QStringLiteral("CSA");
    params.timeSource = this;
    m_seat->start(params);
}

bool CsaEnginePlayer::isReady() const
{
    return m_seat->isReady();
}

bool CsaEnginePlayer::isInitializing() const
{
    return m_seat->isInitializing();
}

void CsaEnginePlayer::requestMove(const UsiPosition& position)
{
    m_seat->requestMove(position);
}

void CsaEnginePlayer::moveNow()
{
    m_seat->moveNow();
}

void CsaEnginePlayer::finish(const MatchGameEndInfo& endInfo, Turn mySide)
{
    m_seat->finishMatch(endInfo, mySide, /*releaseSeat=*/true);
}

void CsaEnginePlayer::release()
{
    m_seat->release();
}

MatchSearchTiming CsaEnginePlayer::snapshot(Turn side, bool pondering) const
{
    UsiGoTimeInput input = m_timing ? m_timing(pondering) : UsiGoTimeInput{};
    input.sideToMove = side;
    return MatchSearchTiming::fromInput(input);
}

void CsaEnginePlayer::onResigned(Turn /*side*/)
{
    emit resigned();
}

void CsaEnginePlayer::onDeclaredWin(Turn /*side*/)
{
    emit declaredWin();
}
