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
} // namespace

TsumeGeneratorRunner::TsumeGeneratorRunner(QObject* parent)
    : QObject(parent)
    , m_random(new TsumeshogiGenerator(this))
    , m_retro(new TsumeRetrogradeGenerator(this))
{
    qRegisterMetaType<TsumeSpliceRunner::Stats>("TsumeSpliceRunner::Stats");

    connect(m_random, &TsumeshogiGenerator::positionFound, this, &TsumeGeneratorRunner::positionFound);
    connect(m_random, &TsumeshogiGenerator::progressUpdated, this, &TsumeGeneratorRunner::randomProgressUpdated);
    connect(m_random, &TsumeshogiGenerator::finished, this, &TsumeGeneratorRunner::randomFinished);
    connect(m_random, &TsumeshogiGenerator::errorOccurred, this, &TsumeGeneratorRunner::errorOccurred);
    connect(m_random, &TsumeshogiGenerator::searchPhaseStarted, this, &TsumeGeneratorRunner::searchPhaseStarted);
    connect(m_random, &TsumeshogiGenerator::trimmingProgress, this, &TsumeGeneratorRunner::trimmingProgress);
    connect(m_random, &TsumeshogiGenerator::verificationProgress, this, &TsumeGeneratorRunner::verificationProgress);
    connect(m_random, &TsumeshogiGenerator::verificationStatsUpdated,
            this, &TsumeGeneratorRunner::verificationStatsUpdated);

    connect(m_retro, &TsumeRetrogradeGenerator::positionFound, this, &TsumeGeneratorRunner::retroPositionFound);
    connect(m_retro, &TsumeRetrogradeGenerator::progressUpdated, this, &TsumeGeneratorRunner::retroProgressUpdated);
    connect(m_retro, &TsumeRetrogradeGenerator::checkpointSaved, this, &TsumeGeneratorRunner::retroCheckpointSaved);
    connect(m_retro, &TsumeRetrogradeGenerator::finished, this, &TsumeGeneratorRunner::retroFinished);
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

bool TsumeGeneratorRunner::startRandom(const TsumeshogiGenerator::Settings& settings)
{
    if (isRunning()) return false;
    m_activeMode = Mode::Random;
    m_lastRandomSettings = settings;
    m_lastStartedAt = QDateTime::currentDateTime();
    m_random->start(settings);
    return true;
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

    // 種局面は途中保存から再開するときは使わない（探索の状態は途中保存から戻す）
    if (!settings.resumeFromCheckpoint && !input.seedFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeLineIo::readInputLines(input.seedFilePath, &fileError);
        if (!lines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "種局面ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        settings.seedSfens = *lines;
    }

    if (!input.donorFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeLineIo::readInputLines(input.donorFilePath, &fileError);
        if (!lines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "ドナー問題集ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        if (!hasValidMovesLine(*lines)) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "ドナー問題集ファイルに手順付きの詰将棋（SFEN moves ...）が見つかりませんでした。");
            }
            return std::nullopt;
        }
        settings.donorLines = *lines;
    }

    if (!input.excludeFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeLineIo::readInputLines(input.excludeFilePath, &fileError);
        if (!lines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "除外ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        settings.excludeLines = *lines;
    }

    settings.verifyQueryTimeoutMs = qBound(5000, settings.stepTimeoutMs * 3, 60000);
    settings.strictMinLength = true;
    return settings;
}

bool TsumeGeneratorRunner::startRetrograde(const TsumeRetrogradeGenerator::Settings& settings)
{
    if (isRunning()) return false;
    m_activeMode = Mode::Retrograde;
    m_lastRetroSettings = settings;
    m_lastStartedAt = QDateTime::currentDateTime();
    return m_retro->start(settings);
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
    QString fileError;
    const auto seedLines = TsumeLineIo::readInputLines(input.seedFilePath, &fileError);
    if (!seedLines) {
        if (errorMessage) {
            *errorMessage = QCoreApplication::translate(
                "TsumeGeneratorRunner",
                "種問題集ファイルを開けませんでした: %1").arg(fileError);
        }
        return std::nullopt;
    }
    if (!hasValidMovesLine(*seedLines)) {
        if (errorMessage) {
            *errorMessage = QCoreApplication::translate(
                "TsumeGeneratorRunner",
                "種問題集ファイルに手順付きの詰将棋（SFEN moves ...）が見つかりませんでした。");
        }
        return std::nullopt;
    }
    config.suffixLines = *seedLines;

    if (!input.donorFilePath.isEmpty()) {
        const auto donorLines = TsumeLineIo::readInputLines(input.donorFilePath, &fileError);
        if (!donorLines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "ドナー問題集ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        if (!hasValidMovesLine(*donorLines)) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "ドナー問題集ファイルに手順付きの詰将棋（SFEN moves ...）が見つかりませんでした。");
            }
            return std::nullopt;
        }
        config.donorLines = *donorLines;
    }

    if (!input.excludeFilePath.isEmpty()) {
        const auto excludeLines = TsumeLineIo::readInputLines(input.excludeFilePath, &fileError);
        if (!excludeLines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeGeneratorRunner",
                    "除外ファイルを開けませんでした: %1").arg(fileError);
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
    config.verifyTimeoutMs = qBound(Limits::kMinTimeoutSec * 1000, config.verifyTimeoutMs,
                                    Limits::kMaxTimeoutSec * 1000);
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

bool TsumeGeneratorRunner::startSplice(const TsumeSpliceRunner::Config& config)
{
    if (isRunning()) return false;
    m_activeMode = Mode::Splice;
    m_lastSpliceConfig = config;
    m_lastStartedAt = QDateTime::currentDateTime();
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
        return runner.run(*cancel, callbacks);
    }));
    return true;
}

void TsumeGeneratorRunner::onSplicePositionInternal(quint64 generation, const QString& sfen, const QStringList& pv,
                                                    int removedPieces, int verifyQueries)
{
    if (!m_spliceRunning || generation != static_cast<quint64>(m_spliceGeneration)) return;
    emit splicePositionFound(sfen, pv, removedPieces, verifyQueries);
}

void TsumeGeneratorRunner::onSpliceProgressInternal(quint64 generation, const TsumeSpliceRunner::Stats& stats)
{
    if (!m_spliceRunning || generation != static_cast<quint64>(m_spliceGeneration)) return;
    emit spliceProgressUpdated(stats);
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
    m_spliceCancel.reset();
    emit spliceProgressUpdated(stats);
    emit spliceFinished(stats.stopped);
}

void TsumeGeneratorRunner::stop()
{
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
    switch (m_activeMode) {
    case Mode::Retrograde:
        return m_lastRetroSettings.maxPositionsToFind;
    case Mode::Splice:
        return m_lastSpliceConfig.maxPositions;
    case Mode::Random:
        return m_lastRandomSettings.maxPositionsToFind;
    }
    return m_lastRandomSettings.maxPositionsToFind;
}

const QList<TsumeRetrogradeGenerator::FoundPosition>& TsumeGeneratorRunner::retroFoundPositions() const
{
    return m_retro->foundPositions();
}

TsumeRetrogradeGenerator::Progress TsumeGeneratorRunner::retroProgress() const
{
    return m_retro->progress();
}
