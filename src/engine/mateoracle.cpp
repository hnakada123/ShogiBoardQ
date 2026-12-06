/// @file mateoracle.cpp
/// @brief エンジンへの詰みの問い合わせの実装

#include "mateoracle.h"

#include "usienginesession.h"

#include <utility>

MateAnswer MateAnswer::fromCheckmate(const UsiCheckmate& result)
{
    if (result.stopped) return {Kind::Unknown, {}};
    switch (result.result) {
    case UsiCheckmate::Result::Mate: return {Kind::Mate, result.pv};
    case UsiCheckmate::Result::NoMate: return {Kind::NoMate, {}};
    case UsiCheckmate::Result::NotImplemented: return {Kind::Unsupported, {}};
    case UsiCheckmate::Result::Unknown: break;
    }
    return {Kind::Unknown, {}};
}

MateOracle::MateOracle(QObject* parent)
    : QObject(parent)
    , m_session(new UsiEngineSession(this))
    , m_ownsSession(true)
{
    connectSession();
}

MateOracle::MateOracle(UsiEngineSession* session, QObject* parent)
    : QObject(parent)
    , m_session(session)
{
    Q_ASSERT(session);
    connectSession();
}

MateOracle::~MateOracle()
{
    // 借りた接続は持ち主が止める（この部品が消えれば知らせは届かない）
    if (m_ownsSession) quit();
}

UsiEngineSession* MateOracle::session() const
{
    return m_session.data();
}

void MateOracle::connectSession()
{
    connect(m_session, &UsiEngineSession::ready, this, &MateOracle::onReady);
    connect(m_session, &UsiEngineSession::errorOccurred, this, &MateOracle::onError);
    connect(m_session, &UsiEngineSession::searchTimedOut, this, &MateOracle::onTimedOut);
    connect(m_session, &UsiEngineSession::recoveryFinished, this, &MateOracle::onRecovered);
    connect(m_session, &UsiEngineSession::checkmateReceived, this, &MateOracle::onCheckmate);
    connect(m_session, &UsiEngineSession::bestMoveReceived, this, &MateOracle::onBestMove);
}

void MateOracle::setInitializationTimeoutMs(int timeoutMs)
{
    if (m_session) m_session->setInitializationTimeoutMs(timeoutMs);
}

void MateOracle::setSessionOptions(const QList<QPair<QString, QString>>& options)
{
    if (m_session) m_session->setSessionOptions(options);
}

std::optional<EngineOption> MateOracle::reportedOption(const QString& name) const
{
    if (!m_session) return std::nullopt;
    return m_session->reportedOption(name);
}

void MateOracle::sendUsiNewGame()
{
    if (m_session) m_session->sendUsiNewGame();
}

void MateOracle::start(const QString& enginePath, const QString& engineName)
{
    m_asking = false;
    m_cancelDeliveryPending = false;
    m_recoveryFailurePending = false;
    if (!m_session) return;
    m_started = true;
    // 起動の失敗は、戻った後に errorOccurred で届く
    m_session->startAsync(enginePath, engineName);
}

void MateOracle::quit()
{
    m_started = false;
    m_asking = false;
    m_cancelDeliveryPending = false;
    m_recoveryFailurePending = false;
    if (m_session) m_session->quit();
}

bool MateOracle::ask(const UsiPosition& position, int limitMs, bool resetHashBefore)
{
    m_cancelDeliveryPending = false;
    if (!m_started || !m_session || !m_session->search(UsiSearchRequest::mate(position, limitMs, resetHashBefore)))
        return false;
    m_asking = true;
    return true;
}

bool MateOracle::askWithin(const UsiPosition& position, int deadlineMs, bool resetHashBefore)
{
    m_cancelDeliveryPending = false;
    if (!m_started || !m_session) return false;
    UsiSearchRequest request;
    request.position = position;
    request.go = UsiGo::mate(0);
    request.sendUsiNewGameBefore = resetHashBefore;
    request.replyTimeoutMs = qMax(1, deadlineMs);
    if (!m_session->search(request)) return false;
    m_asking = true;
    return true;
}

void MateOracle::stop()
{
    if (!m_asking || !m_session) return;
    if (m_session->isInitializing()) {
        // まだ送っていない問い合わせを取りやめる（同期再入を避けイベントループ経由で Unknown を届ける）
        m_session->cancelSearch();
        m_asking = false;
        m_cancelDeliveryPending = true;
        QMetaObject::invokeMethod(this, &MateOracle::deliverCancelledAnswer, Qt::QueuedConnection);
        return;
    }
    m_session->stop();
}

void MateOracle::recoverAfterTimeout(int stopTimeoutMs, int readyTimeoutMs, bool sendUsiNewGame)
{
    m_asking = false;
    m_cancelDeliveryPending = false;
    m_recoveryFailurePending = false;
    if (!m_started || !m_session) {
        m_recoveryFailurePending = true;
        QMetaObject::invokeMethod(this, &MateOracle::deliverRecoveryFailure, Qt::QueuedConnection);
        return;
    }
    m_session->recoverAfterTimeoutAsync(stopTimeoutMs, readyTimeoutMs, sendUsiNewGame);
}

void MateOracle::deliverCancelledAnswer()
{
    if (!std::exchange(m_cancelDeliveryPending, false)) return;
    emit answered({MateAnswer::Kind::Unknown, {}});
}

void MateOracle::deliverRecoveryFailure()
{
    if (!std::exchange(m_recoveryFailurePending, false)) return;
    emit recovered(false);
}

void MateOracle::onReady()
{
    if (!m_started) return;
    emit ready();
}

void MateOracle::onCheckmate(const UsiCheckmate& result)
{
    if (!m_asking) return;
    m_asking = false;
    emit answered(MateAnswer::fromCheckmate(result));
}

void MateOracle::onBestMove(const UsiBestMove& /*result*/)
{
    // go mate に bestmove で答えるエンジンは詰みを判定していない。待ち続けず判定できなかったことにする
    // （UsiEngineSession は bestmove で答えを待つのをやめるので、timedOut も届かない）
    if (!m_asking) return;
    m_asking = false;
    emit answered({MateAnswer::Kind::Unknown, {}});
}

void MateOracle::onTimedOut()
{
    if (!m_asking) return;
    m_asking = false;
    emit timedOut();
}

void MateOracle::onRecovered(bool ok)
{
    if (!m_started) return;
    emit recovered(ok);
}

void MateOracle::onError(const QString& message)
{
    if (!m_started) return;
    m_started = false;
    m_asking = false;
    m_cancelDeliveryPending = false;
    m_recoveryFailurePending = false;
    emit errorOccurred(message);
}
