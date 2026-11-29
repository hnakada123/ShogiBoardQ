/// @file tsumematequerylink.cpp
/// @brief 逆算生成が詰将棋エンジンへ問い合わせる窓口の実装

#include "tsumematequerylink.h"

#include <QCoreApplication>

namespace {
constexpr int kOracleInitTimeoutMs = 30000;
constexpr int kProbeAfterTimeouts = 5;
constexpr int kSoftStopTimeoutMs = 1500;
constexpr int kSoftReadyTimeoutMs = 3000;
} // namespace

TsumeMateQueryLink::TsumeMateQueryLink(QObject* parent)
    : QObject(parent)
    , m_client(new TsumeMateEngineClient(this))
{
    connect(m_client, &TsumeMateEngineClient::ready, this, &TsumeMateQueryLink::ready);
    connect(m_client, &TsumeMateEngineClient::aboutToAsk, this, &TsumeMateQueryLink::aboutToAsk);
    connect(m_client, &TsumeMateEngineClient::answered, this, &TsumeMateQueryLink::answered);
    connect(m_client, &TsumeMateEngineClient::unsupported, this, &TsumeMateQueryLink::unsupported);
    connect(m_client, &TsumeMateEngineClient::shortestMateUnsupported,
            this, &TsumeMateQueryLink::onClientShortestMateUnsupported);
    connect(m_client, &TsumeMateEngineClient::timedOut, this, &TsumeMateQueryLink::timedOut);
    connect(m_client, &TsumeMateEngineClient::unresponsive, this, &TsumeMateQueryLink::unresponsive);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &TsumeMateQueryLink::onClientError);
}

TsumeMateQueryLink::~TsumeMateQueryLink()
{
    shutdown();
}

void TsumeMateQueryLink::start(const Options& options)
{
    TsumeMateEngineClient::Config config;
    config.enginePath = options.enginePath;
    config.engineName = options.engineName;
    config.initTimeoutMs = kOracleInitTimeoutMs;
    config.requireShortestMate = options.requireShortestMate;
    config.hashMb = options.hashMb;
    config.threads = options.threads;
    config.enableProbeOnRepeatedTimeouts = true;
    config.probeAfterTimeouts = kProbeAfterTimeouts;
    config.softStopTimeoutMs = kSoftStopTimeoutMs;
    config.softReadyTimeoutMs = kSoftReadyTimeoutMs;
    m_client->start(config);
}

void TsumeMateQueryLink::shutdown()
{
    m_client->shutdown();
}

void TsumeMateQueryLink::restartForRecovery(int restartCount)
{
    m_client->recoverAfterTimeout(restartCount);
}

bool TsumeMateQueryLink::isReady() const
{
    return m_client->isReady();
}

bool TsumeMateQueryLink::isAwaitingAnswer() const
{
    return m_client->isQuerying();
}

TsumeMateQueryLink::AskResult TsumeMateQueryLink::ask(const QString& sfen, int limitMs, bool strictInfinite)
{
    return m_client->ask(sfen, limitMs, strictInfinite);
}

const QString& TsumeMateQueryLink::lastQuerySfen() const
{
    return m_client->lastQuerySfen();
}

bool TsumeMateQueryLink::lastQueryWasStrict() const
{
    return m_client->lastQueryWasStrict();
}

qint64 TsumeMateQueryLink::lastQueryElapsedMs() const
{
    return m_client->lastQueryElapsedMs();
}

void TsumeMateQueryLink::resetHashIfDirty()
{
    m_client->resetHashIfDirty();
}

void TsumeMateQueryLink::onClientShortestMateUnsupported()
{
    emit errorOccurred(
        QCoreApplication::translate("TsumeMateEngine", "最短手数を確認できるKomoringHeightsを選択してください。"));
}

void TsumeMateQueryLink::onClientError(const QString& message, bool /*duringStartup*/)
{
    emit errorOccurred(message);
}
