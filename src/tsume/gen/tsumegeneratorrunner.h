#ifndef TSUMEGENERATORRUNNER_H
#define TSUMEGENERATORRUNNER_H

/// @file tsumegeneratorrunner.h
/// @brief ランダム生成・逆算編集生成・手順接合生成の 3 つの生成器を統一的に実行管理するランナー

#include "threadtypes.h"
#include "tsumegenerationrequest.h"
#include "tsumeretrogradegenerator.h"
#include "tsumeshogigenerator.h"
#include "tsumesplicerunner.h"

#include <QDateTime>
#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>

/**
 * @brief TsumeshogiGenerator・TsumeRetrogradeGenerator・TsumeSpliceRunner を束ねる統一ランナー
 *
 * 3 方式の開始入口を TsumeGenerationRequest に統一し、進捗・発見・終了・エラー通知を
 * 4 本の統一シグナル（positionFound / progressUpdated / finished / errorOccurred）へ集約する。
 */
class TsumeGeneratorRunner : public QObject
{
    Q_OBJECT
public:
    using Mode = TsumeGenerationMode;

    /// UI 設定パネルがディスク I/O なしで組み立てる逆算生成の入力パラメータ
    struct RetrogradeInput {
        TsumeRetrogradeGenerator::Settings settings;
        QString seedFilePath;
        QString donorFilePath;
        QString excludeFilePath;
    };

    /// UI 設定パネルがディスク I/O なしで組み立てる手順接合生成の入力パラメータ
    struct SpliceInput {
        TsumeSpliceRunner::Config config;
        QString seedFilePath;
        QString donorFilePath;
        QString excludeFilePath;
    };

    explicit TsumeGeneratorRunner(QObject* parent = nullptr);
    ~TsumeGeneratorRunner() override;

    /// 統一リクエストで生成を開始する
    bool start(const TsumeGenerationRequest& request);

    bool startRandom(const TsumeshogiGenerator::Settings& settings);
    /// ファイル検証・読込と検証タイムアウト算出を行い、実行可能な逆算設定を返す。失敗時は nullopt
    static std::optional<TsumeRetrogradeGenerator::Settings> prepareRetrograde(
        const RetrogradeInput& input, QString* errorMessage = nullptr);
    bool startRetrograde(const TsumeRetrogradeGenerator::Settings& settings);
    /// 手順付き種問題集・任意ドナー・除外ファイルを検証読込し、実行可能な手順接合設定を返す。失敗時は nullopt
    static std::optional<TsumeSpliceRunner::Config> prepareSplice(
        const SpliceInput& input, QString* errorMessage = nullptr);
    bool startSplice(const TsumeSpliceRunner::Config& config);
    void stop();

    bool isRunning() const;
    Mode activeMode() const { return m_lastRequest.mode(); }
    const TsumeGenerationRequest& lastRequest() const { return m_lastRequest; }
    const QDateTime& lastStartedAt() const { return m_lastStartedAt; }
    int lastMaxPositions() const;

    const QList<TsumeRetrogradeGenerator::FoundPosition>& retroFoundPositions() const;
    TsumeRetrogradeGenerator::Progress retroProgress() const;

signals:
    void positionFound(const TsumeGenerationFound& found);
    void progressUpdated(const TsumeGenerationProgress& progress);
    void finished(bool stopped);
    void errorOccurred(const QString& message);

private slots:
    void onRandomPositionFound(const QString& sfen, const QStringList& pv);
    void onRandomProgressUpdated(int tried, int found, qint64 elapsedMs);
    void onRandomSearchPhaseStarted();
    void onRandomTrimmingProgress(int candidate, int total);
    void onRandomVerificationProgress(int queries);
    void onRandomVerificationStatsUpdated(int rejected, int inconclusive);
    void onRandomFinished();

    void onRetroPositionFound(const QString& sfen, const QStringList& pv, int removedPieces, int verifyQueries);
    void onRetroProgressUpdated(const TsumeRetrogradeGenerator::Progress& progress);
    void onRetroCheckpointSaved(const QString& path);
    void onRetroFinished(bool stopped);

    void onSplicePositionInternal(quint64 generation, const QString& sfen, const QStringList& pv,
                                  int removedPieces, int verifyQueries);
    void onSpliceProgressInternal(quint64 generation, const TsumeSpliceRunner::Stats& stats);
    void onSpliceWatcherFinished();

private:
    void emitRandomProgress();

    TsumeshogiGenerator* m_random = nullptr;
    TsumeRetrogradeGenerator* m_retro = nullptr;
    QFutureWatcher<TsumeSpliceRunner::Stats> m_spliceWatcher;
    CancelFlag m_spliceCancel;
    bool m_spliceRunning = false;
    bool m_stopRequested = false;
    std::uint64_t m_spliceGeneration = 0;
    std::uint64_t m_spliceWatcherGen = 0;
    TsumeGenerationRequest m_lastRequest;
    TsumeRandomProgress m_randomProgress;
    QDateTime m_lastStartedAt;
};

#endif // TSUMEGENERATORRUNNER_H
