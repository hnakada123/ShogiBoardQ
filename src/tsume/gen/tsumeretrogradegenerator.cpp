/// @file tsumeretrogradegenerator.cpp
/// @brief 詰み局面からの逆算・盤面編集・余詰リペア・多層ビームサーチによる長手数詰将棋自動生成器の実装

#include "tsumeretrogradegenerator.h"

#include "logcategories.h"
#include "tsumegeneratorlimits.h"
#include "tsumelineio.h"
#include "tsumemateengineclient.h"
#include "tsumepositionops.h"
#include "tsumeretrogradebeamserializer.h"
#include "tsumeretrogradecheckpoint.h"
#include "tsumeretrogradeops.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QtConcurrent>

#include <algorithm>
#include <chrono>
#include <functional>
#include <random>
#include <utility>

namespace {

constexpr int kProgressIntervalMs = 1000;
constexpr std::size_t kMaxFastCacheEntries = 100000;
constexpr std::size_t kMaxStrictCacheEntries = 200000;
/// キャッシュヒット等でエンジンに問い合わせずに続けて処理する候補の上限
constexpr int kMaxCachedEvalsPerSlice = 48;
constexpr int kMaxLocalEvalSliceMs = 40;
/// 種局面・ドナー・除外の 1 スライス取り込み時間上限
constexpr qint64 kIngestSliceMs = 30;

} // namespace

TsumeRetrogradeGenerator::TsumeRetrogradeGenerator(QObject* parent)
    : QObject(parent)
    , m_engine(new TsumeMateEngineClient(this))
    , m_localSolver(std::make_shared<TsumeLocalSolver>())
    , m_fastCache(kMaxFastCacheEntries)
    , m_strictCache(kMaxStrictCacheEntries)
{
    connect(m_engine, &TsumeMateEngineClient::ready, this, &TsumeRetrogradeGenerator::onEngineReady);
    connect(m_engine, &TsumeMateEngineClient::aboutToAsk, this, &TsumeRetrogradeGenerator::onQuerySent);
    connect(m_engine, &TsumeMateEngineClient::answered, this, &TsumeRetrogradeGenerator::onOracleAnswered);
    connect(m_engine, &TsumeMateEngineClient::unsupported, this, &TsumeRetrogradeGenerator::onEngineUnsupported);
    connect(m_engine, &TsumeMateEngineClient::shortestMateUnsupported,
            this, &TsumeRetrogradeGenerator::onShortestMateUnsupported);
    connect(m_engine, &TsumeMateEngineClient::timedOut, this, &TsumeRetrogradeGenerator::onOracleTimedOut);
    connect(m_engine, &TsumeMateEngineClient::unresponsive, this, &TsumeRetrogradeGenerator::onEngineUnresponsive);
    connect(m_engine, &TsumeMateEngineClient::errorOccurred, this, &TsumeRetrogradeGenerator::onOracleError);
    m_stepTimer.setSingleShot(true);
    connect(&m_stepTimer, &QTimer::timeout, this, &TsumeRetrogradeGenerator::onStepTimer);
    connect(&m_progressTimer, &QTimer::timeout, this, &TsumeRetrogradeGenerator::onProgressTimer);
    connect(&m_checkpointTimer, &QTimer::timeout, this, &TsumeRetrogradeGenerator::onCheckpointTimer);
    connect(&m_checkpointWatcher, &QFutureWatcher<bool>::finished,
            this, &TsumeRetrogradeGenerator::onAsyncCheckpointFinished);
    m_localRunner.connectFinished(this, &TsumeRetrogradeGenerator::onLocalTaskFinished);
}

TsumeRetrogradeGenerator::~TsumeRetrogradeGenerator()
{
    ++m_generation;
    m_stepTimer.stop();
    m_progressTimer.stop();
    m_checkpointTimer.stop();
    m_localRunner.cancelAndWait();
    waitForAsyncCheckpoint();
    if (m_running) {
        m_running = false;
        m_engine->shutdown();
    }
}

TsumeRetrogradeBeam::Config TsumeRetrogradeGenerator::beamConfig() const
{
    TsumeRetrogradeBeam::Config config;
    config.targetMoves = m_settings.targetMoves;
    config.beamWidth = m_settings.beamWidth;
    config.branchFactor = m_settings.branchFactor;
    config.limits.maxAttackPieces = m_settings.maxAttackPieces;
    config.limits.maxDefendPieces = m_settings.maxDefendPieces;
    config.limits.maxTotalBoardPieces = m_settings.maxTotalBoardPieces;
    config.limits.addRemainingToDefenderHand = m_settings.addRemainingToDefenderHand;
    config.requireNoSurplus = m_settings.requireNoSurplus;
    config.allowFinalMoveAlternatives = m_settings.allowFinalMoveAlternatives;
    config.excludeSimilar = m_settings.excludeSimilar;
    config.hasSeedLines = !m_settings.seedSfens.isEmpty();
    config.preferZeroLoss = m_settings.preferZeroLoss;
    config.enableWellTemperedCv = m_settings.enableWellTemperedCv;
    config.enablePortfolioEconomics = m_settings.enablePortfolioEconomics;
    return config;
}

TsumeCertificationPipeline::Policy TsumeRetrogradeGenerator::certifierPolicy() const
{
    TsumeCertificationPipeline::Policy policy = TsumeCertificationPipeline::Policy::strict(
        m_settings.targetMoves, m_settings.verifyBudgetMs, m_settings.verifyQueryTimeoutMs,
        m_settings.allowFinalMoveAlternatives, m_settings.requireNoSurplus, m_settings.strictMinLength,
        200000, static_cast<int>(kMaxStrictCacheEntries));
    if (m_settings.enginePath.isEmpty()) {
        policy.withBuiltinDriver(m_settings.targetMoves);
    }
    return policy;
}

bool TsumeRetrogradeGenerator::start(const Settings& settings)
{
    if (m_running) return false;
    ++m_generation;
    m_localRunner.cancelAndWait();
    waitForAsyncCheckpoint();
    m_settings = settings.normalized();
    m_stopping = false;
    m_localSolver = std::make_shared<TsumeLocalSolver>();
    m_resumedCertifier.reset();
    m_resumedCertifierAllowTrim = true;

    m_beam.reset(beamConfig());
    m_state = StateIdle{};
    m_fastCache.clear();
    m_strictCache.clear();
    m_immuneLib.clear();
    m_immuneSkipped = 0;

    if (m_settings.resumeFromCheckpoint) {
        if (m_settings.checkpointPath.isEmpty()) {
            emit errorOccurred(tr("再開するにはチェックポイントファイルを指定してください。"));
            return false;
        }
        QString loadErr;
        if (!loadCheckpointFile(m_settings.checkpointPath, &loadErr)) {
            emit errorOccurred(loadErr);
            return false;
        }
    } else {
        m_beam.seedRng(m_settings.rngSeed != 0
            ? m_settings.rngSeed
            : static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    }
    // 新規生成は Seeds → Donors → Excludes、再開時は SeedExonsOnly（種由来エクソン復元）→ Donors → Excludes
    m_state = StateIngesting{
        m_settings.resumeFromCheckpoint ? StateIngesting::Stage::SeedExonsOnly : StateIngesting::Stage::Seeds,
        0,
    };

    m_running = true;
    m_sessionTimer.start();
    m_progressTimer.start(kProgressIntervalMs);
    if (!m_settings.checkpointPath.isEmpty()) {
        m_checkpointTimer.start(m_settings.checkpointIntervalSec * 1000);
    }

    m_engine->start(TsumeMateEngineClient::Config::forRetrograde(
        m_settings.enginePath, m_settings.engineName, m_settings.engineHashMb,
        m_settings.engineThreads, m_settings.strictMinLength));
    return true;
}

void TsumeRetrogradeGenerator::stop()
{
    if (!m_running || m_stopping) return;
    m_stopping = true;
    finishRun(true);
}

void TsumeRetrogradeGenerator::addExcludeLine(const QString& raw) { m_beam.addExcludeLine(raw); }
void TsumeRetrogradeGenerator::addSeedLine(const QString& raw) { m_beam.addSeedLine(raw); }
void TsumeRetrogradeGenerator::addDonorLine(const QString& raw) { m_beam.addDonorLine(raw); }

void TsumeRetrogradeGenerator::addImmuneEpitope(const QString& token)
{
    if (m_settings.enableImmuneFilter) m_immuneLib.addSerialized(token);
}

bool TsumeRetrogradeGenerator::ingestInputs(StateIngesting& ingest)
{
    QElapsedTimer slice;
    slice.start();
    while (true) {
        const QStringList* lines = nullptr;
        switch (ingest.stage) {
        case StateIngesting::Stage::Seeds:
        case StateIngesting::Stage::SeedExonsOnly:
            lines = &m_settings.seedSfens;
            break;
        case StateIngesting::Stage::Donors:
            lines = &m_settings.donorLines;
            break;
        case StateIngesting::Stage::Excludes:
            lines = &m_settings.excludeLines;
            break;
        }
        if (ingest.index < lines->size()) {
            const QString& line = lines->at(ingest.index++);
            switch (ingest.stage) {
            case StateIngesting::Stage::Seeds:
                m_beam.addSeedLine(line);
                break;
            case StateIngesting::Stage::SeedExonsOnly:
                if (const auto parsed = TsumeLineIo::parseSfenMovesLine(line);
                    parsed && parsed->hasMoves && parsed->pv.size() >= 5 && parsed->pv.size() % 2 == 1) {
                    const QString norm = TsumeRetrogradeOps::normalizeProblemSfen(
                        parsed->sfen, m_settings.addRemainingToDefenderHand);
                    if (!norm.isEmpty()) {
                        m_beam.addDonorLine(norm + QStringLiteral(" moves ") + parsed->pv.join(QLatin1Char(' ')));
                    }
                }
                break;
            case StateIngesting::Stage::Donors:
                m_beam.addDonorLine(line);
                break;
            case StateIngesting::Stage::Excludes:
                m_beam.addExcludeLine(line);
                break;
            }
            if (slice.elapsed() >= kIngestSliceMs) return false;
            continue;
        }
        if (ingest.stage == StateIngesting::Stage::Seeds && m_beam.isEmpty()) {
            m_beam.enqueueEndingSeeds(std::max(6, m_settings.beamWidth));
        }
        ingest.index = 0;
        if (ingest.stage == StateIngesting::Stage::Seeds || ingest.stage == StateIngesting::Stage::SeedExonsOnly) {
            ingest.stage = StateIngesting::Stage::Donors;
        } else if (ingest.stage == StateIngesting::Stage::Donors) {
            ingest.stage = StateIngesting::Stage::Excludes;
        } else {
            return true;
        }
    }
}

bool TsumeRetrogradeGenerator::canSaveCheckpoint() const
{
    if (m_settings.checkpointPath.isEmpty()) return false;
    if (const auto* ingest = std::get_if<StateIngesting>(&m_state)) {
        return ingest->stage != StateIngesting::Stage::Seeds;
    }
    return true;
}

void TsumeRetrogradeGenerator::onEngineReady()
{
    if (!m_running) return;
    scheduleStep();
}

void TsumeRetrogradeGenerator::restartEngineForRecovery()
{
    ++m_beam.stats().engineRestarts;
    m_engine->recoverAfterTimeout(m_beam.stats().engineRestarts);
}

void TsumeRetrogradeGenerator::onEngineUnresponsive()
{
    if (!m_running) return;
    failRun(tr("エンジンが連続して応答しないため生成を中止しました。"));
}

void TsumeRetrogradeGenerator::scheduleStep()
{
    if (!m_running || !m_engine->isReady() || m_engine->isQuerying() || m_localRunner.isRunning()) return;
    if (!m_stepTimer.isActive()) m_stepTimer.start(0);
}

void TsumeRetrogradeGenerator::onStepTimer()
{
    driveNext();
}

void TsumeRetrogradeGenerator::driveNext()
{
    if (!m_running || !m_engine->isReady() || m_engine->isQuerying() || m_localRunner.isRunning()) return;

    if (m_settings.maxPositionsToFind > 0
        && static_cast<int>(m_beam.foundPositions().size()) >= m_settings.maxPositionsToFind) {
        finishRun(false);
        return;
    }

    // 0. 種局面・ドナー・除外の取り込み
    if (auto* ingest = std::get_if<StateIngesting>(&m_state)) {
        if (!ingestInputs(*ingest)) {
            scheduleStep();
            return;
        }
        if (m_resumedCertifier) {
            m_resumedCertifier->attachLocalSolver(m_localSolver.get());
            m_state = StateCertifying{std::move(m_resumedCertifier), m_resumedCertifierAllowTrim};
        } else {
            m_state = StateIdle{};
        }
    }

    // 1. 進行中の厳密証明ジョブがあれば最優先
    if (std::holds_alternative<StateCertifying>(m_state)) {
        stepCertifier();
        return;
    }

    // 2. 厳密証明待ち候補があれば開始
    if (const auto pending = m_beam.takePendingCertify()) {
        beginCertification(*pending);
        return;
    }

    // 3. 進行中の軽量初手余詰チェックがあれば続行
    if (std::holds_alternative<StateFirstMoveChecking>(m_state)) {
        stepFirstMoveCheck();
        return;
    }

    // 4. 評価待ち候補がなければ次のバッチを展開
    if (!m_beam.hasEvalItems()) {
        m_beam.expandNextBatch();
        if (!m_beam.hasEvalItems()) {
            m_beam.enqueueEndingSeeds(std::max(4, m_settings.beamWidth));
        }
        if (!m_beam.hasEvalItems()) {
            failRun(tr("候補局面を生成できませんでした。駒数上限などの設定を確認してください。"));
            return;
        }
    }

    // 5. 評価キューから候補を取り出して評価（キャッシュ即時解決、未キャッシュはワーカーで事前選別）
    evaluateQueuedCandidates();
}

void TsumeRetrogradeGenerator::beginCertification(const TsumeRetrogradeBeam::PendingCertifyItem& item)
{
    auto cert = std::make_unique<TsumeCertificationPipeline>(item.sfen, certifierPolicy());
    cert->attachSharedCache(&m_strictCache);
    cert->attachLocalSolver(m_localSolver.get());
    m_state = StateCertifying{std::move(cert), item.allowTrimOnReject};
    m_engine->resetHashIfDirty();
    if (!m_settings.checkpointPath.isEmpty()) saveCheckpointAsync();
    stepCertifier();
}

void TsumeRetrogradeGenerator::evaluateQueuedCandidates()
{
    QElapsedTimer sliceTimer;
    sliceTimer.start();
    int cachedProcessed = 0;
    while (m_beam.hasEvalItems()) {
        const TsumeRetrogradeBeam::EvalItem item = m_beam.takeEvalItem();

        if (const MateAnswer* cached = cachedAnswer(item.sfen)) {
            m_state = StateEvaluating{item};
            submitEvalAnswer(item, *cached);
            if (!m_running || m_engine->isQuerying() || m_localRunner.isRunning()) return;
            if (!std::holds_alternative<StateIdle>(m_state) && !std::holds_alternative<StateEvaluating>(m_state)) {
                scheduleStep();
                return;
            }
            if (m_beam.pendingCertifySize() > 0) {
                scheduleStep();
                return;
            }
            if (++cachedProcessed >= kMaxCachedEvalsPerSlice || sliceTimer.elapsed() >= kMaxLocalEvalSliceMs) {
                scheduleStep();
                return;
            }
            continue;
        }

        // 未キャッシュ候補を小バッチにまとめてワーカースレッドで事前選別する（スレッド切替回数を削減）
        constexpr qsizetype kMaxScreenBatchSize = 24;
        QList<TsumeRetrogradeBeam::EvalItem> batch;
        batch.reserve(kMaxScreenBatchSize);
        batch.append(item);
        while (batch.size() < kMaxScreenBatchSize && m_beam.hasEvalItems()
               && !cachedAnswer(m_beam.peekEvalItem().sfen)) {
            batch.append(m_beam.takeEvalItem());
        }
        m_state = StateEvaluating{item};
        const std::uint64_t workerSeed = m_beam.rng()();
        m_beam.countDraw();
        const auto solver = m_localSolver;
        const int targetMoves = m_settings.targetMoves;
        const int maxPliesReached = m_beam.stats().maxPliesReached;
        const int stepTimeoutMs = m_settings.stepTimeoutMs;
        m_localRunner.start(
            [solver, batch = std::move(batch), targetMoves, maxPliesReached, stepTimeoutMs, workerSeed](
                const CancelFlag& cancel) -> LocalTaskResult {
                std::mt19937_64 localRng(workerSeed);
                QElapsedTimer batchTimer;
                batchTimer.start();
                for (qsizetype i = 0; i < batch.size(); ++i) {
                    if (cancel->load(std::memory_order_relaxed)) return std::monostate{};
                    MateAnswer localAnswer;
                    const auto& candidate = batch.at(i);
                    const TsumeRetrogradeScreener::Outcome outcome = TsumeRetrogradeScreener::screen(
                        *solver, candidate.sfen, targetMoves, candidate.minDesiredPlies, maxPliesReached,
                        candidate.fromRepair, stepTimeoutMs, localRng, *cancel, &localAnswer);
                    if (outcome != TsumeRetrogradeScreener::Outcome::Reject
                        || (i + 1 < batch.size() && batchTimer.elapsed() >= kMaxLocalEvalSliceMs)) {
                        QList<TsumeRetrogradeBeam::EvalItem> remaining;
                        remaining.reserve(batch.size() - (i + 1));
                        for (qsizetype j = i + 1; j < batch.size(); ++j) remaining.append(batch.at(j));
                        return ScreenTaskResult{candidate, outcome, std::move(localAnswer), std::move(remaining)};
                    }
                }
                return ScreenTaskResult{batch.last(), TsumeRetrogradeScreener::Outcome::Reject, {}, {}};
            },
            []() -> LocalTaskResult { return std::monostate{}; });
        return;
    }
    scheduleStep();
}

void TsumeRetrogradeGenerator::onLocalTaskFinished()
{
    std::optional<LocalTaskResult> result = m_localRunner.takeResult();
    if (!result || !m_running) return;

    if (auto* screen = std::get_if<ScreenTaskResult>(&*result)) {
        handleScreenTaskResult(std::move(*screen));
    } else if (auto* preCook = std::get_if<PreCookTaskResult>(&*result)) {
        handlePreCookTaskResult(std::move(*preCook));
    } else if (auto* firstInit = std::get_if<FirstMoveInitResult>(&*result)) {
        handleFirstMoveInitResult(std::move(*firstInit));
    }
    scheduleStep();
}

void TsumeRetrogradeGenerator::handleScreenTaskResult(ScreenTaskResult&& res)
{
    if (!res.remaining.isEmpty()) m_beam.prependEvalItems(res.remaining);
    if (res.outcome == TsumeRetrogradeScreener::Outcome::DeferToEngine) {
        m_state = StateEvaluating{res.item};
        const int evalMaxPlies = m_engine->isBuiltin()
            ? std::min(TsumeGeneratorLimits::kMaxTargetMoves,
                       std::max(m_settings.targetMoves + 6, res.item.minDesiredPlies))
            : 0;
        askEngine(res.item.sfen, m_settings.stepTimeoutMs, false, evalMaxPlies);
        return;
    }
    if (res.outcome == TsumeRetrogradeScreener::Outcome::Solved) {
        insertFastCache(TsumeMateCache::normalizeKey(res.item.sfen), res.answer);
        m_state = StateEvaluating{res.item};
        submitEvalAnswer(res.item, res.answer);
        return;
    }
    m_state = StateIdle{};
}

void TsumeRetrogradeGenerator::handlePreCookTaskResult(PreCookTaskResult&& res)
{
    m_state = StateIdle{};
    if (!res.cook.cookMove.isEmpty()) {
        if (res.cook.ply == 0 || !res.fromRepair) {
            m_beam.addToRepairQueue(
                res.targetSfen, {res.targetPv.first(res.cook.ply), res.cook.mainMove, res.cook.cookMove},
                m_settings.targetMoves);
        }
        if (!res.fromRepair) m_beam.enqueueTrims(res.targetSfen, QStringLiteral("precook_trim"), 2);
        return;
    }
    m_beam.enqueueForCertification(res.targetSfen, res.targetPv, !res.fromRepair);
}

void TsumeRetrogradeGenerator::handleFirstMoveInitResult(FirstMoveInitResult&& res)
{
    if (!res.check) {
        m_state = StateIdle{};
        return;
    }
    m_state = StateFirstMoveChecking{std::move(*res.check)};
    auto* checking = std::get_if<StateFirstMoveChecking>(&m_state);
    if (checking && checking->check.verdict()) {
        finishFirstMoveCheck();
    }
}

void TsumeRetrogradeGenerator::askEngine(const QString& sfen, int limitMs, bool strictInfinite, int maxPlies)
{
    if (m_engine->ask(sfen, limitMs, strictInfinite, false, maxPlies) != TsumeMateEngineClient::AskResult::Sent) {
        handleQueryUnknownOrTimeout(false);
    }
}

void TsumeRetrogradeGenerator::onQuerySent()
{
    ++m_beam.stats().engineQueries;
}

void TsumeRetrogradeGenerator::onOracleAnswered(const MateAnswer& answer, qint64 elapsedMs)
{
    if (!m_running) return;

    if (answer.kind == MateAnswer::Kind::Mate || answer.kind == MateAnswer::Kind::NoMate) {
        const std::string key = TsumeMateCache::normalizeKey(m_engine->lastQuerySfen());
        const bool mate = answer.kind == MateAnswer::Kind::Mate;
        if (m_engine->lastQueryWasStrict()
            && (!mate || TsumePositionOps::validateMateLine(m_engine->lastQuerySfen(), answer.pv).valid)) {
            const auto reply = mate ? TsumeMateCache::Reply::Mate : TsumeMateCache::Reply::NoMate;
            m_strictCache.insert(key, TsumeMateCache::Entry{reply, static_cast<int>(answer.pv.size())});
        }
        insertFastCache(key, answer);
    }

    if (const auto* eval = std::get_if<StateEvaluating>(&m_state)) {
        const TsumeRetrogradeBeam::EvalItem item = eval->item;
        submitEvalAnswer(item, answer);
    } else if (std::holds_alternative<StateFirstMoveChecking>(m_state)) {
        submitFirstMoveCheckAnswer(answer);
    } else if (std::holds_alternative<StateCertifying>(m_state)) {
        submitCertifierAnswer(answer, elapsedMs);
    }
    scheduleStep();
}

void TsumeRetrogradeGenerator::onEngineUnsupported()
{
    if (!m_running) return;
    failRun(tr("選択されたエンジンは詰み探索（go mate）に対応していません。"));
}

void TsumeRetrogradeGenerator::onShortestMateUnsupported()
{
    if (!m_running) return;
    failRun(QCoreApplication::translate("TsumeMateEngine",
                                        "最短手数を確認できるKomoringHeightsを選択してください。"));
}

void TsumeRetrogradeGenerator::onOracleTimedOut()
{
    if (!m_running) return;
    handleQueryUnknownOrTimeout(true);
}

void TsumeRetrogradeGenerator::handleQueryUnknownOrTimeout(bool dueToTimeout)
{
    const qint64 elapsed = m_engine->lastQueryElapsedMs();
    const MateAnswer unknown{MateAnswer::Kind::Unknown, {}};

    if (const auto* eval = std::get_if<StateEvaluating>(&m_state)) {
        const TsumeRetrogradeBeam::EvalItem item = eval->item;
        submitEvalAnswer(item, unknown);
    } else if (std::holds_alternative<StateFirstMoveChecking>(m_state)) {
        submitFirstMoveCheckAnswer(unknown);
    } else if (std::holds_alternative<StateCertifying>(m_state)) {
        submitCertifierAnswer(unknown, elapsed);
    }

    if (!m_running) return;
    if (dueToTimeout) restartEngineForRecovery();
    else scheduleStep();
}

void TsumeRetrogradeGenerator::onOracleError(const QString& message, bool /*duringStartup*/)
{
    if (!m_running) return;
    failRun(message.isEmpty() ? tr("エンジンでエラーが発生しました。") : message);
}

void TsumeRetrogradeGenerator::insertFastCache(const std::string& key, const MateAnswer& answer)
{
    m_fastCache.put(key, answer);
}

const MateAnswer* TsumeRetrogradeGenerator::cachedAnswer(const QString& sfen) const
{
    return m_fastCache.find(TsumeMateCache::normalizeKey(sfen));
}

// ============================================================
// 候補の評価
// ============================================================

void TsumeRetrogradeGenerator::submitEvalAnswer(const TsumeRetrogradeBeam::EvalItem& item, const MateAnswer& answer)
{
    if (answer.kind != MateAnswer::Kind::Mate || answer.pv.isEmpty()) {
        m_state = StateIdle{};
        return;
    }

    const auto metrics = TsumeLineMetrics::analyzeLine(item.sfen, answer.pv);
    if (!metrics) {
        m_state = StateIdle{};
        return;
    }

    const int plies = metrics->plies;
    TsumeRetrogradeBeam::Stats& stats = m_beam.stats();
    if (plies > stats.maxPliesReached) {
        stats.maxPliesReached = std::min(plies, m_settings.targetMoves);
        stats.batchesSinceProgress = 0;
        if (!m_settings.checkpointPath.isEmpty()) saveCheckpointAsync();
    }

    if (plies >= m_settings.targetMoves) {
        submitTargetCandidate(item, answer, plies);
        return;
    }

    if (!m_beam.layerAccepts(*metrics) || (m_settings.requireNoSurplus && metrics->surplusCount >= 3)) {
        m_state = StateIdle{};
        return;
    }

    startFirstMoveCheck(item.sfen, answer.pv, *metrics, item.fromRepair);
}

void TsumeRetrogradeGenerator::submitTargetCandidate(const TsumeRetrogradeBeam::EvalItem& item,
                                                     const MateAnswer& answer, int plies)
{
    QString targetSfen = item.sfen;
    QStringList targetPv = answer.pv;
    if (plies > m_settings.targetMoves) {
        const auto sliced = TsumeRetrogradeOps::sliceToTargetLength(item.sfen, answer.pv, m_settings.targetMoves);
        if (!sliced) {
            m_state = StateIdle{};
            return;
        }
        targetSfen = sliced->sfen;
        targetPv = sliced->pv;
    }
    const auto targetMetrics = TsumeLineMetrics::analyzeLine(targetSfen, targetPv);
    if (!targetMetrics) {
        m_state = StateIdle{};
        return;
    }

    const bool failsSurplus = m_settings.requireNoSurplus && targetMetrics->surplusCount > 0;
    const bool failsFinalAlt = !m_settings.allowFinalMoveAlternatives && targetMetrics->finalImmediateMates > 1;

    if (m_beam.isKnown(targetSfen)) {
        m_state = StateIdle{};
        return;
    }
    if (m_beam.isSimilarToAccepted(targetSfen, targetPv)) {
        if (!failsSurplus && !failsFinalAlt) {
            m_beam.addToFrontier(m_beam.makeNode(targetSfen, targetPv, *targetMetrics, true, 15.0));
        }
        m_state = StateIdle{};
        return;
    }
    if (failsSurplus || failsFinalAlt) {
        if (!item.fromRepair) m_beam.enqueueTrims(targetSfen, QStringLiteral("preflight_trim"), 4);
        m_state = StateIdle{};
        return;
    }
    if (m_settings.enableImmuneFilter
        && m_immuneLib.matchesLine(targetSfen, targetPv, m_settings.allowFinalMoveAlternatives)) {
        ++m_immuneSkipped;
        m_state = StateIdle{};
        return;
    }

    // 外部厳密証明前の軽量余詰検査（最大 120ms df-pn）をワーカースレッドで非同期実行する
    const auto solver = m_localSolver;
    const bool fromRepair = item.fromRepair;
    m_localRunner.start(
        [solver, targetSfen, targetPv, fromRepair](const CancelFlag& cancel) -> LocalTaskResult {
            TsumeLocalSolver::MainLineCook cook = solver->quickMainLineCookCheck(targetSfen, targetPv, 2, *cancel);
            return PreCookTaskResult{targetSfen, targetPv, fromRepair, std::move(cook)};
        },
        []() -> LocalTaskResult { return std::monostate{}; });
}

// ============================================================
// 成長中の軽量初手余詰チェック
// ============================================================

void TsumeRetrogradeGenerator::startFirstMoveCheck(const QString& sfen, const QStringList& pv,
                                                   const TsumeLineMetrics::Metrics& metrics,
                                                   bool fromRepair)
{
    const auto solver = m_localSolver;
    m_localRunner.start(
        [solver, sfen, pv, metrics, fromRepair](const CancelFlag& cancel) -> LocalTaskResult {
            return FirstMoveInitResult{
                TsumeFirstMoveCheck::begin(sfen, pv, metrics, fromRepair, solver.get(), cancel.get())};
        },
        []() -> LocalTaskResult { return std::monostate{}; });
}

void TsumeRetrogradeGenerator::stepFirstMoveCheck()
{
    auto* checking = std::get_if<StateFirstMoveChecking>(&m_state);
    if (!checking) return;
    const std::optional<QString> query = checking->check.nextQuery(
        std::bind(&TsumeRetrogradeGenerator::cachedAnswer, this, std::placeholders::_1));
    if (!query) {
        finishFirstMoveCheck();
        return;
    }
    const int limit = std::clamp(m_settings.stepTimeoutMs / 2, std::min(200, m_settings.stepTimeoutMs),
                                 m_settings.stepTimeoutMs);
    askEngine(*query, limit, false);
}

void TsumeRetrogradeGenerator::submitFirstMoveCheckAnswer(const MateAnswer& answer)
{
    if (auto* checking = std::get_if<StateFirstMoveChecking>(&m_state)) {
        checking->check.submit(answer);
    }
}

void TsumeRetrogradeGenerator::finishFirstMoveCheck()
{
    auto* checking = std::get_if<StateFirstMoveChecking>(&m_state);
    if (!checking || !checking->check.verdict()) {
        m_state = StateIdle{};
        return;
    }
    const TsumeFirstMoveCheck check = std::move(checking->check);
    m_state = StateIdle{};
    const TsumeFirstMoveCheck::Verdict& verdict = *check.verdict();
    const TsumeLineMetrics::Metrics& metrics = check.metrics();

    if (!verdict.cookMove.isEmpty()) {
        if (metrics.plies >= std::max(1, m_settings.targetMoves - 2)
            || metrics.plies >= m_beam.stats().maxPliesReached) {
            m_beam.addToRepairQueue(check.sfen(), {{}, check.mainPv().first(), verdict.cookMove}, metrics.plies);
        }
        m_beam.addToFrontier(m_beam.makeNode(check.sfen(), check.mainPv(), metrics, false, 18.0));
        scheduleStep();
        return;
    }

    if (verdict.unique && check.fromRepair()) ++m_beam.stats().repairSucceeded;
    m_beam.addToFrontier(m_beam.makeNode(check.sfen(), check.mainPv(), metrics, verdict.unique));
    scheduleStep();
}

// ============================================================
// 厳密証明・不要駒トリミングフェーズ
// ============================================================

void TsumeRetrogradeGenerator::stepCertifier()
{
    while (auto* certState = std::get_if<StateCertifying>(&m_state)) {
        const auto stepRes = certState->certifier->step();
        if (std::holds_alternative<TsumeCertificationPipeline::Finished>(stepRes)) {
            finishCertifier();
            return;
        }
        if (std::holds_alternative<TsumeCertificationPipeline::YieldSlice>(stepRes)) {
            scheduleStep();
            return;
        }
        const auto& query = std::get<MateQuery>(stepRes);
        askEngine(query.sfen, query.limitMs, m_settings.strictMinLength, query.maxPlies);
        return;
    }
}

void TsumeRetrogradeGenerator::submitCertifierAnswer(const MateAnswer& answer, qint64 elapsed)
{
    auto* certState = std::get_if<StateCertifying>(&m_state);
    if (!certState || !certState->certifier) return;
    certState->certifier->submit(answer, elapsed);
    if (certState->certifier->isDone()) finishCertifier();
}

void TsumeRetrogradeGenerator::finishCertifier()
{
    auto* certState = std::get_if<StateCertifying>(&m_state);
    if (!certState || !certState->certifier) return;
    const std::unique_ptr<TsumeCertificationPipeline> cert = std::move(certState->certifier);
    const bool allowTrim = certState->allowTrim;
    m_state = StateIdle{};

    std::optional<TsumeCertificationPipeline::Outcome> certified;
    if (cert->stage() == TsumeCertificationPipeline::Stage::Certified && cert->outcome()) {
        certified = *cert->outcome();
        certified->sfen = TsumePositionOps::canonicalProblemSfen(certified->sfen);
        if (certified->sfen.isEmpty() || certified->pv.size() != m_settings.targetMoves
            || !TsumePositionOps::validateMateLine(certified->sfen, certified->pv).valid) {
            qCWarning(lcAnalysis) << "Discarding a certified position that is not a valid mate line";
            certified.reset();
        }
    }

    if (certified) {
        const auto& out = *certified;
        if (!m_beam.isFound(out.sfen) && !m_beam.isSimilarToAccepted(out.sfen, out.pv)) {
            m_beam.addFound(FoundPosition{out.sfen, out.pv, out.removedPieces, out.queries, out.spentMs});
            emit positionFound(out.sfen, out.pv, out.removedPieces, out.queries);

            if (m_settings.excludeSimilar && out.pv.size() >= 9) m_beam.removeParentOf(out.sfen, out.pv);
            if (!m_settings.checkpointPath.isEmpty()) saveCheckpointNow();
        }
    } else {
        ++m_beam.stats().certifiedRejected;
        if (cert->rejectionReason() == TsumeCertificationPipeline::RejectionReason::Inconclusive) {
            ++m_beam.stats().certifiedInconclusive;
        }
        if (cert->rejectionReason() == TsumeCertificationPipeline::RejectionReason::Multiple && cert->cookInfo()) {
            const TsumeCertificationPipeline::CookInfo& cook = *cert->cookInfo();
            if (m_settings.enableImmuneFilter) {
                const QString token = m_immuneLib.learnFromLine(cert->candidateSfen(), cook.path,
                                                                cook.mainMove, cook.cookMove);
                if (!token.isEmpty()) emit immuneEpitopeLearned(token);
            }
            if (cook.ply == 0 || allowTrim) {
                m_beam.addToRepairQueue(cert->candidateSfen(), {cook.path, cook.mainMove, cook.cookMove},
                                        m_settings.targetMoves);
            }
        }
        if (allowTrim
            && (cert->rejectionReason() == TsumeCertificationPipeline::RejectionReason::Multiple
                || cert->rejectionReason() == TsumeCertificationPipeline::RejectionReason::Surplus)) {
            m_beam.enqueueTrims(cert->candidateSfen(), QStringLiteral("cert_trim_repair"), 2);
        }
    }
    scheduleStep();
}

// ============================================================
// 進捗・チェックポイント保存／復元・終了
// ============================================================

qint64 TsumeRetrogradeGenerator::elapsedMs() const
{
    return m_beam.stats().accumulatedElapsedMs + (m_sessionTimer.isValid() ? m_sessionTimer.elapsed() : 0);
}

TsumeRetrogradeGenerator::Progress TsumeRetrogradeGenerator::progress() const
{
    Progress p;
    if (std::holds_alternative<StateIngesting>(m_state)) {
        p.phase = QStringLiteral("loading");
    } else if (const auto* cert = std::get_if<StateCertifying>(&m_state)) {
        p.phase = QStringLiteral("certifying");
        if (cert->certifier) {
            p.certifierStage = TsumeCertificationPipeline::stageName(cert->certifier->stage());
            p.certifierQueries = cert->certifier->queries();
            p.trimIndex = cert->certifier->trimIndex();
            p.trimTotal = cert->certifier->trimTotal();
        }
    } else if (std::holds_alternative<StateFirstMoveChecking>(m_state)) {
        p.phase = QStringLiteral("checking_first");
    } else if (const auto* eval = std::get_if<StateEvaluating>(&m_state); eval && eval->item.fromRepair) {
        p.phase = QStringLiteral("repairing");
    } else {
        p.phase = QStringLiteral("growing");
    }
    const TsumeRetrogradeBeam::Stats& stats = m_beam.stats();
    p.maxPliesReached = stats.maxPliesReached;
    p.frontierNodes = m_beam.frontierNodeCount();
    p.repairQueueSize = m_beam.repairQueueSize();
    p.pendingCertifySize = m_beam.pendingCertifySize();
    p.generatedCandidates = stats.generatedCandidates;
    p.engineQueries = stats.engineQueries;
    p.found = static_cast<int>(m_beam.foundPositions().size());
    p.certifiedRejected = stats.certifiedRejected;
    p.certifiedInconclusive = stats.certifiedInconclusive;
    p.repairSucceeded = stats.repairSucceeded;
    p.engineRestarts = stats.engineRestarts;
    p.immuneSkipped = m_immuneSkipped;
    p.immuneEpitopes = m_immuneLib.size();
    p.elapsedMs = elapsedMs();
    return p;
}

void TsumeRetrogradeGenerator::onProgressTimer()
{
    if (!m_running) return;
    emit progressUpdated(progress());
}

void TsumeRetrogradeGenerator::onCheckpointTimer()
{
    if (!m_running) return;
    saveCheckpointAsync();
}

QJsonObject TsumeRetrogradeGenerator::buildCheckpointJson() const
{
    QJsonObject root = TsumeRetrogradeCheckpoint::begin(m_settings);

    std::optional<TsumeRetrogradeBeam::EvalItem> inFlight;
    if (const auto* checking = std::get_if<StateFirstMoveChecking>(&m_state);
        checking && !checking->check.sfen().isEmpty()) {
        inFlight = TsumeRetrogradeBeam::EvalItem{
            checking->check.sfen(), QStringLiteral("resumed_first_check"),
            checking->check.metrics().plies, checking->check.fromRepair()};
    } else if (const auto* eval = std::get_if<StateEvaluating>(&m_state);
               eval && !eval->item.sfen.isEmpty() && (m_engine->isQuerying() || m_localRunner.isRunning())) {
        inFlight = eval->item;
    }
    TsumeRetrogradeBeamSerializer::writeJson(m_beam, root, elapsedMs(), inFlight);
    root[QStringLiteral("strict_cache")] = m_strictCache.toJson();
    if (!m_immuneLib.isEmpty()) {
        root[QStringLiteral("immune_epitopes")] = QJsonArray::fromStringList(m_immuneLib.exportSerialized(512));
    }

    const TsumeCertificationPipeline* activeCert = nullptr;
    bool allowTrim = true;
    if (const auto* cert = std::get_if<StateCertifying>(&m_state)) {
        activeCert = cert->certifier.get();
        allowTrim = cert->allowTrim;
    } else if (m_resumedCertifier) {
        activeCert = m_resumedCertifier.get();
        allowTrim = m_resumedCertifierAllowTrim;
    }
    if (activeCert && !activeCert->isDone()) {
        root[QStringLiteral("active_certifier")] = activeCert->toJson();
        root[QStringLiteral("active_certifier_allow_trim")] = allowTrim;
    }
    return root;
}

void TsumeRetrogradeGenerator::saveCheckpointAsync()
{
    if (!m_running || !canSaveCheckpoint() || m_checkpointWatcher.isRunning()) return;
    const QString path = m_settings.checkpointPath;
    const QJsonObject snapshot = buildCheckpointJson();
    m_asyncCheckpointPath = path;
    m_asyncCheckpointGen = m_generation;
    m_checkpointWatcher.setFuture(QtConcurrent::run([path, snapshot]() {
        return TsumeRetrogradeCheckpoint::save(path, snapshot);
    }));
}

void TsumeRetrogradeGenerator::waitForAsyncCheckpoint()
{
    if (m_checkpointWatcher.isRunning()) {
        m_checkpointWatcher.waitForFinished();
    }
}

void TsumeRetrogradeGenerator::onAsyncCheckpointFinished()
{
    const bool ok = m_checkpointWatcher.future().isValid() ? m_checkpointWatcher.result() : false;
    if (ok && m_running && m_asyncCheckpointGen == m_generation && !m_asyncCheckpointPath.isEmpty()) {
        emit checkpointSaved(m_asyncCheckpointPath);
    }
}

bool TsumeRetrogradeGenerator::saveCheckpointNow(QString* errorMessage)
{
    if (m_settings.checkpointPath.isEmpty()) return false;
    waitForAsyncCheckpoint();
    if (!TsumeRetrogradeCheckpoint::save(m_settings.checkpointPath, buildCheckpointJson(), errorMessage)) return false;
    emit checkpointSaved(m_settings.checkpointPath);
    return true;
}

bool TsumeRetrogradeGenerator::loadCheckpointFile(const QString& path, QString* errorMessage)
{
    const std::optional<QJsonObject> root = TsumeRetrogradeCheckpoint::load(path, m_settings, errorMessage);
    if (!root) return false;

    TsumeRetrogradeBeamSerializer::readJson(m_beam, *root);
    m_strictCache.loadJson(root->value(QStringLiteral("strict_cache")).toArray());
    for (const auto& ep : root->value(QStringLiteral("immune_epitopes")).toArray()) {
        m_immuneLib.addSerialized(ep.toString());
    }
    m_resumedCertifierAllowTrim = root->value(QStringLiteral("active_certifier_allow_trim")).toBool(true);

    if (root->contains(QStringLiteral("active_certifier"))) {
        m_resumedCertifier = TsumeCertificationPipeline::fromJson(
            root->value(QStringLiteral("active_certifier")).toObject(), certifierPolicy(), &m_strictCache);
    }
    return true;
}

void TsumeRetrogradeGenerator::finishRun(bool stopped)
{
    if (!m_running) return;
    if (canSaveCheckpoint()) saveCheckpointNow();
    ++m_generation;
    m_running = false;
    m_stepTimer.stop();
    m_progressTimer.stop();
    m_checkpointTimer.stop();
    m_localRunner.cancelAndWait();
    waitForAsyncCheckpoint();
    m_engine->shutdown();
    emit progressUpdated(progress());
    emit finished(stopped);
}

void TsumeRetrogradeGenerator::failRun(const QString& message)
{
    if (!m_running) return;
    if (canSaveCheckpoint()) saveCheckpointNow();
    ++m_generation;
    m_running = false;
    m_stepTimer.stop();
    m_progressTimer.stop();
    m_checkpointTimer.stop();
    m_localRunner.cancelAndWait();
    waitForAsyncCheckpoint();
    m_engine->shutdown();
    emit errorOccurred(message);
    emit finished(false);
}
