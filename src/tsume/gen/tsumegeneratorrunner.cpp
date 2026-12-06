/// @file tsumegeneratorrunner.cpp
/// @brief ランダム生成と逆算・編集生成の統一ランナーの実装

#include "tsumegeneratorrunner.h"

#include <QCoreApplication>

TsumeGeneratorRunner::TsumeGeneratorRunner(QObject* parent)
    : QObject(parent)
    , m_random(new TsumeshogiGenerator(this))
    , m_retro(new TsumeRetrogradeGenerator(this))
{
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
}

TsumeGeneratorRunner::~TsumeGeneratorRunner()
{
    stop();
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
                "TsumeshogiGeneratorSettingsPanel",
                "途中保存から再開するにはチェックポイントファイルを指定してください。");
        }
        return std::nullopt;
    }

    // 種局面は途中保存から再開するときは使わない（探索の状態は途中保存から戻す）
    if (!settings.resumeFromCheckpoint && !input.seedFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeRetrogradeGenerator::readInputLines(input.seedFilePath, &fileError);
        if (!lines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeshogiGeneratorSettingsPanel",
                    "種局面ファイルを開けませんでした: %1").arg(fileError);
            }
            return std::nullopt;
        }
        settings.seedSfens = *lines;
    }

    if (!input.excludeFilePath.isEmpty()) {
        QString fileError;
        const auto lines = TsumeRetrogradeGenerator::readInputLines(input.excludeFilePath, &fileError);
        if (!lines) {
            if (errorMessage) {
                *errorMessage = QCoreApplication::translate(
                    "TsumeshogiGeneratorSettingsPanel",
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

void TsumeGeneratorRunner::stop()
{
    if (m_random->isRunning()) m_random->stop();
    if (m_retro->isRunning()) m_retro->stop();
}

bool TsumeGeneratorRunner::isRunning() const
{
    return m_random->isRunning() || m_retro->isRunning();
}

int TsumeGeneratorRunner::lastMaxPositions() const
{
    return (m_activeMode == Mode::Retrograde)
        ? m_lastRetroSettings.maxPositionsToFind
        : m_lastRandomSettings.maxPositionsToFind;
}

const QList<TsumeRetrogradeGenerator::FoundPosition>& TsumeGeneratorRunner::retroFoundPositions() const
{
    return m_retro->foundPositions();
}

TsumeRetrogradeGenerator::Progress TsumeGeneratorRunner::retroProgress() const
{
    return m_retro->progress();
}
