/// @file usi.cpp
/// @brief GUI から使う USI エンジン1台の窓口の実装

#include "usi.h"

#include "engineprocessmanager.h"
#include "thinkinginfoformatter.h"
#include "usienginesession.h"
#include "usimessages.h"

Usi::Usi(QObject* parent)
    : QObject(parent)
    , m_session(new UsiEngineSession(this))
    , m_matchHandler(new UsiMatchHandler(m_session, this))
    , m_formatter(new ThinkingInfoFormatter(this))
{
    connect(m_session, &UsiEngineSession::ready, this, &Usi::engineInitialized);
    connect(m_session, &UsiEngineSession::errorOccurred, this, &Usi::onSessionError);

    // 思考の表に出す行と情報欄の値
    connect(m_session, &UsiEngineSession::positionChanged, m_formatter, &ThinkingInfoFormatter::setSearchPosition);
    connect(m_session, &UsiEngineSession::searchStarted, m_formatter, &ThinkingInfoFormatter::requestClearThinkingInfo);
    connect(m_session, &UsiEngineSession::infoReceived, m_formatter, &ThinkingInfoFormatter::onInfoReceived);
    connect(m_session, &UsiEngineSession::searchResultsDiscarded, m_formatter, &ThinkingInfoFormatter::discardPendingInfo);
    connect(m_session, &UsiEngineSession::checkmateReceived, m_formatter, &ThinkingInfoFormatter::presentCheckmate);
    // bestmove の直前に届いた info を、bestmove を受け取る側より先に表示の行にしておく
    connect(m_session, &UsiEngineSession::bestMoveReceived, m_formatter, &ThinkingInfoFormatter::flushInfoBuffer);

    // 対局
    connect(m_matchHandler, &UsiMatchHandler::bookMovePresented, m_formatter, &ThinkingInfoFormatter::presentBookMove);
    connect(m_matchHandler, &UsiMatchHandler::moveReady, this, &Usi::matchMoveReady);
    connect(m_matchHandler, &UsiMatchHandler::resigned, this, &Usi::resigned);
    connect(m_matchHandler, &UsiMatchHandler::declaredWin, this, &Usi::declaredWin);
    connect(m_matchHandler, &UsiMatchHandler::timedOut, this, &Usi::onMatchTimeout);
    connect(m_matchHandler, &UsiMatchHandler::errorOccurred, this, &Usi::onSessionError);
}

Usi::~Usi()
{
    m_session->quit();
}

// ============================================================
// 識別・起動・終了
// ============================================================

void Usi::setLogIdentity(const QString& engineTag, const QString& sideTag, const QString& engineName)
{
    m_engineTag = engineTag;
    m_engineName = engineName.isEmpty() ? QStringLiteral("Engine") : engineName;
    m_session->process()->setLogIdentity(engineTag, sideTag, engineName);
}

void Usi::startEngine(const QString& engineFile, const QString& engineName)
{
    // 起動の失敗は、この呼び出しから戻った後に errorOccurred で知らせる（UsiEngineSession::startAsync）
    m_matchHandler->cancelAsync();
    m_session->startAsync(engineFile, engineName);
}

bool Usi::isInitializing() const
{
    return m_session->isInitializing();
}

bool Usi::isInitialized() const
{
    return m_session->isInitialized();
}

bool Usi::isRunning() const
{
    return m_session->isRunning();
}

bool Usi::isSearching() const
{
    return m_session->isSearching();
}

bool Usi::isPondering() const
{
    return m_session->isPondering();
}

void Usi::quit(bool clearThinking)
{
    m_matchHandler->cancelAsync();
    m_session->quit();
    if (clearThinking) m_formatter->requestClearThinkingInfo();
}

void Usi::finishGame(GameOverResult result)
{
    m_matchHandler->cancelAsync();
    m_session->finishGame(result);
}

void Usi::cancelCurrentOperation()
{
    m_matchHandler->cancelAsync();
    m_session->cancelCurrentOperation();
}

void Usi::onSessionError(const QString& message)
{
    quit();
    emit errorOccurred(message);
}

void Usi::onMatchTimeout()
{
    cancelCurrentOperation();
    emit errorOccurred(tr("Timeout waiting for bestmove."));
}

// ============================================================
// 対局
// ============================================================

void Usi::setMatchTimeSource(MatchTimeSource* source)
{
    m_matchHandler->setTimeSource(source);
}

void Usi::requestMatchMove(const UsiPosition& position)
{
    m_matchHandler->requestMove(position);
}

void Usi::requestBookMove(const UsiPosition& position, const UsiMove& move, int delayMs, const QString& label)
{
    m_matchHandler->requestBookMove(position, move, delayMs, label);
}

void Usi::forgetPonder()
{
    m_matchHandler->forgetPonder();
}

void Usi::requestImmediateMove()
{
    m_matchHandler->requestImmediateMove();
}

void Usi::sendGameOverCommand(GameOverResult result)
{
    m_session->sendGameOver(result);
}

// ============================================================
// 検討・棋譜解析・詰み探索
// ============================================================

bool Usi::startConsideration(const UsiPosition& position, int byoyomiMilliSec, int multiPV)
{
    UsiSearchRequest request;
    request.position = position;
    request.go = UsiGo::infinite();
    request.stopAfterMs = qMax(0, byoyomiMilliSec);
    // 候補手の数は前の設定を残さないよう毎回送る（前の探索を止めた後、position の前に）
    request.options = {{QStringLiteral("MultiPV"), QString::number(multiPV)}};
    return m_session->search(request);
}

void Usi::stop()
{
    m_session->stop();
}

void Usi::sendSetOptionCommand(const QString& name, const QString& value)
{
    m_session->sendSetOption(name, value);
}

void Usi::sendConsoleCommand(const QString& command)
{
    m_session->sendConsoleCommand(command);
}

// ============================================================
// 読み筋の表示
// ============================================================

const EngineProcessManager* Usi::process() const
{
    return m_session->process();
}
