#ifndef TSUMEGENERATORRUNNER_H
#define TSUMEGENERATORRUNNER_H

/// @file tsumegeneratorrunner.h
/// @brief ランダム生成と逆算・編集生成の 2 つの生成器を統一的に実行管理するランナー

#include "tsumeretrogradegenerator.h"
#include "tsumeshogigenerator.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>

/**
 * @brief TsumeshogiGenerator と TsumeRetrogradeGenerator を子 QObject として束ねる統一ランナー
 *
 * 種局面・除外ファイルの読み込みや厳密検証タイムアウトの算出など I/O と実行前処理を
 * 設定パネルから分離し、ダイアログには統一的な開始・停止・メタデータ参照 API を提供する。
 */
class TsumeGeneratorRunner : public QObject
{
    Q_OBJECT
public:
    enum class Mode {
        Random = 0,
        Retrograde = 1,
    };

    /// UI 設定パネルがディスク I/O なしで組み立てる逆算生成の入力パラメータ
    struct RetrogradeInput {
        TsumeRetrogradeGenerator::Settings settings;
        QString seedFilePath;
        QString excludeFilePath;
    };

    explicit TsumeGeneratorRunner(QObject* parent = nullptr);
    ~TsumeGeneratorRunner() override;

    bool startRandom(const TsumeshogiGenerator::Settings& settings);
    /// ファイル検証・読込と検証タイムアウト算出を行い、実行可能な逆算設定を返す。失敗時は nullopt
    static std::optional<TsumeRetrogradeGenerator::Settings> prepareRetrograde(
        const RetrogradeInput& input, QString* errorMessage = nullptr);
    bool startRetrograde(const TsumeRetrogradeGenerator::Settings& settings);
    void stop();

    bool isRunning() const;
    Mode activeMode() const { return m_activeMode; }
    const TsumeshogiGenerator::Settings& lastRandomSettings() const { return m_lastRandomSettings; }
    const TsumeRetrogradeGenerator::Settings& lastRetroSettings() const { return m_lastRetroSettings; }
    const QDateTime& lastStartedAt() const { return m_lastStartedAt; }
    int lastMaxPositions() const;

    const QList<TsumeRetrogradeGenerator::FoundPosition>& retroFoundPositions() const;
    TsumeRetrogradeGenerator::Progress retroProgress() const;

signals:
    void positionFound(const QString& sfen, const QStringList& pv);
    void randomProgressUpdated(int tried, int found, qint64 elapsedMs);
    void randomFinished();
    void searchPhaseStarted();
    void trimmingProgress(int candidate, int total);
    void verificationProgress(int queries);
    void verificationStatsUpdated(int rejected, int inconclusive);

    void retroPositionFound(const QString& sfen, const QStringList& pv, int removedPieces, int verifyQueries);
    void retroProgressUpdated(const TsumeRetrogradeGenerator::Progress& progress);
    void retroCheckpointSaved(const QString& path);
    void retroFinished(bool stopped);

    void errorOccurred(const QString& message);

private:
    TsumeshogiGenerator* m_random = nullptr;
    TsumeRetrogradeGenerator* m_retro = nullptr;
    Mode m_activeMode = Mode::Random;
    TsumeshogiGenerator::Settings m_lastRandomSettings;
    TsumeRetrogradeGenerator::Settings m_lastRetroSettings;
    QDateTime m_lastStartedAt;
};

#endif // TSUMEGENERATORRUNNER_H
