/// @file matesearchrunner.cpp
/// @brief `go mate` による詰み探索実行器の実装

#include "matesearchrunner.h"

MateSearchRunner::MateSearchRunner(QObject* parent)
    : QObject(parent)
    , m_oracle(new MateOracle(this))
    , m_builtin(new TsumeMateEngineClient(this))
{
    connect(m_oracle, &MateOracle::ready, this, &MateSearchRunner::onReady);
    connect(m_oracle, &MateOracle::answered, this, &MateSearchRunner::onAnswered);
    connect(m_oracle, &MateOracle::timedOut, this, &MateSearchRunner::onNoResponse);
    connect(m_oracle, &MateOracle::errorOccurred, this, &MateSearchRunner::onEngineError);

    connect(m_builtin, &TsumeMateEngineClient::ready, this, &MateSearchRunner::onBuiltinReady);
    connect(m_builtin, &TsumeMateEngineClient::answered, this, &MateSearchRunner::onBuiltinAnswered);
    connect(m_builtin, &TsumeMateEngineClient::unsupported, this, &MateSearchRunner::onBuiltinUnsupported);
    connect(m_builtin, &TsumeMateEngineClient::timedOut, this, &MateSearchRunner::onNoResponse);
    connect(m_builtin, &TsumeMateEngineClient::errorOccurred, this, &MateSearchRunner::onBuiltinError);
}

QString MateSearchRunner::kindName(MateAnswer::Kind kind)
{
    switch (kind) {
    case MateAnswer::Kind::Mate: return QStringLiteral("mate");
    case MateAnswer::Kind::NoMate: return QStringLiteral("nomate");
    case MateAnswer::Kind::TooLong:
    case MateAnswer::Kind::Unknown: return QStringLiteral("unknown");
    case MateAnswer::Kind::Unsupported: return QStringLiteral("notimplemented");
    }
    return QStringLiteral("unknown");
}

void MateSearchRunner::start(const Request& request)
{
    if (!m_done) {
        if (m_usingBuiltin) m_builtin->shutdown();
        else m_oracle->quit();
    }
    m_done = false;
    m_elapsed.invalidate();
    const int limitMs = request.timeMs > 0 ? qMax(100, request.timeMs) : 0;

    if (request.enginePath.isEmpty()) {
        m_usingBuiltin = true;
        m_builtinSfen = request.position.sfen();
        m_builtinLimitMs = limitMs;
        m_builtin->start(TsumeMateEngineClient::Config::forBuiltin());
        return;
    }

    m_usingBuiltin = false;
    m_builtinSfen.clear();
    m_builtinLimitMs = 0;
    // 起動の失敗は errorOccurred で届く。問い合わせは初期化が終わってから送られる
    m_oracle->start(request.enginePath, request.engineName);
    if (!m_oracle->ask(request.position, limitMs)) {
        onEngineError(QStringLiteral("Failed to start mate search."));
    }
}

void MateSearchRunner::onReady()
{
    m_elapsed.start();
}

void MateSearchRunner::onBuiltinReady()
{
    if (m_done || !m_usingBuiltin) return;
    m_elapsed.start();
    const auto asked = m_builtin->ask(m_builtinSfen, m_builtinLimitMs, /*strictInfinite=*/false);
    if (asked != TsumeMateEngineClient::AskResult::Sent) {
        onEngineError(QStringLiteral("Failed to start built-in mate search."));
    }
}

void MateSearchRunner::onBuiltinAnswered(const MateAnswer& answer, qint64 /*elapsedMs*/)
{
    finish(answer);
}

void MateSearchRunner::onBuiltinUnsupported()
{
    finish({MateAnswer::Kind::Unsupported, {}});
}

void MateSearchRunner::onBuiltinError(const QString& message, bool /*duringStartup*/)
{
    onEngineError(message);
}

void MateSearchRunner::stop()
{
    if (m_done) return;
    if (m_usingBuiltin) {
        m_builtin->shutdown();
        finish({MateAnswer::Kind::Unknown, {}});
        return;
    }
    m_oracle->stop();
}

void MateSearchRunner::onAnswered(const MateAnswer& answer)
{
    finish(answer);
}

void MateSearchRunner::onNoResponse()
{
    finish({MateAnswer::Kind::Unknown, {}});
}

void MateSearchRunner::onEngineError(const QString& message)
{
    if (m_done) return;
    m_done = true;
    if (m_usingBuiltin) m_builtin->shutdown();
    else m_oracle->quit();
    emit errorOccurred(message);
}

void MateSearchRunner::finish(const MateAnswer& answer)
{
    if (m_done) return;
    m_done = true;
    if (m_usingBuiltin) m_builtin->shutdown();
    else m_oracle->quit();
    emit finished(answer);
}
