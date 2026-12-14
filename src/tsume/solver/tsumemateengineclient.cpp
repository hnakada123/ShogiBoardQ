/// @file tsumemateengineclient.cpp
/// @brief 詰将棋外部エンジン1台との共通クライアントの実装

#include "tsumemateengineclient.h"

#include "logcategories.h"
#include "registeredengines.h"
#include "tsumecomputescheduler.h"
#include "tsumelocalsolver.h"

#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <chrono>

namespace {
/// 生きているかを確かめる 1 手詰プローブの制限時間（ms）
constexpr int kProbeLimitMs = 2000;
/// 生きているかを確かめる局面（1 手詰。どの詰将棋エンジンでも即座に解ける）
constexpr char kProbeSfen[] = "8k/6G2/7G1/9/9/9/9/9/9 b R 1";
} // namespace

TsumeMateEngineClient::TsumeMateEngineClient(QObject* parent)
    : QObject(parent)
{
    connect(&m_localWatcher, &QFutureWatcher<LocalQueryResult>::finished,
            this, &TsumeMateEngineClient::onLocalQueryFinished);
}

TsumeMateEngineClient::~TsumeMateEngineClient()
{
    shutdown();
    if (m_localWatcher.isRunning()) {
        m_localWatcher.waitForFinished();
    }
}

bool TsumeMateEngineClient::canVerifyShortestMate(
    const std::function<std::optional<EngineOption>(const QString&)>& lookup)
{
    const std::optional<EngineOption> postSearchLevel = lookup(QStringLiteral("PostSearchLevel"));
    return postSearchLevel && postSearchLevel->valueList.contains(QStringLiteral("MinLength"))
        && lookup(QStringLiteral("GenerateAllLegalMoves")) && lookup(QStringLiteral("RootIsAndNodeIfChecked"));
}

bool TsumeMateEngineClient::canVerifyShortestMate(const QList<EngineOption>& options)
{
    return canVerifyShortestMate([&options](const QString& name) -> std::optional<EngineOption> {
        for (const EngineOption& option : options) {
            if (option.name == name) return option;
        }
        return std::nullopt;
    });
}

void TsumeMateEngineClient::start(const Config& config)
{
    ++m_sessionGen;
    destroyOracle();
    cancelLocalQuery();
    m_config = config;
    if (!m_config.useBuiltinSolver && m_config.engineName.isEmpty() && !m_config.enginePath.isEmpty()) {
        const std::optional<EngineEntry> registered = RegisteredEngines::load().findByPath(m_config.enginePath);
        if (registered) m_config.engineName = registered->name;
    }
    m_hashDirty = false;
    m_unansweredTimeouts = 0;
    m_pendingRestartCount = 0;
    m_lastQuerySfen.clear();
    m_lastQueryWasStrict = false;
    if (m_config.useBuiltinSolver) {
        m_localCancel = makeCancelFlag();
        m_localSolver = std::make_shared<TsumeLocalSolver>();
        m_state = State::Starting;
        QTimer::singleShot(0, this, &TsumeMateEngineClient::onBuiltinReady);
        return;
    }
    launch(false);
}

void TsumeMateEngineClient::shutdown()
{
    ++m_sessionGen;
    destroyOracle();
    cancelLocalQuery();
    m_state = State::Stopped;
    m_probeOnReady = false;
    m_hashDirty = false;
    m_lastQuerySfen.clear();
    m_lastQueryWasStrict = false;
}

void TsumeMateEngineClient::cancelLocalQuery()
{
    if (m_localCancel) m_localCancel->store(true, std::memory_order_relaxed);
    m_localCancel.reset();
    m_localSolver.reset();
}

void TsumeMateEngineClient::onBuiltinReady()
{
    if (!m_config.useBuiltinSolver || m_state != State::Starting) return;
    m_state = State::Ready;
    emit ready();
}

void TsumeMateEngineClient::onLocalQueryFinished()
{
    if (m_localQueryGen != m_sessionGen || m_state != State::Querying) {
        if (!m_localWatcher.isRunning()) m_localWatcher.setFuture({});
        return;
    }
    const LocalQueryResult result = m_localWatcher.result();
    m_localWatcher.setFuture({});
    m_state = State::Ready;
    m_unansweredTimeouts = 0;
    emit answered(result.answer, result.elapsedMs);
}

void TsumeMateEngineClient::destroyOracle()
{
    if (!m_oracle) return;
    m_oracle->quit();
    disconnect(m_oracle, nullptr, this, nullptr);
    m_oracle->deleteLater();
    m_oracle = nullptr;
}

void TsumeMateEngineClient::launch(bool probeFirst)
{
    destroyOracle();
    m_probeOnReady = probeFirst;
    m_hashDirty = false;
    m_state = State::Starting;

    m_oracle = new MateOracle(this);
    m_oracle->setInitializationTimeoutMs(std::max(1, m_config.initTimeoutMs));
    auto sessionOptions = requiredOptions();
    if (m_config.hashMb > 0) {
        sessionOptions.append({QStringLiteral("USI_Hash"), QString::number(m_config.hashMb)});
    }
    if (m_config.threads > 0) {
        // 呼び出し側が指定したスレッド数は、requiredOptions() の1スレッドの代わりに送る
        const QString threadsName = QStringLiteral("Threads");
        sessionOptions.removeIf([&threadsName](const QPair<QString, QString>& option) {
            return option.first == threadsName;
        });
        sessionOptions.append({threadsName, QString::number(m_config.threads)});
    }
    m_oracle->setSessionOptions(sessionOptions);

    connect(m_oracle, &MateOracle::ready, this, &TsumeMateEngineClient::onOracleReady);
    connect(m_oracle, &MateOracle::answered, this, &TsumeMateEngineClient::onOracleAnswered);
    connect(m_oracle, &MateOracle::timedOut, this, &TsumeMateEngineClient::onOracleTimedOut);
    connect(m_oracle, &MateOracle::recovered, this, &TsumeMateEngineClient::onOracleRecovered);
    connect(m_oracle, &MateOracle::errorOccurred, this, &TsumeMateEngineClient::onOracleError);

    m_oracle->start(m_config.enginePath, m_config.engineName);
}

void TsumeMateEngineClient::recoverAfterTimeout(int restartCount)
{
    if (m_config.useBuiltinSolver) {
        ++m_sessionGen;
        cancelLocalQuery();
        m_localCancel = makeCancelFlag();
        m_localSolver = std::make_shared<TsumeLocalSolver>();
        m_state = State::Starting;
        QTimer::singleShot(0, this, &TsumeMateEngineClient::onBuiltinReady);
        return;
    }
    ++m_unansweredTimeouts;
    m_pendingRestartCount = restartCount;

    // 連続タイムアウトがプローブ閾値に達した場合はプロセスをクリーンに再起動し、1 手詰プローブで死活確認する
    const bool needProbeRestart = m_config.enableProbeOnRepeatedTimeouts
        && m_unansweredTimeouts >= std::max(1, m_config.probeAfterTimeouts);
    if (needProbeRestart || !m_oracle) {
        qCInfo(lcAnalysis).noquote()
            << "Restarting mate engine after timeout (count=" << restartCount << ")";
        launch(needProbeRestart);
        return;
    }

    // まずはプロセスとハッシュを生かしたまま stop + usinewgame + isready でソフト復旧を試みる
    m_state = State::Recovering;
    m_oracle->recoverAfterTimeout(m_config.softStopTimeoutMs, m_config.softReadyTimeoutMs, true);
}

void TsumeMateEngineClient::softAbortQuery()
{
    if (m_state != State::Querying) return;
    if (m_config.useBuiltinSolver) {
        recoverAfterTimeout(0);
        return;
    }
    if (!m_oracle) {
        shutdown();
        return;
    }
    m_state = State::Recovering;
    m_oracle->recoverAfterTimeout(m_config.softStopTimeoutMs, m_config.softReadyTimeoutMs, true);
}

TsumeMateEngineClient::AskResult TsumeMateEngineClient::ask(const QString& sfen, int limitMs,
                                                            bool strictInfinite, bool resetHashBefore,
                                                            int maxPlies)
{
    if (m_state != State::Ready) return AskResult::Unavailable;
    const std::optional<UsiPosition> pos = UsiPosition::parse(sfen);
    if (!pos) return AskResult::Unavailable;

    const int clampedLimit = std::max(1, limitMs);
    if (m_config.useBuiltinSolver) {
        if (!m_localSolver || !m_localCancel) return AskResult::Unavailable;
        m_lastQuerySfen = sfen;
        m_lastQueryWasStrict = strictInfinite;
        m_state = State::Querying;
        m_localQueryGen = m_sessionGen;
        m_queryTimer.start();
        const std::shared_ptr<TsumeLocalSolver> solver = m_localSolver;
        const CancelFlag cancel = m_localCancel;
        m_localWatcher.setFuture(QtConcurrent::run(
            TsumeComputeScheduler::shared()->taskPool(),
            [solver, cancel, sfen, maxPlies, clampedLimit]() {
            const auto t0 = std::chrono::steady_clock::now();
            MateAnswer answer;
            try {
                answer = solver->queryMate(sfen, maxPlies, clampedLimit, *cancel);
            } catch (...) {
                answer = MateAnswer{};
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            return LocalQueryResult{answer, elapsed};
        }));
        emit aboutToAsk();
        return AskResult::Sent;
    }

    if (!m_oracle) return AskResult::Unavailable;
    if (resetHashBefore) {
        m_oracle->sendUsiNewGame();
        m_hashDirty = false;
    }

    m_lastQuerySfen = sfen;
    m_lastQueryWasStrict = strictInfinite;
    m_state = State::Querying;
    m_queryTimer.start();
    const bool ok = strictInfinite ? m_oracle->askWithin(*pos, clampedLimit)
                                   : m_oracle->ask(*pos, clampedLimit);
    if (!ok) {
        m_state = State::Ready;
        return AskResult::Refused;
    }
    if (!strictInfinite) m_hashDirty = true;
    emit aboutToAsk();
    return AskResult::Sent;
}

void TsumeMateEngineClient::resetHashIfDirty()
{
    if (m_config.useBuiltinSolver) {
        m_hashDirty = false;
        return;
    }
    if (!m_hashDirty || !m_oracle || m_state != State::Ready) return;
    m_oracle->sendUsiNewGame();
    m_hashDirty = false;
}

void TsumeMateEngineClient::onOracleReady()
{
    if (m_state != State::Starting || !m_oracle) return;
    if (m_config.requireShortestMate) {
        const MateOracle* oracle = m_oracle;
        if (!canVerifyShortestMate([oracle](const QString& name) { return oracle->reportedOption(name); })) {
            shutdown();
            emit shortestMateUnsupported();
            return;
        }
    }
    if (m_probeOnReady) {
        m_probeOnReady = false;
        sendProbe();
        return;
    }
    m_state = State::Ready;
    emit ready();
}

void TsumeMateEngineClient::sendProbe()
{
    const std::optional<UsiPosition> pos = UsiPosition::parse(QString::fromLatin1(kProbeSfen));
    if (!pos || !m_oracle || !m_oracle->ask(*pos, kProbeLimitMs)) {
        shutdown();
        emit unresponsive();
        return;
    }
    m_state = State::Probing;
}

void TsumeMateEngineClient::onOracleAnswered(const MateAnswer& answer)
{
    if (m_state == State::Probing) {
        if (answer.kind == MateAnswer::Kind::Unsupported) {
            shutdown();
            emit unsupported();
            return;
        }
        // 1 手詰プローブに応答あり: エンジンは生存している。探索痕跡を消してから ready を通知
        m_unansweredTimeouts = 0;
        m_state = State::Ready;
        m_hashDirty = true;
        resetHashIfDirty();
        emit ready();
        return;
    }

    if (m_state != State::Querying) return;
    m_state = State::Ready;
    m_unansweredTimeouts = 0;
    const qint64 elapsedMs = m_queryTimer.isValid() ? m_queryTimer.elapsed() : 0;

    if (answer.kind == MateAnswer::Kind::Unsupported) {
        emit unsupported();
        return;
    }
    emit answered(answer, elapsedMs);
}

void TsumeMateEngineClient::onOracleTimedOut()
{
    if (m_state == State::Probing) {
        shutdown();
        emit unresponsive();
        return;
    }
    if (m_state != State::Querying) return;
    // タイムアウト直後は検索が残っている可能性があるため Ready には戻さない（上位が recoverAfterTimeout か shutdown を呼ぶ）
    m_state = State::Recovering;
    emit timedOut();
}

void TsumeMateEngineClient::onOracleRecovered(bool ok)
{
    if (m_state != State::Recovering) return;
    if (ok) {
        m_hashDirty = false;
        m_state = State::Ready;
        emit ready();
        return;
    }
    // ソフト復旧に失敗（stop 無視・readyok タイムアウト・復旧中クラッシュ等）→ プロセス再起動へフォールバック
    qCInfo(lcAnalysis).noquote()
        << "Restarting mate engine after timeout (count=" << m_pendingRestartCount << ")";
    const bool probeNext = m_config.enableProbeOnRepeatedTimeouts
        && m_unansweredTimeouts >= std::max(1, m_config.probeAfterTimeouts);
    launch(probeNext);
}

void TsumeMateEngineClient::onOracleError(const QString& message)
{
    if (m_state == State::Stopped) return;
    const bool duringStartup = (m_state == State::Starting);
    shutdown();
    emit errorOccurred(message, duringStartup);
}
