/// @file tsumeverificationrunner.cpp
/// @brief 余詰検査実行器の実装

#include "tsumeverificationrunner.h"

#include "asyncmatebackend.h"
#include "tsumemateengineclient.h"
#include "tsumeverificationjob.h"

TsumeVerificationRunner::TsumeVerificationRunner(QObject* parent)
    : QObject(parent)
    , m_client(new TsumeMateEngineClient(this))
    , m_backend(new MateEngineClientBackend(m_client, false, this))
    , m_driver(new AsyncMateQueryDriver(m_backend, this))
{
    connect(m_client, &TsumeMateEngineClient::ready, this, &TsumeVerificationRunner::onReady);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &TsumeVerificationRunner::onEngineError);
    connect(m_client, &TsumeMateEngineClient::timedOut, this, &TsumeVerificationRunner::onNoResponse);
    connect(m_driver, &AsyncMateQueryDriver::finished, this, &TsumeVerificationRunner::onFinished);
    connect(m_driver, &AsyncMateQueryDriver::unsupported, this, &TsumeVerificationRunner::onUnsupported);
}

TsumeVerificationRunner::~TsumeVerificationRunner() = default;

QString TsumeVerificationRunner::statusName(TsumeshogiVerifier::Status status)
{
    switch (status) {
    case TsumeshogiVerifier::Status::Running: return QStringLiteral("running");
    case TsumeshogiVerifier::Status::Unique: return QStringLiteral("unique");
    case TsumeshogiVerifier::Status::Multiple: return QStringLiteral("multiple");
    case TsumeshogiVerifier::Status::NoMate: return QStringLiteral("nomate");
    case TsumeshogiVerifier::Status::WrongLength: return QStringLiteral("wrong_length");
    case TsumeshogiVerifier::Status::Unknown: return QStringLiteral("unknown");
    case TsumeshogiVerifier::Status::Invalid: return QStringLiteral("invalid");
    case TsumeshogiVerifier::Status::Surplus: return QStringLiteral("surplus");
    }
    return QStringLiteral("unknown");
}

bool TsumeVerificationRunner::start(const Request& request)
{
    m_done = false;
    m_aborted = false;
    m_useBuiltin = request.enginePath.isEmpty();
    TsumeshogiVerifier::Options opts;
    opts.allowFinalMoveAlternatives = request.allowFinalMoveAlternatives;
    opts.requireNoSurplus = request.requireNoSurplus;
    const int queryMaxMs = request.queryMaxMs > 0 ? request.queryMaxMs : TsumeVerificationJob::kQueryMaxMs;
    m_job = std::make_unique<TsumeVerificationJob>(request.sfen, request.targetMoves, opts, request.timeoutMs,
                                                   queryMaxMs, TsumeVerificationJob::OnTimeout::RetryLonger);
    if (m_job->result().status == TsumeshogiVerifier::Status::Invalid) return false;
    m_elapsed.invalidate();

    // GUI の詰将棋生成・判定と同じ共通クライアントを使用。enginePath が空なら内蔵 Shidare (df-pn)、
    // 指定時は最短手順・不成・1スレッドの requiredOptions を適用して外部 USI エンジンを起動する
    TsumeMateEngineClient::Config config = m_useBuiltin
        ? TsumeMateEngineClient::Config::forBuiltin()
        : TsumeMateEngineClient::Config{};
    if (!m_useBuiltin) {
        config.enginePath = request.enginePath;
        config.engineName = request.engineName;
    }
    m_client->start(config);
    return true;
}

void TsumeVerificationRunner::onReady()
{
    if (m_done || !m_job) return;
    if (m_aborted) {
        onFinished();
        return;
    }
    m_elapsed.start();
    m_driver->run(m_job.get());
}

void TsumeVerificationRunner::abort()
{
    if (m_done || !m_job) return;
    m_aborted = true;
    m_job->abort();
    if (m_useBuiltin || !m_client->isQuerying()) {
        m_driver->cancel();
        onFinished();
        return;
    }
    // 外部 USI エンジンの答え待ち中は stop を送り、応答またはタイムアウトで正常終了へ遷移する
    m_backend->abortQuery();
}

void TsumeVerificationRunner::onFinished()
{
    if (m_done || !m_job) return;
    m_done = true;
    m_driver->cancel();
    m_client->shutdown();
    const TsumeshogiVerifier::Result result = m_job->result();
    emit finished(result.status, result.pv, m_job->queries(), m_elapsed.isValid() ? m_elapsed.elapsed() : 0);
}

void TsumeVerificationRunner::onUnsupported()
{
    fail(QStringLiteral("The engine does not support go mate"));
}

void TsumeVerificationRunner::onNoResponse()
{
    if (m_aborted) {
        // 中止要求後の stop 無応答はエラーではなく中断完了として終了する
        onFinished();
        return;
    }
    // stop にも応答しない → エンジンが固まっているとみなす
    fail(QStringLiteral("The engine stopped responding during verification"));
}

void TsumeVerificationRunner::onEngineError(const QString& message, bool /*duringStartup*/)
{
    if (m_aborted) {
        onFinished();
        return;
    }
    fail(message);
}

void TsumeVerificationRunner::fail(const QString& message)
{
    if (m_done) return;
    m_done = true;
    m_driver->cancel();
    m_client->shutdown();
    emit errorOccurred(message);
}
