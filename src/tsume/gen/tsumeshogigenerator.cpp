/// @file tsumeshogigenerator.cpp
/// @brief 詰将棋局面の自動生成の実装

#include "tsumeshogigenerator.h"

#include "asyncmatebackend.h"
#include "logcategories.h"
#include "tsumegeneratorlimits.h"
#include "tsumemateengineclient.h"

namespace {
/// プログレス更新間隔(ms)
constexpr int kProgressIntervalMs = 500;
/// 1回のバッチで集める候補局面数（候補はエンジン探索に比べ十分軽く作れるので少量でよい）
constexpr int kBatchSize = 8;
/// 1回のバッチで生成する局面数の上限（候補が集まらなくても進捗を返す）
constexpr int kBatchMaxGenerated = 2000;
/// ワーカースレッドでの事前選別の時間上限。2026-09-25 の計測では 100ms で時間切れは 4000 局面中 0
constexpr TsumeLocalSolver::ScreenLimits kScreenLimits{100, 100, 2};
} // namespace

TsumeshogiGenerator::TsumeshogiGenerator(QObject* parent)
    : QObject(parent)
{
    connect(&m_progressTimer, &QTimer::timeout, this, &TsumeshogiGenerator::onProgressTimerTimeout);
    m_batchTask.connectFinished(this, &TsumeshogiGenerator::onBatchReady);
}

TsumeshogiGenerator::~TsumeshogiGenerator()
{
    stop();
    m_batchTask.cancelAndWait();
}

TsumeshogiGenerator::Settings TsumeshogiGenerator::Settings::normalized() const
{
    using Limits = TsumeGeneratorLimits;
    Settings result = *this;
    result.targetMoves = Limits::oddTargetMoves(targetMoves);
    result.timeoutMs = qBound(Limits::kMinTimeoutSec * 1000, timeoutMs, Limits::kMaxTimeoutSec * 1000);
    result.maxPositionsToFind = qBound(0, maxPositionsToFind, Limits::kMaxPositions);
    result.posGenSettings.maxAttackPieces =
        qBound(Limits::kMinAttackPieces, posGenSettings.maxAttackPieces, Limits::kMaxAttackPieces);
    result.posGenSettings.maxDefendPieces = qBound(0, posGenSettings.maxDefendPieces, Limits::kMaxDefendPieces);
    result.posGenSettings.attackRange =
        qBound(Limits::kMinAttackRange, posGenSettings.attackRange, Limits::kMaxAttackRange);
    return result;
}

void TsumeshogiGenerator::start(const Settings& settings)
{
    if (m_running) return;

    m_settings = settings.normalized();
    m_useBuiltin = m_settings.enginePath.isEmpty();
    m_running = true;
    m_generatedCount = 0;
    m_foundCount = 0;
    m_foundSfens.clear();
    m_verificationRejected = 0;
    m_verificationInconclusive = 0;
    m_screenUnknownCount = 0;
    emit verificationStatsUpdated(0, 0);

    createClient();
    TsumeMateEngineClient::Config config = m_useBuiltin
        ? TsumeMateEngineClient::Config::forBuiltin()
        : TsumeMateEngineClient::Config{};
    if (!m_useBuiltin) {
        config.enginePath = m_settings.enginePath;
        config.engineName = m_settings.engineName;
    }
    // 外部 USI 時は TsumeMateEngineClient が requiredOptions()（最短手順・不成・1スレッド）を適用して起動する。
    // 起動できなかったときは、戻った後に onEngineError で届く。
    m_client->start(config);
}

void TsumeshogiGenerator::createClient()
{
    m_client = new TsumeMateEngineClient(this);
    m_backend = new MateEngineClientBackend(m_client, m_useBuiltin, m_client);
    m_driver = new AsyncMateQueryDriver(m_backend, m_client, AsyncMateQueryDriver::TimeoutPolicy::Abort);
    connect(m_client, &TsumeMateEngineClient::ready, this, &TsumeshogiGenerator::onEngineReady);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &TsumeshogiGenerator::onEngineError);
    connect(m_driver, &AsyncMateQueryDriver::queryStarted, this, &TsumeshogiGenerator::onQueryStarted);
    connect(m_driver, &AsyncMateQueryDriver::finished, this, &TsumeshogiGenerator::onCandidateFinished);
    connect(m_driver, &AsyncMateQueryDriver::unsupported, this, &TsumeshogiGenerator::onUnsupported);
    connect(m_driver, &AsyncMateQueryDriver::timedOut, this, &TsumeshogiGenerator::onNoResponse);
}

void TsumeshogiGenerator::onEngineReady()
{
    if (!m_running) return;
    m_positionQueue.clear();
    m_waitingForPositions = false;

    m_elapsedTimer.start();
    m_progressTimer.start(kProgressIntervalMs);
    emit searchPhaseStarted();

    // 空のキューを生成待ちにしてから、最初のバッチ生成を始める（完了で最初の候補を調べる）
    startNextCandidate();
}

void TsumeshogiGenerator::stop()
{
    if (!m_running) return;
    finish();
}

void TsumeshogiGenerator::finish()
{
    cleanup();
    emit finished();
}

// ============================================================
// 候補
// ============================================================

void TsumeshogiGenerator::startNextCandidate()
{
    if (!m_running) return;

    // キューが空ならバッチ生成の完了を待つ
    if (m_positionQueue.isEmpty()) {
        m_waitingForPositions = true;
        if (!m_batchTask.isPending()) startBatchGeneration();
        return;
    }

    const QString sfen = m_positionQueue.takeFirst();
    // キューが少なくなったら次のバッチ生成を先に始める
    if (m_positionQueue.size() < 2 && !m_batchTask.isPending()) startBatchGeneration();

    TsumeCertificationPipeline::Policy policy = TsumeCertificationPipeline::Policy::candidate(
        m_settings.targetMoves, m_settings.timeoutMs, m_settings.allowFinalMoveAlternatives);
    if (m_useBuiltin) {
        policy.withBuiltinDriver(m_settings.targetMoves);
        policy.rules.strictMinLength = true;
    }
    m_job = std::make_unique<TsumeCertificationPipeline>(sfen, policy);
    m_jobRejectedReported = 0;
    m_jobInconclusiveReported = 0;
    m_driver->run(m_job.get());
}

void TsumeshogiGenerator::onQueryStarted()
{
    if (!m_job) return;
    reportCandidateStats();
    switch (m_job->stage()) {
    case TsumeCertificationPipeline::Stage::TrimProbe:
        emit trimmingProgress(m_job->trimIndex() + 1, m_job->trimTotal());
        break;
    case TsumeCertificationPipeline::Stage::VerifyBase:
    case TsumeCertificationPipeline::Stage::VerifyTrimmed:
        emit verificationProgress(m_job->verificationQueries());
        break;
    case TsumeCertificationPipeline::Stage::CheckBase:
    case TsumeCertificationPipeline::Stage::Certified:
    case TsumeCertificationPipeline::Stage::Rejected:
        break;
    }
}

void TsumeshogiGenerator::onCandidateFinished()
{
    if (!m_job) return;
    reportCandidateStats();
    const std::unique_ptr<TsumeCertificationPipeline> job = std::move(m_job);
    if (job->outcome()) publish(*job->outcome());
    if (!m_running) return;
    // 検査・除去まで進んだ候補を終えたら、表示を探索に戻す
    if (job->passedLengthCheck()) emit searchPhaseStarted();

    if (m_settings.maxPositionsToFind > 0 && m_foundCount >= m_settings.maxPositionsToFind) {
        emit progressUpdated(m_generatedCount, m_foundCount, m_elapsedTimer.elapsed());
        finish();
        return;
    }
    emit progressUpdated(m_generatedCount, m_foundCount, m_elapsedTimer.elapsed());
    startNextCandidate();
}

void TsumeshogiGenerator::reportCandidateStats()
{
    const int rejected = m_job->rejectedCount() - m_jobRejectedReported;
    const int inconclusive = m_job->inconclusiveCount() - m_jobInconclusiveReported;
    if (rejected == 0 && inconclusive == 0) return;
    m_jobRejectedReported += rejected;
    m_jobInconclusiveReported += inconclusive;
    m_verificationRejected += rejected;
    m_verificationInconclusive += inconclusive;
    emit verificationStatsUpdated(m_verificationRejected, m_verificationInconclusive);
}

void TsumeshogiGenerator::publish(const TsumeCertificationPipeline::Outcome& outcome)
{
    // 除去により異なる候補が同じ最小局面に収束することがあるため重複を除く
    if (m_foundSfens.contains(outcome.sfen)) return;
    m_foundSfens.insert(outcome.sfen);
    ++m_foundCount;
    emit positionFound(outcome.sfen, outcome.pv);
}

// ============================================================
// エンジンの異常
// ============================================================

void TsumeshogiGenerator::onUnsupported()
{
    if (!m_running) return;
    cleanup();
    emit errorOccurred(tr("エンジンが詰み探索に対応していません。"));
    emit finished();
}

void TsumeshogiGenerator::onNoResponse()
{
    // stop にも応答しない → エンジンが固まっているとみなして生成を中止する
    if (!m_running) return;
    cleanup();
    emit errorOccurred(tr("エンジンが応答しないため生成を中止しました。"));
    emit finished();
}

void TsumeshogiGenerator::onEngineError(const QString& message)
{
    // 探索中のエンジン異常（プロセス異常終了など）→ 生成を終える
    if (!m_running) return;
    cleanup();
    emit errorOccurred(message);
    emit finished();
}

void TsumeshogiGenerator::onProgressTimerTimeout()
{
    emit progressUpdated(m_generatedCount, m_foundCount, m_elapsedTimer.elapsed());
}

void TsumeshogiGenerator::cleanup()
{
    // 生成の結果のまとめ（事前選別が時間切れで判定できずに通した局面の数は、選別の時間の調整の目安）
    if (m_running) {
        qCInfo(lcAnalysis).noquote() << "tsume generation ended: generated" << m_generatedCount << "found" << m_foundCount
                                     << "screening unknown" << m_screenUnknownCount << "rejected" << m_verificationRejected
                                     << "inconclusive" << m_verificationInconclusive;
    }
    m_running = false;
    m_useBuiltin = false;
    // 上限到達・エラーでも先行生成を中止する（協調キャンセル＋世代無効化）
    m_batchTask.cancel();
    m_progressTimer.stop();

    if (m_driver) m_driver->cancel();
    m_job.reset();
    if (m_client) {
        m_client->shutdown();
        // シグナル処理中（エンジン応答・エラー通知）に呼ばれることがあるため切断してから遅延削除する
        disconnect(m_client, nullptr, this, nullptr);
        if (m_driver) disconnect(m_driver, nullptr, this, nullptr);
        m_client->deleteLater();
        m_client = nullptr;
        m_backend = nullptr;
        m_driver = nullptr;
    }

    m_positionQueue.clear();
    m_foundSfens.clear();
    m_waitingForPositions = false;
}

// ============================================================
// バッチ生成
// ============================================================

void TsumeshogiGenerator::startBatchGeneration()
{
    if (m_batchTask.isPending()) return;

    const auto settings = m_settings.posGenSettings;
    const int targetMoves = m_settings.targetMoves;

    // UI をブロックしないようワーカースレッドで生成し、内蔵探索で候補だけを残す。
    m_batchTask.start(
        [settings, targetMoves](CancelFlag cancelFlag) {
            TsumeshogiPositionGenerator posGen;
            posGen.setSettings(settings);
            return TsumeLocalSolver::screenBatch([&posGen]() { return posGen.generate(); },
                                                 targetMoves, kBatchSize, kBatchMaxGenerated,
                                                 kScreenLimits, cancelFlag);
        },
        []() { return TsumeLocalSolver::ScreenBatch{}; });
}

void TsumeshogiGenerator::onBatchReady()
{
    const std::optional<TsumeLocalSolver::ScreenBatch> batch = m_batchTask.takeResult();
    if (!m_running || !batch) return;

    m_generatedCount += batch->generated;
    m_positionQueue.append(batch->candidates);
    m_screenUnknownCount += batch->unknown;
    if (batch->multipleFirstMoves > 0) {
        // 内蔵探索で2つ以上の詰む初手が見つかった局面は余詰として除外済み
        m_verificationRejected += batch->multipleFirstMoves;
        emit verificationStatsUpdated(m_verificationRejected, m_verificationInconclusive);
    }
    emit progressUpdated(m_generatedCount, m_foundCount, m_elapsedTimer.elapsed());

    // キュー空待ちだった場合は再開
    if (m_waitingForPositions && !m_job) {
        m_waitingForPositions = false;
        startNextCandidate();
    }
}
