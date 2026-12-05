/// @file tsumeretrogradegenerator.cpp
/// @brief 詰み局面からの逆算・盤面編集・余詰リペア・多層ビームサーチによる長手数詰将棋自動生成器の実装

#include "tsumeretrogradegenerator.h"

#include "boundedfile.h"
#include "logcategories.h"
#include "tsumegeneratorlimits.h"
#include "tsumelocalscreen.h"
#include "tsumelocalsolver.h"
#include "tsumematequerylink.h"
#include "tsumepositionops.h"
#include "tsumeretrogradecheckpoint.h"
#include "tsumeretrogradeops.h"

#include <QFile>
#include <QJsonArray>
#include <QtConcurrent>

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

namespace {
constexpr int kProgressIntervalMs = 1000;
constexpr std::size_t kMaxFastCacheEntries = 100000;
constexpr std::size_t kMaxStrictCacheEntries = 200000;
/// エンジンに問い合わせずに続けて評価する候補の数と時間の上限（超えたらイベントループへ戻る）
constexpr int kMaxLocalEvalsPerSlice = 48;
constexpr int kMaxLocalEvalSliceMs = 40;
/// 種局面・除外を1回に取り込む時間（多いときに GUI を止めないよう、間にイベントを処理する）
constexpr qint64 kIngestSliceMs = 30;

/// 行の " moves " の後ろの手の数
qint64 countMoveWords(QStringView line)
{
    const qsizetype movesIdx = line.indexOf(QLatin1String(" moves "));
    if (movesIdx < 0) return 0;
    qint64 count = 0;
    bool inWord = false;
    for (const QChar ch : line.sliced(movesIdx + 7)) {
        const bool space = ch.isSpace();
        if (!space && !inWord) ++count;
        inWord = !space;
    }
    return count;
}
} // namespace

TsumeRetrogradeGenerator::Settings TsumeRetrogradeGenerator::Settings::normalized() const
{
    using Limits = TsumeGeneratorLimits;
    Settings out = *this;
    out.targetMoves = Limits::oddTargetMoves(targetMoves);
    out.maxPositionsToFind = qBound(0, maxPositionsToFind, Limits::kMaxPositions);
    out.beamWidth = qBound(Limits::kMinBeamWidth, beamWidth, Limits::kMaxBeamWidth);
    out.branchFactor = qBound(Limits::kMinBranchFactor, branchFactor, Limits::kMaxBranchFactor);
    out.maxAttackPieces = qBound(Limits::kMinAttackPieces, maxAttackPieces, Limits::kMaxRetroAttackPieces);
    out.maxDefendPieces = qBound(0, maxDefendPieces, Limits::kMaxRetroDefendPieces);
    out.maxTotalBoardPieces = qBound(Limits::kMinTotalBoardPieces, maxTotalBoardPieces, Limits::kMaxTotalBoardPieces);
    out.stepTimeoutMs = qBound(Limits::kMinStepTimeoutMs, stepTimeoutMs, Limits::kMaxStepTimeoutMs);
    out.verifyQueryTimeoutMs =
        qBound(Limits::kMinVerifyQueryTimeoutMs, verifyQueryTimeoutMs, Limits::kMaxVerifyQueryTimeoutMs);
    out.verifyBudgetMs = qBound<qint64>(static_cast<qint64>(Limits::kMinVerifyBudgetSec) * 1000LL, verifyBudgetMs,
                                        static_cast<qint64>(Limits::kMaxVerifyBudgetSec) * 1000LL);
    out.engineHashMb = qBound(0, engineHashMb, Limits::kMaxEngineHashMb);
    out.engineThreads = qBound(0, engineThreads, Limits::kMaxEngineThreads);
    out.checkpointIntervalSec =
        qBound(Limits::kMinCheckpointIntervalSec, checkpointIntervalSec, Limits::kMaxCheckpointIntervalSec);
    return out;
}

TsumeRetrogradeGenerator::TsumeRetrogradeGenerator(QObject* parent)
    : QObject(parent)
    , m_engine(new TsumeMateQueryLink(this))
    , m_localSolver(std::make_unique<TsumeLocalSolver>())
    , m_cancelFlag(makeCancelFlag())
    , m_strictCache(kMaxStrictCacheEntries)
{
    connect(m_engine, &TsumeMateQueryLink::ready, this, &TsumeRetrogradeGenerator::onEngineReady);
    connect(m_engine, &TsumeMateQueryLink::aboutToAsk, this, &TsumeRetrogradeGenerator::onQuerySent);
    connect(m_engine, &TsumeMateQueryLink::answered, this, &TsumeRetrogradeGenerator::onOracleAnswered);
    connect(m_engine, &TsumeMateQueryLink::unsupported, this, &TsumeRetrogradeGenerator::onEngineUnsupported);
    connect(m_engine, &TsumeMateQueryLink::timedOut, this, &TsumeRetrogradeGenerator::onOracleTimedOut);
    connect(m_engine, &TsumeMateQueryLink::unresponsive, this, &TsumeRetrogradeGenerator::onEngineUnresponsive);
    connect(m_engine, &TsumeMateQueryLink::errorOccurred, this, &TsumeRetrogradeGenerator::onOracleError);
    m_stepTimer.setSingleShot(true);
    connect(&m_stepTimer, &QTimer::timeout, this, &TsumeRetrogradeGenerator::onStepTimer);
    connect(&m_progressTimer, &QTimer::timeout, this, &TsumeRetrogradeGenerator::onProgressTimer);
    connect(&m_checkpointTimer, &QTimer::timeout, this, &TsumeRetrogradeGenerator::onCheckpointTimer);
    connect(&m_checkpointWatcher, &QFutureWatcher<bool>::finished,
            this, &TsumeRetrogradeGenerator::onAsyncCheckpointFinished);
}

TsumeRetrogradeGenerator::~TsumeRetrogradeGenerator()
{
    ++m_generation;
    if (m_cancelFlag) m_cancelFlag->store(true, std::memory_order_relaxed);
    m_stepTimer.stop();
    m_progressTimer.stop();
    m_checkpointTimer.stop();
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

TsumeStrictCertifier::Settings TsumeRetrogradeGenerator::certifierSettings() const
{
    TsumeStrictCertifier::Settings cs;
    cs.targetMoves = m_settings.targetMoves;
    cs.totalBudgetMs = m_settings.verifyBudgetMs;
    cs.queryMaxMs = m_settings.verifyQueryTimeoutMs;
    cs.allowFinalMoveAlternatives = m_settings.allowFinalMoveAlternatives;
    cs.requireNoSurplus = m_settings.requireNoSurplus;
    cs.strictMinLength = m_settings.strictMinLength;
    cs.maxVisitedNodes = 200000;
    cs.maxCacheEntries = static_cast<int>(kMaxStrictCacheEntries);
    return cs;
}

std::optional<QStringList> TsumeRetrogradeGenerator::readInputLines(const QString& path, QString* errorString)
{
    QByteArray bytes;
    const BoundedFile::Result res = BoundedFile::read(path, BoundedFile::kMaxCollectionBytes, bytes);
    if (res != BoundedFile::Result::Ok) {
        if (errorString) *errorString = BoundedFile::describe(res, path, BoundedFile::kMaxCollectionBytes);
        return std::nullopt;
    }
    const QString text = QString::fromUtf8(bytes);
    const QStringView view(text);
    QStringList lines;
    qint64 moveCount = 0;
    qsizetype pos = 0;
    while (pos <= view.size()) {
        const qsizetype nl = view.indexOf(QLatin1Char('\n'), pos);
        QStringView raw = (nl < 0) ? view.sliced(pos) : view.sliced(pos, nl - pos);
        QStringView trimmed = raw.trimmed();
        if (trimmed.startsWith(QChar(0xfeff))) trimmed = trimmed.sliced(1).trimmed();
        if (!trimmed.isEmpty() && !trimmed.startsWith(QLatin1Char('#'))) {
            // 行ごとに局面を調べ、手順から類似作のキーを作るので、行と手の数に上限を置く
            // （黙って読み捨てると、除外したはずの局面を生成してしまうので、読まずに失敗にする）
            if (lines.size() >= TsumeGeneratorLimits::kMaxInputLines) {
                if (errorString) {
                    *errorString = tr("局面の行が多すぎます（%1 行まで）。").arg(TsumeGeneratorLimits::kMaxInputLines);
                }
                return std::nullopt;
            }
            moveCount += countMoveWords(trimmed);
            if (moveCount > TsumeGeneratorLimits::kMaxInputMoves) {
                if (errorString) {
                    *errorString = tr("手順の手が多すぎます（合わせて %1 手まで）。")
                                       .arg(TsumeGeneratorLimits::kMaxInputMoves);
                }
                return std::nullopt;
            }
            lines.append(trimmed.toString());
        }
        if (nl < 0) break;
        pos = nl + 1;
    }
    return lines;
}

bool TsumeRetrogradeGenerator::start(const Settings& settings)
{
    if (m_running) return false;
    ++m_generation;
    waitForAsyncCheckpoint();
    m_settings = settings.normalized();
    m_stopping = false;
    m_mode = ActiveMode::Idle;
    m_cancelFlag = makeCancelFlag();
    m_localSolver = std::make_unique<TsumeLocalSolver>();
    m_activeCertifierAllowTrim = true;

    m_beam.reset(beamConfig());
    m_firstCheck.reset();
    m_activeCertifier.reset();
    m_fastCacheOrder.clear();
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
    // 種局面（新しい生成だけ）・エクソンドナー・既出の除外対象（SFEN / SFEN moves PV）は driveNext() で取り込む。
    // 除外は種局面・再開フロンティアを作った後に適用し、既消化親種も外す
    m_ingestStage = m_settings.resumeFromCheckpoint ? IngestStage::Donors : IngestStage::Seeds;
    m_ingestIndex = 0;

    m_running = true;
    m_sessionTimer.start();
    m_progressTimer.start(kProgressIntervalMs);
    if (!m_settings.checkpointPath.isEmpty()) {
        m_checkpointTimer.start(m_settings.checkpointIntervalSec * 1000);
    }

    TsumeMateQueryLink::Options engineOptions;
    engineOptions.enginePath = m_settings.enginePath;
    engineOptions.engineName = m_settings.engineName;
    engineOptions.hashMb = m_settings.engineHashMb;
    engineOptions.threads = m_settings.engineThreads;
    engineOptions.requireShortestMate = m_settings.strictMinLength;
    m_engine->start(engineOptions);
    return true;
}

void TsumeRetrogradeGenerator::stop()
{
    if (!m_running || m_stopping) return;
    m_stopping = true;
    finishRun(true);
}

void TsumeRetrogradeGenerator::addExcludeLine(const QString& raw)
{
    m_beam.addExcludeLine(raw);
}

void TsumeRetrogradeGenerator::addSeedLine(const QString& raw)
{
    m_beam.addSeedLine(raw);
}

void TsumeRetrogradeGenerator::addDonorLine(const QString& raw)
{
    m_beam.addDonorLine(raw);
}

void TsumeRetrogradeGenerator::addImmuneEpitope(const QString& token)
{
    if (m_settings.enableImmuneFilter) m_immuneLib.addSerialized(token);
}

bool TsumeRetrogradeGenerator::ingestInputs()
{
    QElapsedTimer slice;
    slice.start();
    while (m_ingestStage != IngestStage::Done) {
        const QStringList* lines = nullptr;
        switch (m_ingestStage) {
        case IngestStage::Seeds: lines = &m_settings.seedSfens; break;
        case IngestStage::Donors: lines = &m_settings.donorLines; break;
        case IngestStage::Excludes: lines = &m_settings.excludeLines; break;
        case IngestStage::Done: return true;
        }
        if (m_ingestIndex < lines->size()) {
            const QString& line = lines->at(m_ingestIndex++);
            if (m_ingestStage == IngestStage::Seeds) m_beam.addSeedLine(line);
            else if (m_ingestStage == IngestStage::Donors) m_beam.addDonorLine(line);
            else m_beam.addExcludeLine(line);
            if (slice.elapsed() >= kIngestSliceMs) return false;
            continue;
        }
        // 種局面が無い（使えない）ときは、0手の詰み局面から始める
        if (m_ingestStage == IngestStage::Seeds && m_beam.isEmpty()) {
            m_beam.enqueueEndingSeeds(std::max(6, m_settings.beamWidth));
        }
        if (m_ingestStage == IngestStage::Seeds) m_ingestStage = IngestStage::Donors;
        else if (m_ingestStage == IngestStage::Donors) m_ingestStage = IngestStage::Excludes;
        else m_ingestStage = IngestStage::Done;
        m_ingestIndex = 0;
    }
    return true;
}

bool TsumeRetrogradeGenerator::canSaveCheckpoint() const
{
    return !m_settings.checkpointPath.isEmpty() && m_ingestStage != IngestStage::Seeds;
}

void TsumeRetrogradeGenerator::onEngineReady()
{
    if (!m_running) return;
    scheduleStep();
}

void TsumeRetrogradeGenerator::restartEngineForRecovery()
{
    ++m_beam.stats().engineRestarts;
    m_engine->restartForRecovery(m_beam.stats().engineRestarts);
}

void TsumeRetrogradeGenerator::onEngineUnresponsive()
{
    if (!m_running) return;
    failRun(tr("エンジンが連続して応答しないため生成を中止しました。"));
}

void TsumeRetrogradeGenerator::scheduleStep()
{
    if (!m_running || !m_engine->isReady() || m_engine->isAwaitingAnswer()) return;
    if (!m_stepTimer.isActive()) m_stepTimer.start(0);
}

void TsumeRetrogradeGenerator::onStepTimer()
{
    driveNext();
}

void TsumeRetrogradeGenerator::driveNext()
{
    if (!m_running || !m_engine->isReady() || m_engine->isAwaitingAnswer()) return;

    // 目標件数に達していれば完了
    if (m_settings.maxPositionsToFind > 0
        && static_cast<int>(m_beam.foundPositions().size()) >= m_settings.maxPositionsToFind) {
        finishRun(false);
        return;
    }

    // 0. 種局面・除外を取り込み終えるまでは候補を調べない（多いときは、間にイベントを処理しながら取り込む）
    if (!ingestInputs()) {
        scheduleStep();
        return;
    }

    // 1. 進行中の厳密証明ジョブがあれば最優先
    if (m_activeCertifier) {
        m_mode = ActiveMode::Certifying;
        stepCertifier();
        return;
    }

    // 2. 厳密証明待ち候補があれば開始
    if (const auto pending = m_beam.takePendingCertify()) {
        beginCertification(*pending);
        return;
    }

    // 3. 進行中の軽量初手余詰チェックがあれば続行
    if (m_firstCheck) {
        m_mode = ActiveMode::FirstMoveCheck;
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

    // 5. 評価キューから候補を取り出して評価（キャッシュ／内蔵 Hayanagi プレスクリーニング優先）
    evaluateQueuedCandidates();
}

void TsumeRetrogradeGenerator::beginCertification(const TsumeRetrogradeBeam::PendingCertifyItem& item)
{
    m_activeCertifier = std::make_unique<TsumeStrictCertifier>(item.sfen, certifierSettings());
    m_activeCertifierAllowTrim = item.allowTrimOnReject;
    m_activeCertifier->attachSharedCache(&m_strictCache);
    m_mode = ActiveMode::Certifying;
    // 成長フェーズの時間付き探索の置換表残骸を持ち越さないようリセットする
    m_engine->resetHashIfDirty();
    if (!m_settings.checkpointPath.isEmpty()) saveCheckpointAsync();
    stepCertifier();
}

void TsumeRetrogradeGenerator::evaluateQueuedCandidates()
{
    QElapsedTimer sliceTimer;
    sliceTimer.start();
    int localProcessed = 0;
    while (m_beam.hasEvalItems()) {
        m_activeEval = m_beam.takeEvalItem();

        // エンジンに問い合わせずに分かる答え（判定済み、または内蔵探索で求めた詰み手順）
        std::optional<MateAnswer> answer;
        if (const MateAnswer* cached = cachedAnswer(m_activeEval.sfen)) {
            answer = *cached;
        } else {
            MateAnswer localAnswer;
            const TsumeLocalScreen::Outcome screen = m_localSolver->screenForRetrograde(
                m_activeEval.sfen, m_settings.targetMoves, m_activeEval.minDesiredPlies,
                m_beam.stats().maxPliesReached, m_activeEval.fromRepair, m_settings.stepTimeoutMs,
                m_beam.rng(), *m_cancelFlag, &localAnswer);
            m_beam.countDraw();
            if (screen == TsumeLocalScreen::Outcome::DeferToEngine) {
                m_mode = ActiveMode::EvalCandidate;
                askEngine(m_activeEval.sfen, m_settings.stepTimeoutMs, false);
                return;
            }
            if (screen == TsumeLocalScreen::Outcome::Solved) {
                insertFastCache(TsumeMateCache::normalizeKey(m_activeEval.sfen), localAnswer);
                answer = localAnswer;
            }
        }

        if (answer) {
            m_mode = ActiveMode::EvalCandidate;
            submitEvalAnswer(*answer);
            if (!m_running || m_engine->isAwaitingAnswer()) return;
            if (m_activeCertifier || m_beam.pendingCertifySize() > 0 || m_firstCheck) {
                scheduleStep();
                return;
            }
        }
        if (++localProcessed >= kMaxLocalEvalsPerSlice || sliceTimer.elapsed() >= kMaxLocalEvalSliceMs) {
            scheduleStep();
            return;
        }
    }
    scheduleStep();
}

void TsumeRetrogradeGenerator::askEngine(const QString& sfen, int limitMs, bool strictInfinite)
{
    // 送れなかった問い合わせは、答えが「不明」だったものとして進める
    if (m_engine->ask(sfen, limitMs, strictInfinite) != TsumeMateQueryLink::AskResult::Sent) {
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

    // 確定応答を適切なキャッシュへ保存（手数なし正規化キーで保存）
    if (answer.kind == MateAnswer::Kind::Mate || answer.kind == MateAnswer::Kind::NoMate) {
        const std::string key = TsumeMateCache::normalizeKey(m_engine->lastQuerySfen());
        // 厳密証明が信じるキャッシュには、詰みなら手順が正しい答えだけを入れる（誤った答えを返すエンジンで汚さない）
        const bool mate = answer.kind == MateAnswer::Kind::Mate;
        if (m_engine->lastQueryWasStrict()
            && (!mate || TsumePositionOps::validateMateLine(m_engine->lastQuerySfen(), answer.pv).valid)) {
            const auto reply = mate ? TsumeMateCache::Reply::Mate : TsumeMateCache::Reply::NoMate;
            m_strictCache.insert(key, TsumeMateCache::Entry{reply, static_cast<int>(answer.pv.size())});
        }
        insertFastCache(key, answer);
    }

    switch (m_mode) {
    case ActiveMode::EvalCandidate:
        submitEvalAnswer(answer);
        break;
    case ActiveMode::FirstMoveCheck:
        submitFirstMoveCheckAnswer(answer);
        break;
    case ActiveMode::Certifying:
        submitCertifierAnswer(answer, elapsedMs);
        break;
    case ActiveMode::Idle:
        break;
    }
    scheduleStep();
}

void TsumeRetrogradeGenerator::onEngineUnsupported()
{
    if (!m_running) return;
    failRun(tr("選択されたエンジンは詰み探索（go mate）に対応していません。"));
}

void TsumeRetrogradeGenerator::onOracleTimedOut()
{
    if (!m_running) return;
    handleQueryUnknownOrTimeout(true);
}

void TsumeRetrogradeGenerator::handleQueryUnknownOrTimeout(bool dueToTimeout)
{
    const qint64 elapsedMs = m_engine->lastQueryElapsedMs();
    const MateAnswer unknown{MateAnswer::Kind::Unknown, {}};

    switch (m_mode) {
    case ActiveMode::EvalCandidate:
        submitEvalAnswer(unknown);
        break;
    case ActiveMode::FirstMoveCheck:
        submitFirstMoveCheckAnswer(unknown);
        break;
    case ActiveMode::Certifying:
        submitCertifierAnswer(unknown, elapsedMs);
        break;
    case ActiveMode::Idle:
        break;
    }

    if (!m_running) return;
    if (dueToTimeout) {
        // askWithin の期限切れ、またはエンジン無応答 → プロセスを再起動して安全に続行
        restartEngineForRecovery();
    } else {
        scheduleStep();
    }
}

void TsumeRetrogradeGenerator::onOracleError(const QString& message)
{
    if (!m_running) return;
    failRun(message.isEmpty() ? tr("エンジンでエラーが発生しました。") : message);
}

void TsumeRetrogradeGenerator::insertFastCache(const std::string& key, const MateAnswer& answer)
{
    const auto it = m_fastCache.find(key);
    if (it != m_fastCache.end()) {
        it->second->second = answer;
        m_fastCacheOrder.splice(m_fastCacheOrder.begin(), m_fastCacheOrder, it->second);
        return;
    }
    while (m_fastCache.size() >= kMaxFastCacheEntries && !m_fastCacheOrder.empty()) {
        m_fastCache.erase(m_fastCacheOrder.back().first);
        m_fastCacheOrder.pop_back();
    }
    m_fastCacheOrder.emplace_front(key, answer);
    m_fastCache.emplace(m_fastCacheOrder.front().first, m_fastCacheOrder.begin());
}

const MateAnswer* TsumeRetrogradeGenerator::cachedAnswer(const QString& sfen) const
{
    const auto it = m_fastCache.find(TsumeMateCache::normalizeKey(sfen));
    if (it == m_fastCache.end()) return nullptr;
    m_fastCacheOrder.splice(m_fastCacheOrder.begin(), m_fastCacheOrder, it->second);
    return &it->second->second;
}

// ============================================================
// 候補の評価
// ============================================================

void TsumeRetrogradeGenerator::submitEvalAnswer(const MateAnswer& answer)
{
    if (answer.kind != MateAnswer::Kind::Mate || answer.pv.isEmpty()) return;

    const auto metrics = TsumeLineMetrics::analyzeLine(m_activeEval.sfen, answer.pv);
    if (!metrics) return;

    const int plies = metrics->plies;
    TsumeRetrogradeBeam::Stats& stats = m_beam.stats();
    if (plies > stats.maxPliesReached) {
        stats.maxPliesReached = std::min(plies, m_settings.targetMoves);
        stats.batchesSinceProgress = 0;
        if (!m_settings.checkpointPath.isEmpty()) saveCheckpointAsync();
    }

    // 目標手数以上に到達した場合
    if (plies >= m_settings.targetMoves) {
        submitTargetCandidate(answer, plies);
        return;
    }

    // 目標手数未満：この手数層のビームに入る見込みがあれば軽量初手余詰チェックを行う
    if (!m_beam.layerAccepts(*metrics)) return;

    // 駒余りが多すぎる局面は厳密モードでは優先度を大きく落とす（ただし1枚除去で解消を試せる）
    if (m_settings.requireNoSurplus && metrics->surplusCount >= 3) return;

    startFirstMoveCheck(m_activeEval.sfen, answer.pv, *metrics, m_activeEval.fromRepair);
}

void TsumeRetrogradeGenerator::submitTargetCandidate(const MateAnswer& answer, int plies)
{
    QString targetSfen = m_activeEval.sfen;
    QStringList targetPv = answer.pv;
    if (plies > m_settings.targetMoves) {
        const auto sliced = TsumeRetrogradeOps::sliceToTargetLength(
            m_activeEval.sfen, answer.pv, m_settings.targetMoves);
        if (!sliced) return;
        targetSfen = sliced->sfen;
        targetPv = sliced->pv;
    }
    const auto targetMetrics = TsumeLineMetrics::analyzeLine(targetSfen, targetPv);
    if (!targetMetrics) return;

    // 駒余りや最終手複数解の有無を先に判定
    const bool failsSurplus = m_settings.requireNoSurplus && targetMetrics->surplusCount > 0;
    const bool failsFinalAlt = !m_settings.allowFinalMoveAlternatives && targetMetrics->finalImmediateMates > 1;

    // 既出・類似作は採択・厳密証明しないが、類似作で駒余りなし・最終手一意なら
    // 次の1箇所変異で別系統へ飛ぶための探索足場（ステッピングストーン）としてフロンティアへ残す
    if (m_beam.isKnown(targetSfen)) return;
    if (m_beam.isSimilarToAccepted(targetSfen, targetPv)) {
        if (!failsSurplus && !failsFinalAlt) {
            m_beam.addToFrontier(m_beam.makeNode(targetSfen, targetPv, *targetMetrics, true, 15.0));
        }
        return;
    }

    // 駒余りや最終手複数解が既に判明している場合 → 1段目のみ1枚除去で不要駒落としを試みる
    if (failsSurplus || failsFinalAlt) {
        if (!m_activeEval.fromRepair) m_beam.enqueueTrims(targetSfen, QStringLiteral("preflight_trim"), 4);
        return;
    }

    // 獲得免疫（O(1)ハッシュ照合）：既知の余詰エピトープ（厳密盤面＋持駒単調包含＋両合法王手）を持つ候補を事前遮断
    if (m_settings.enableImmuneFilter
        && m_immuneLib.matchesLine(targetSfen, targetPv, m_settings.allowFinalMoveAlternatives)) {
        ++m_immuneSkipped;
        return;
    }

    // 外部エンジンの厳密証明へ送る前に内蔵探索（61手以下は反復深化・63手超は軽量 df-pn）で明白な余詰を事前弾き
    const TsumeLocalScreen::MainLineCook preCook =
        m_localSolver->quickMainLineCookCheck(targetSfen, targetPv, 2, *m_cancelFlag);
    if (!preCook.cookMove.isEmpty()) {
        // 余詰は初手でも手順の途中でも修復待ちに入れる（途中の余詰は、そこまでの手順と一緒に）。
        // 途中の余詰は、修復で作った候補からは入れ直さない（別の途中の余詰が残ることが多く、修復と証明が回り続ける）
        if (preCook.ply == 0 || !m_activeEval.fromRepair) {
            m_beam.addToRepairQueue(targetSfen, {targetPv.first(preCook.ply), preCook.mainMove, preCook.cookMove},
                                    m_settings.targetMoves);
        }
        if (!m_activeEval.fromRepair) m_beam.enqueueTrims(targetSfen, QStringLiteral("precook_trim"), 2);
        return;
    }

    m_beam.enqueueForCertification(targetSfen, targetPv, !m_activeEval.fromRepair);
}

// ============================================================
// 成長中の軽量初手余詰チェック
// ============================================================

void TsumeRetrogradeGenerator::startFirstMoveCheck(const QString& sfen, const QStringList& pv,
                                                   const TsumeLineMetrics::Metrics& metrics,
                                                   bool fromRepair)
{
    m_firstCheck = TsumeFirstMoveCheck::begin(sfen, pv, metrics, fromRepair);
    if (!m_firstCheck) return;
    if (m_firstCheck->verdict()) {
        // 内蔵探索だけで結論が出た
        finishFirstMoveCheck();
        return;
    }
    m_mode = ActiveMode::FirstMoveCheck;
    scheduleStep();
}

void TsumeRetrogradeGenerator::stepFirstMoveCheck()
{
    if (!m_firstCheck) return;
    const std::optional<QString> query = m_firstCheck->nextQuery(
        std::bind(&TsumeRetrogradeGenerator::cachedAnswer, this, std::placeholders::_1));
    if (!query) {
        finishFirstMoveCheck();
        return;
    }
    // 反駁判定なので短めの予算で十分（最大 stepTimeoutMs / 2, 下限 200ms）
    // 下限 200ms は1問い合わせの上限を超えない（CLI は 100ms から受け付ける。下限が上限より大きいと std::clamp は未定義）
    const int limit = std::clamp(m_settings.stepTimeoutMs / 2, std::min(200, m_settings.stepTimeoutMs),
                                 m_settings.stepTimeoutMs);
    askEngine(*query, limit, false);
}

void TsumeRetrogradeGenerator::submitFirstMoveCheckAnswer(const MateAnswer& answer)
{
    if (!m_firstCheck) return;
    m_firstCheck->submit(answer);
}

void TsumeRetrogradeGenerator::finishFirstMoveCheck()
{
    if (!m_firstCheck || !m_firstCheck->verdict()) return;
    const TsumeFirstMoveCheck check = std::move(*m_firstCheck);
    m_firstCheck.reset();
    const TsumeFirstMoveCheck::Verdict& verdict = *check.verdict();
    const TsumeLineMetrics::Metrics& metrics = check.metrics();

    if (!verdict.cookMove.isEmpty()) {
        // 余詰が見つかった → 目標付近（target-2 以上）または最大到達層なら標的型リペアキューに登録
        if (metrics.plies >= std::max(1, m_settings.targetMoves - 2)
            || metrics.plies >= m_beam.stats().maxPliesReached) {
            m_beam.addToRepairQueue(check.sfen(), {{}, check.mainPv().first(), verdict.cookMove}, metrics.plies);
        }
        // 盤面の足場として低めのスコアで残すことは許容する（特にまだビームが空いているとき）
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
    while (m_activeCertifier) {
        const std::optional<MateQuery> query = m_activeCertifier->nextQuery();
        if (m_activeCertifier->isDone()) {
            finishCertifier();
            return;
        }
        if (!query) {
            scheduleStep();
            return;
        }
        askEngine(query->sfen, query->limitMs, m_settings.strictMinLength);
        return;
    }
}

void TsumeRetrogradeGenerator::submitCertifierAnswer(const MateAnswer& answer, qint64 elapsedMs)
{
    if (!m_activeCertifier) return;
    m_activeCertifier->submit(answer, elapsedMs);
    if (m_activeCertifier->isDone()) finishCertifier();
}

void TsumeRetrogradeGenerator::finishCertifier()
{
    if (!m_activeCertifier) return;
    const std::unique_ptr<TsumeStrictCertifier> cert = std::move(m_activeCertifier);

    // 採択する局面は出力ファイル・結果の一覧に出るので、出口でも、目標手数の正しい詰み手順であることを確かめ、
    // 局面は書き直した形で出す（途中保存から再開した証明も、ファイルの中身を確かめてから戻している）
    std::optional<TsumeStrictCertifier::Outcome> certified;
    if (cert->stage() == TsumeStrictCertifier::Stage::Certified && cert->outcome()) {
        certified = *cert->outcome();
        certified->sfen = TsumePositionOps::canonicalProblemSfen(certified->sfen);
        if (certified->sfen.isEmpty() || certified->pv.size() != m_settings.targetMoves
            || !TsumePositionOps::validateMateLine(certified->sfen, certified->pv).valid) {
            qCWarning(lcAnalysis) << "Discarding a certified position that is not a valid mate line";
            certified.reset();
        }
    }

    // 厳密証明で得られた確定キャッシュは attachSharedCache(&m_strictCache) 経由で直接更新済み
    if (certified) {
        const auto& out = *certified;
        if (!m_beam.isFound(out.sfen) && !m_beam.isSimilarToAccepted(out.sfen, out.pv)) {
            m_beam.addFound(FoundPosition{out.sfen, out.pv, out.removedPieces, out.queries, out.spentMs});
            emit positionFound(out.sfen, out.pv, out.removedPieces, out.queries);

            // 類似作除外が有効なとき、採択作の直前親種（2手進めた N-2 手局面）は
            // 再び2手逆算しても同一 core で類似除外されるため、フロンティアから外して次の別系統種へ移る
            if (m_settings.excludeSimilar && out.pv.size() >= 9) m_beam.removeParentOf(out.sfen, out.pv);
            if (!m_settings.checkpointPath.isEmpty()) saveCheckpointNow();
        }
    } else {
        ++m_beam.stats().certifiedRejected;
        if (cert->rejectionReason() == TsumeStrictCertifier::RejectionReason::Inconclusive) {
            ++m_beam.stats().certifiedInconclusive;
        }
        // 余詰で棄却された場合はリペアキューに戻して修復を試みる。
        // 途中の余詰は1段目（修復で作った候補でない）に限る（submitTargetCandidate と同じ）
        if (cert->rejectionReason() == TsumeStrictCertifier::RejectionReason::Multiple && cert->cookInfo()) {
            const TsumeStrictCertifier::CookInfo& cook = *cert->cookInfo();
            if (m_settings.enableImmuneFilter) {
                const QString token = m_immuneLib.learnFromLine(cert->candidateSfen(), cook.path,
                                                                cook.mainMove, cook.cookMove);
                if (!token.isEmpty()) emit immuneEpitopeLearned(token);
            }
            if (cook.ply == 0 || m_activeCertifierAllowTrim) {
                m_beam.addToRepairQueue(cert->candidateSfen(), {cook.path, cook.mainMove, cook.cookMove},
                                        m_settings.targetMoves);
            }
        }
        // 余詰・駒余りで棄却された目標手数候補は、1段目に限り不要な1枚を落として再試行する（再帰増殖は防止）
        if (m_activeCertifierAllowTrim
            && (cert->rejectionReason() == TsumeStrictCertifier::RejectionReason::Multiple
                || cert->rejectionReason() == TsumeStrictCertifier::RejectionReason::Surplus)) {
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
    if (m_ingestStage != IngestStage::Done) {
        p.phase = QStringLiteral("loading");
    } else if (m_activeCertifier) {
        p.phase = QStringLiteral("certifying");
        p.certifierStage = TsumeStrictCertifier::stageName(m_activeCertifier->stage());
        p.certifierQueries = m_activeCertifier->queries();
        p.trimIndex = m_activeCertifier->trimIndex();
        p.trimTotal = m_activeCertifier->trimTotal();
    } else if (m_firstCheck) {
        p.phase = QStringLiteral("checking_first");
    } else if (m_mode == ActiveMode::EvalCandidate && m_activeEval.fromRepair) {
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

    // 中断時に評価中・初手検査中だった候補を取りこぼさないよう、評価待ちの先頭に書く
    std::optional<TsumeRetrogradeBeam::EvalItem> inFlight;
    if (m_firstCheck && !m_firstCheck->sfen().isEmpty()) {
        inFlight = TsumeRetrogradeBeam::EvalItem{m_firstCheck->sfen(), QStringLiteral("resumed_first_check"),
                                                 m_firstCheck->metrics().plies, m_firstCheck->fromRepair()};
    } else if (m_engine->isAwaitingAnswer() && m_mode == ActiveMode::EvalCandidate && !m_activeEval.sfen.isEmpty()) {
        inFlight = m_activeEval;
    }
    m_beam.writeJson(root, elapsedMs(), inFlight);
    root[QStringLiteral("strict_cache")] = m_strictCache.toJson();
    if (!m_immuneLib.isEmpty()) {
        root[QStringLiteral("immune_epitopes")] = QJsonArray::fromStringList(m_immuneLib.exportSerialized(512));
    }

    if (m_activeCertifier && !m_activeCertifier->isDone()) {
        root[QStringLiteral("active_certifier")] = m_activeCertifier->toJson();
        root[QStringLiteral("active_certifier_allow_trim")] = m_activeCertifierAllowTrim;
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

    m_beam.readJson(*root);
    m_strictCache.loadJson(root->value(QStringLiteral("strict_cache")).toArray());
    for (const auto& ep : root->value(QStringLiteral("immune_epitopes")).toArray()) {
        m_immuneLib.addSerialized(ep.toString());
    }
    m_activeCertifierAllowTrim = root->value(QStringLiteral("active_certifier_allow_trim")).toBool(true);

    if (root->contains(QStringLiteral("active_certifier"))) {
        m_activeCertifier = TsumeStrictCertifier::fromJson(
            root->value(QStringLiteral("active_certifier")).toObject(), certifierSettings(), &m_strictCache);
    }

    return true;
}

void TsumeRetrogradeGenerator::finishRun(bool stopped)
{
    if (!m_running) return;
    // 途中保存が設定されていれば、最終状態を保存してから終了する
    if (canSaveCheckpoint()) saveCheckpointNow();
    ++m_generation;
    if (m_cancelFlag) m_cancelFlag->store(true, std::memory_order_relaxed);
    m_running = false;
    m_stepTimer.stop();
    m_progressTimer.stop();
    m_checkpointTimer.stop();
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
    if (m_cancelFlag) m_cancelFlag->store(true, std::memory_order_relaxed);
    m_running = false;
    m_stepTimer.stop();
    m_progressTimer.stop();
    m_checkpointTimer.stop();
    waitForAsyncCheckpoint();
    m_engine->shutdown();
    emit errorOccurred(message);
    emit finished(false);
}
