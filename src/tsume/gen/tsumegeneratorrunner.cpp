/// @file tsumegeneratorrunner.cpp
/// @brief ランダム生成・逆算編集生成・手順接合生成の統一ランナーの実装

#include "tsumegeneratorrunner.h"

#include "tsumegeneratorlimits.h"
#include "tsumelineio.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QtConcurrentRun>

namespace {

bool hasValidMovesLine(const QStringList& lines)
{
    for (const QString& line : lines) {
        const auto parsed = TsumeLineIo::parseSfenMovesLine(line);
        if (parsed && parsed->hasMoves && !parsed->pv.isEmpty() && parsed->pv.size() % 2 == 1) {
            return true;
        }
    }
    return false;
}

std::optional<QStringList> loadRequiredMovesFile(const QString& path, const QString& openErrFmt,
                                                 const QString& noMovesErr, QString* errorMessage)
{
    QString fileError;
    const auto lines = TsumeLineIo::readInputLines(path, &fileError);
    if (!lines) {
        if (errorMessage) *errorMessage = openErrFmt.arg(fileError);
        return std::nullopt;
    }
    if (!hasValidMovesLine(*lines)) {
        if (errorMessage) *errorMessage = noMovesErr;
        return std::nullopt;
    }
    return lines;
}

} // namespace

TsumeGeneratorRunner::TsumeGeneratorRunner(QObject* parent)
    : QObject(parent)
    , m_random(new TsumeshogiGenerator(this))
    , m_retro(new TsumeRetrogradeGenerator(this))
{
    qRegisterMetaType<TsumeSpliceRunner::Stats>("TsumeSpliceRunner::Stats");
    qRegisterMetaType<TsumeGenerationFound>("TsumeGenerationFound");
    qRegisterMetaType<TsumeGenerationProgress>("TsumeGenerationProgress");

    connect(m_random, &TsumeshogiGenerator::positionFound, this, &TsumeGeneratorRunner::onRandomPositionFound);
    connect(m_random, &TsumeshogiGenerator::progressUpdated, this, &TsumeGeneratorRunner::onRandomProgressUpdated);
    connect(m_random, &TsumeshogiGenerator::finished, this, &TsumeGeneratorRunner::onRandomFinished);
    connect(m_random, &TsumeshogiGenerator::errorOccurred, this, &TsumeGeneratorRunner::errorOccurred);
    connect(m_random, &TsumeshogiGenerator::searchPhaseStarted, this, &TsumeGeneratorRunner::onRandomSearchPhaseStarted);
    connect(m_random, &TsumeshogiGenerator::trimmingProgress, this, &TsumeGeneratorRunner::onRandomTrimmingProgress);
    connect(m_random, &TsumeshogiGenerator::verificationProgress,
            this, &TsumeGeneratorRunner::onRandomVerificationProgress);
    connect(m_random, &TsumeshogiGenerator::verificationStatsUpdated,
            this, &TsumeGeneratorRunner::onRandomVerificationStatsUpdated);

    connect(m_retro, &TsumeRetrogradeGenerator::positionFound, this, &TsumeGeneratorRunner::onRetroPositionFound);
    connect(m_retro, &TsumeRetrogradeGenerator::progressUpdated, this, &TsumeGeneratorRunner::onRetroProgressUpdated);
    connect(m_retro, &TsumeRetrogradeGenerator::checkpointSaved, this, &TsumeGeneratorRunner::onRetroCheckpointSaved);
    connect(m_retro, &TsumeRetrogradeGenerator::finished, this, &TsumeGeneratorRunner::onRetroFinished);
    connect(m_retro, &TsumeRetrogradeGenerator::errorOccurred, this, &TsumeGeneratorRunner::errorOccurred);

    connect(&m_spliceWatcher, &QFutureWatcher<TsumeSpliceRunner::Stats>::finished,
            this, &TsumeGeneratorRunner::onSpliceWatcherFinished);
}

TsumeGeneratorRunner::~TsumeGeneratorRunner()
{
    stop();
    if (m_spliceWatcher.isRunning()) {
        m_spliceWatcher.waitForFinished();
    }
}

bool TsumeGeneratorRunner::start(const TsumeGenerationRequest& request)
{
    if (isRunning()) return false;
    m_stopRequested = false;
    m_lastRequest = request;
    m_lastStartedAt = QDateTime::currentDateTime();

    if (const auto* random = std::get_if<TsumeshogiGenerator::Settings>(&request.params)) {
        m_randomProgress = TsumeRandomProgress{};
        m_random->start(*random);
        return true;
    }
    if (const auto* retro = std::get_if<TsumeRetrogradeSettings>(&request.params)) {
        return m_retro->start(*retro);
    }
    const auto& config = std::get<TsumeSpliceRunner::Config>(request.params);
    m_spliceRunning = true;
    ++m_spliceGeneration;
    m_spliceWatcherGen = m_spliceGeneration;
    m_spliceCancel = makeCancelFlag();

    const quint64 gen = static_cast<quint64>(m_spliceGeneration);
    const CancelFlag cancel = m_spliceCancel;
    const QPointer<TsumeGeneratorRunner> self(this);
    m_spliceWatcher.setFuture(QtConcurrent::run([self, gen, cancel, config]() {
        TsumeSpliceRunner runner(config);
        TsumeSpliceRunner::Callbacks callbacks;
        callbacks.onStarted = [self, gen](const TsumeSpliceRunner::IndexSummary& summary) {
            if (!self) return;
            TsumeSpliceRunner::Stats initial;
            initial.currentRound = 1;
            initial.totalRounds = summary.effectiveIterations;
            initial.exons = summary.exons;
            QMetaObject::invokeMethod(self.data(), "onSpliceProgressInternal", Qt::QueuedConnection,
                                      Q_ARG(quint64, gen), Q_ARG(TsumeSpliceRunner::Stats, initial));
        };
        callbacks.onPositionFound = [self, gen](const TsumeSpliceRunner::FoundRecord& rec) {
            if (!self) return false;
            QMetaObject::invokeMethod(self.data(), "onSplicePositionInternal", Qt::QueuedConnection,
                                      Q_ARG(quint64, gen), Q_ARG(QString, rec.sfen), Q_ARG(QStringList, rec.pv),
                                      Q_ARG(int, rec.removedPieces), Q_ARG(int, rec.verifyQueries));
            return true;
        };
        callbacks.onProgress = [self, gen](const TsumeSpliceRunner::Stats& stats) {
            if (!self) return;
            QMetaObject::invokeMethod(self.data(), "onSpliceProgressInternal", Qt::QueuedConnection,
                                      Q_ARG(quint64, gen), Q_ARG(TsumeSpliceRunner::Stats, stats));
        };
        try {
            return runner.run(*cancel, callbacks);
        } catch (...) {
            return TsumeSpliceRunner::Stats{};
        }
    }));
    return true;
}

bool TsumeGeneratorRunner::startRandom(const TsumeshogiGenerator::Settings& settings)
{
    return start(TsumeGenerationRequest::fromRandom(settings));
}

bool TsumeGeneratorRunner::startRetrograde(const TsumeRetrogradeGenerator::Settings& settings)
{
    return start(TsumeGenerationRequest::fromRetrograde(settings));
}

bool TsumeGeneratorRunner::startSplice(const TsumeSpliceRunner::Config& config)
{
    return start(TsumeGenerationRequest::fromSplice(config));
}

std::optional<TsumeRetrogradeGenerator::Settings> TsumeGeneratorRunner::prepareRetrograde(
    const RetrogradeInput& input, QString* errorMessage)
{
    TsumeRetrogradeGenerator::Settings settings = input.settings;
    if (settings.resumeFromCheckpoint && settings.checkpointPath.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QCoreApplication::translate(
                "TsumeGeneratorRunner",
                "途中保存から再開するにはチェックポイントファイルを指定してください。");
        }
        return std::nullopt;
    }

    if (!input.seedFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeLineIo::readInputLines(input.seedFilePath, &fileError);
        if (!lines) {
            if (!settings.resumeFromCheckpoint) {
                if (errorMessage) {
                    *errorMessage = QCoreApplication::translate(
                        "TsumeGeneratorRunner", "種局面ファイルを開けませんでした: %1").arg(fileError);
                }
                return std::nullopt;
            }
        } else {
            settings.seedSfens = *lines;
        }
    }

    if (!input.donorFilePath.isEmpty()) {
        const auto lines = loadRequiredMovesFile(
            input.donorFilePath,
            QCoreApplication::translate("TsumeGeneratorRunner", "ドナー問題集ファイルを開けませんでした: %1"),
            QCoreApplication::translate("TsumeGeneratorRunner",
                                        "ドナー問題集ファイルに手順付きの詰将棋（SFEN moves ...）が見つかりませんでした。"),
            errorMessage);
        if (!lines) return std::nullopt;
        settings.donorLines = *lines;
    }

    if (!input.excludeFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeLineIo::readInputLines(input.excludeFilePath, &fileError);
        if (!lines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner", "除外ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        settings.excludeLines = *lines;
    }

    settings.verifyQueryTimeoutMs = qBound(5000, settings.stepTimeoutMs * 3, 60000);
    settings.strictMinLength = true;
    return settings;
}

std::optional<TsumeSpliceRunner::Config> TsumeGeneratorRunner::prepareSplice(
    const SpliceInput& input, QString* errorMessage)
{
    using Limits = TsumeGeneratorLimits;
    if (input.seedFilePath.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QCoreApplication::translate(
                "TsumeGeneratorRunner",
                "手順接合モードでは種問題集ファイル（SFEN moves ... 形式）を指定してください。");
        }
        return std::nullopt;
    }

    TsumeSpliceRunner::Config config = input.config;
    const auto seedLines = loadRequiredMovesFile(
        input.seedFilePath,
        QCoreApplication::translate("TsumeGeneratorRunner", "種問題集ファイルを開けませんでした: %1"),
        QCoreApplication::translate("TsumeGeneratorRunner",
                                    "種問題集ファイルに手順付きの詰将棋（SFEN moves ...）が見つかりませんでした。"),
        errorMessage);
    if (!seedLines) return std::nullopt;
    config.suffixLines = *seedLines;

    if (!input.donorFilePath.isEmpty()) {
        const auto donorLines = loadRequiredMovesFile(
            input.donorFilePath,
            QCoreApplication::translate("TsumeGeneratorRunner", "ドナー問題集ファイルを開けませんでした: %1"),
            QCoreApplication::translate("TsumeGeneratorRunner",
                                        "ドナー問題集ファイルに手順付きの詰将棋（SFEN moves ...）が見つかりませんでした。"),
            errorMessage);
        if (!donorLines) return std::nullopt;
        config.donorLines = *donorLines;
    }

    if (!input.excludeFilePath.isEmpty()) {
        QString fileError;
        const auto excludeLines = TsumeLineIo::readInputLines(input.excludeFilePath, &fileError);
        if (!excludeLines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner", "除外ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        config.excludeLines = *excludeLines;
    }

    config.targetMoves = Limits::oddTargetMoves(config.targetMoves);
    config.minTargetMoves = Limits::kMinTargetMoves;
    config.maxTargetMoves = Limits::kMaxTargetMoves;
    config.maxPositions = qBound(0, config.maxPositions, Limits::kMaxPositions);
    config.iterations = qBound(Limits::kMinSpliceIterations, config.iterations, Limits::kMaxSpliceIterations);
    config.verifyTimeoutMs = qBound(Limits::kMinSpliceVerifyTimeoutMs, config.verifyTimeoutMs,
                                    Limits::kMaxSpliceVerifyTimeoutMs);
    config.limits.maxAttackPieces = qBound(Limits::kMinAttackPieces, config.limits.maxAttackPieces,
                                           Limits::kMaxRetroAttackPieces);
    config.limits.maxDefendPieces = qBound(0, config.limits.maxDefendPieces, Limits::kMaxRetroDefendPieces);
    config.limits.addRemainingToDefenderHand = true;
    config.verify = true;
    config.enableInfix = true;
    config.enableFbaMultihop = true;
    config.enableImmuneFilter = true;
    return config;
}

void TsumeGeneratorRunner::emitRandomProgress()
{
    emit progressUpdated(TsumeGenerationProgress{Mode::Random, m_randomProgress, {}});
}

void TsumeGeneratorRunner::onRandomPositionFound(const QString& sfen, const QStringList& pv)
{
    emit positionFound(TsumeGenerationFound{sfen, pv, 0, 0});
}

void TsumeGeneratorRunner::onRandomProgressUpdated(int tried, int found, qint64 elapsedMs)
{
    m_randomProgress.tried = tried;
    m_randomProgress.found = found;
    m_randomProgress.elapsedMs = elapsedMs;
    emitRandomProgress();
}

void TsumeGeneratorRunner::onRandomSearchPhaseStarted()
{
    m_randomProgress.phase = TsumeRandomProgress::Phase::Searching;
    emitRandomProgress();
}

void TsumeGeneratorRunner::onRandomTrimmingProgress(int candidate, int total)
{
    m_randomProgress.phase = TsumeRandomProgress::Phase::Trimming;
    m_randomProgress.trimCandidate = candidate;
    m_randomProgress.trimTotal = total;
    emitRandomProgress();
}

void TsumeGeneratorRunner::onRandomVerificationProgress(int queries)
{
    m_randomProgress.phase = TsumeRandomProgress::Phase::Verifying;
    m_randomProgress.verificationQueries = queries;
    emitRandomProgress();
}

void TsumeGeneratorRunner::onRandomVerificationStatsUpdated(int rejected, int inconclusive)
{
    m_randomProgress.rejected = rejected;
    m_randomProgress.inconclusive = inconclusive;
    emitRandomProgress();
}

void TsumeGeneratorRunner::onRandomFinished()
{
    const bool stopped = m_stopRequested;
    m_stopRequested = false;
    emit finished(stopped);
}

void TsumeGeneratorRunner::onRetroPositionFound(const QString& sfen, const QStringList& pv,
                                                int removedPieces, int verifyQueries)
{
    emit positionFound(TsumeGenerationFound{sfen, pv, removedPieces, verifyQueries});
}

void TsumeGeneratorRunner::onRetroProgressUpdated(const TsumeRetrogradeGenerator::Progress& progress)
{
    emit progressUpdated(TsumeGenerationProgress{Mode::Retrograde, progress, {}});
}

void TsumeGeneratorRunner::onRetroCheckpointSaved(const QString& path)
{
    emit progressUpdated(TsumeGenerationProgress{Mode::Retrograde, m_retro->progress(), path});
}

void TsumeGeneratorRunner::onRetroFinished(bool stopped)
{
    m_stopRequested = false;
    emit finished(stopped);
}

void TsumeGeneratorRunner::onSplicePositionInternal(quint64 generation, const QString& sfen, const QStringList& pv,
                                                    int removedPieces, int verifyQueries)
{
    if (!m_spliceRunning || generation != static_cast<quint64>(m_spliceGeneration)) return;
    emit positionFound(TsumeGenerationFound{sfen, pv, removedPieces, verifyQueries});
}

void TsumeGeneratorRunner::onSpliceProgressInternal(quint64 generation, const TsumeSpliceRunner::Stats& stats)
{
    if (!m_spliceRunning || generation != static_cast<quint64>(m_spliceGeneration)) return;
    emit progressUpdated(TsumeGenerationProgress{Mode::Splice, stats, {}});
}

void TsumeGeneratorRunner::onSpliceWatcherFinished()
{
    if (!m_spliceRunning || m_spliceWatcherGen != m_spliceGeneration) {
        if (!m_spliceWatcher.isRunning()) m_spliceWatcher.setFuture({});
        return;
    }
    const TsumeSpliceRunner::Stats stats = m_spliceWatcher.result();
    m_spliceWatcher.setFuture({});
    m_spliceRunning = false;
    m_stopRequested = false;
    m_spliceCancel.reset();
    emit progressUpdated(TsumeGenerationProgress{Mode::Splice, stats, {}});
    emit finished(stats.stopped);
}

void TsumeGeneratorRunner::stop()
{
    m_stopRequested = true;
    if (m_random->isRunning()) m_random->stop();
    if (m_retro->isRunning()) m_retro->stop();
    if (m_spliceRunning && m_spliceCancel) {
        m_spliceCancel->store(true, std::memory_order_relaxed);
    }
}

bool TsumeGeneratorRunner::isRunning() const
{
    return m_random->isRunning() || m_retro->isRunning() || m_spliceRunning;
}

int TsumeGeneratorRunner::lastMaxPositions() const
{
    return m_lastRequest.common.maxPositions;
}

const QList<TsumeRetrogradeGenerator::FoundPosition>& TsumeGeneratorRunner::retroFoundPositions() const
{
    return m_retro->foundPositions();
}

TsumeRetrogradeGenerator::Progress TsumeGeneratorRunner::retroProgress() const
{
    return m_retro->progress();
}
