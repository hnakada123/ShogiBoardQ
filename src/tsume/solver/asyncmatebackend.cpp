/// @file asyncmatebackend.cpp
/// @brief 詰将棋探索の非同期バックエンド抽象と共通ドライバの実装

#include "asyncmatebackend.h"

#include "tsumemateengineclient.h"

MateEngineClientBackend::MateEngineClientBackend(TsumeMateEngineClient* client, bool forceStrictInfinite,
                                                 QObject* parent)
    : IAsyncMateBackend(parent)
    , m_client(client)
    , m_forceStrictInfinite(forceStrictInfinite)
{
    Q_ASSERT(m_client);
    connect(m_client, &TsumeMateEngineClient::answered, this, &MateEngineClientBackend::onClientAnswered);
    connect(m_client, &TsumeMateEngineClient::unsupported, this, &MateEngineClientBackend::onClientUnsupported);
    connect(m_client, &TsumeMateEngineClient::timedOut, this, &MateEngineClientBackend::onClientTimedOut);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &MateEngineClientBackend::onClientError);
}

bool MateEngineClientBackend::ask(const MateQuery& query)
{
    const bool strictInfinite = m_forceStrictInfinite || query.strictInfinite;
    return m_client->ask(query.sfen, query.limitMs, strictInfinite, query.resetHashBefore, query.maxPlies)
        == TsumeMateEngineClient::AskResult::Sent;
}

void MateEngineClientBackend::abortQuery()
{
    if (m_client && m_client->isQuerying()) m_client->softAbortQuery();
}

void MateEngineClientBackend::onClientAnswered(const MateAnswer& answer, qint64 elapsedMs)
{
    emit answered(answer, elapsedMs);
}

void MateEngineClientBackend::onClientUnsupported()
{
    emit unsupported();
}

void MateEngineClientBackend::onClientTimedOut()
{
    emit timedOut();
}

void MateEngineClientBackend::onClientError(const QString& message, bool /*duringStartup*/)
{
    emit errorOccurred(message);
}

AsyncMateQueryDriver::AsyncMateQueryDriver(IAsyncMateBackend* backend, QObject* parent, TimeoutPolicy timeoutPolicy)
    : QObject(parent)
    , m_backend(backend)
    , m_timeoutPolicy(timeoutPolicy)
{
    Q_ASSERT(m_backend);
    m_stepTimer.setSingleShot(true);
    connect(&m_stepTimer, &QTimer::timeout, this, &AsyncMateQueryDriver::step);
    connect(m_backend, &IAsyncMateBackend::answered, this, &AsyncMateQueryDriver::onAnswered);
    connect(m_backend, &IAsyncMateBackend::unsupported, this, &AsyncMateQueryDriver::onUnsupported);
    connect(m_backend, &IAsyncMateBackend::timedOut, this, &AsyncMateQueryDriver::onTimedOut);
    connect(m_backend, &IAsyncMateBackend::errorOccurred, this, &AsyncMateQueryDriver::onError);
}

void AsyncMateQueryDriver::run(MateQuerySource* source)
{
    if (m_source || m_awaiting) cancel();
    m_source = source;
    m_awaiting = false;
    m_paused = false;
    m_stepTimer.start(0);
}

void AsyncMateQueryDriver::pause()
{
    m_paused = true;
    m_stepTimer.stop();
}

void AsyncMateQueryDriver::resume()
{
    if (!m_paused) return;
    m_paused = false;
    if (m_source && !m_awaiting && !m_stepTimer.isActive()) {
        m_stepTimer.start(0);
    }
}

void AsyncMateQueryDriver::cancel()
{
    m_source = nullptr;
    m_paused = false;
    m_stepTimer.stop();
    if (m_awaiting) {
        m_awaiting = false;
        m_backend->abortQuery();
    }
}

void AsyncMateQueryDriver::step()
{
    if (!m_source || m_awaiting || m_paused) return;
    const std::optional<MateQuery> query = m_source->nextQuery();
    if (m_source->isDone()) {
        m_source = nullptr;
        m_paused = false;
        emit finished();
        return;
    }
    if (!query) {
        m_stepTimer.start(0);
        return;
    }
    m_awaiting = true;
    m_queryTimer.start();
    emit queryStarted(*query);
    if (!m_source || !m_awaiting) return;
    if (!m_backend->ask(*query)) {
        onAnswered(MateAnswer{MateAnswer::Kind::Unknown, {}}, 0);
    }
}

void AsyncMateQueryDriver::onAnswered(const MateAnswer& answer, qint64 elapsedMs)
{
    if (!m_source || !m_awaiting) return;
    m_awaiting = false;
    if (answer.kind == MateAnswer::Kind::Unsupported) {
        m_source = nullptr;
        m_paused = false;
        emit unsupported();
        return;
    }
    const qint64 elapsed = elapsedMs > 0 ? elapsedMs : m_queryTimer.elapsed();
    m_source->submit(answer, elapsed);
    if (m_source && !m_paused) {
        m_stepTimer.start(0);
    }
}

void AsyncMateQueryDriver::onUnsupported()
{
    if (!m_source && !m_awaiting) return;
    m_source = nullptr;
    m_awaiting = false;
    m_paused = false;
    m_stepTimer.stop();
    emit unsupported();
}

void AsyncMateQueryDriver::onTimedOut()
{
    if (!m_source || !m_awaiting) return;
    m_awaiting = false;
    if (m_timeoutPolicy == TimeoutPolicy::Abort) {
        m_source = nullptr;
        m_paused = false;
        m_stepTimer.stop();
        emit timedOut();
        return;
    }
    if (m_timeoutPolicy == TimeoutPolicy::PauseForRecovery) {
        m_paused = true;
        m_stepTimer.stop();
        m_source->submit(MateAnswer{MateAnswer::Kind::Unknown, {}}, m_queryTimer.elapsed());
        if (m_source && m_source->isDone()) {
            m_source = nullptr;
            m_paused = false;
            emit finished();
        }
        emit timedOut();
        return;
    }
    m_source->submit(MateAnswer{MateAnswer::Kind::Unknown, {}}, m_queryTimer.elapsed());
    if (m_source && !m_paused) {
        m_stepTimer.start(0);
    }
}

void AsyncMateQueryDriver::onError(const QString& /*message*/)
{
    if (!m_source && !m_awaiting) return;
    m_source = nullptr;
    m_awaiting = false;
    m_paused = false;
    m_stepTimer.stop();
}
