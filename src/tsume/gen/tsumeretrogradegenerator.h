#ifndef TSUMERETROGRADEGENERATOR_H
#define TSUMERETROGRADEGENERATOR_H

/// @file tsumeretrogradegenerator.h
/// @brief 詰み局面からの逆算・盤面編集・余詰リペア・多層ビームサーチによる長手数詰将棋自動生成器

#include "asynctaskrunner.h"
#include "boundedcache.h"
#include "mateoracle.h"
#include "threadtypes.h"
#include "tsumecertificationpipeline.h"
#include "tsumefirstmovecheck.h"
#include "tsumeimmunefilter.h"
#include "tsumelocalsolver.h"
#include "tsumematecache.h"
#include "tsumeretrogradebeam.h"
#include "tsumeretrogradescreener.h"
#include "tsumeretrogradesettings.h"
#include "tsumeshogiverifier.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>

class TsumeMateEngineClient;

/**
 * @brief 詰み局面（0手）または種局面から逆算・駒追加移動・余詰リペアで長手数詰将棋を育成・厳密証明する生成器
 *
 * 内部状態は std::variant<StateIdle, StateIngesting, StateEvaluating, StateFirstMoveChecking, StateCertifying>
 * として単一正本化し、ローカル事前選別・事前余詰検査・初手余詰初期化などの重い探索計算は
 * AsyncTaskRunner 経由でワーカースレッドへ逃がしてメインスレッドの応答性を保つ。
 */
class TsumeRetrogradeGenerator : public QObject
{
    Q_OBJECT

public:
    using Settings = TsumeRetrogradeSettings;
    using Progress = TsumeRetrogradeProgress;
    using FoundPosition = TsumeRetrogradeBeam::FoundPosition;

    explicit TsumeRetrogradeGenerator(QObject* parent = nullptr);
    ~TsumeRetrogradeGenerator() override;

    bool start(const Settings& settings);
    void stop();
    bool isRunning() const { return m_running; }

    void addExcludeLine(const QString& line);
    void addSeedLine(const QString& line);
    void addDonorLine(const QString& line);
    void addImmuneEpitope(const QString& token);

    Progress progress() const;
    const QList<FoundPosition>& foundPositions() const { return m_beam.foundPositions(); }
    QJsonObject buildCheckpointJson() const;
    bool saveCheckpointNow(QString* errorMessage = nullptr);

signals:
    void positionFound(const QString& sfen, const QStringList& pv, int removedPieces, int verifyQueries);
    void immuneEpitopeLearned(const QString& token);
    void progressUpdated(const TsumeRetrogradeGenerator::Progress& progress);
    void checkpointSaved(const QString& path);
    void finished(bool stopped);
    void errorOccurred(const QString& message);

private slots:
    void onEngineReady();
    void onQuerySent();
    void onOracleAnswered(const MateAnswer& answer, qint64 elapsedMs);
    void onEngineUnsupported();
    void onShortestMateUnsupported();
    void onEngineUnresponsive();
    void onOracleTimedOut();
    void onOracleError(const QString& message, bool duringStartup);
    void onStepTimer();
    void onProgressTimer();
    void onCheckpointTimer();
    void onAsyncCheckpointFinished();
    void onLocalTaskFinished();

private:
    struct StateIdle {};

    struct StateIngesting {
        enum class Stage {
            Seeds,
            SeedExonsOnly, ///< チェックポイント再開時に種局面由来エクソンだけを辞書へ復元する段階
            Donors,
            Excludes,
        };
        Stage stage = Stage::Seeds;
        qsizetype index = 0;
    };

    struct StateEvaluating {
        TsumeRetrogradeBeam::EvalItem item;
    };

    struct StateFirstMoveChecking {
        TsumeFirstMoveCheck check;
    };

    struct StateCertifying {
        std::unique_ptr<TsumeCertificationPipeline> certifier;
        bool allowTrim = true;
    };

    using RunState = std::variant<
        StateIdle,
        StateIngesting,
        StateEvaluating,
        StateFirstMoveChecking,
        StateCertifying>;

    struct ScreenTaskResult {
        TsumeRetrogradeBeam::EvalItem item;
        TsumeRetrogradeScreener::Outcome outcome = TsumeRetrogradeScreener::Outcome::Reject;
        MateAnswer answer;
        QList<TsumeRetrogradeBeam::EvalItem> remaining;
    };

    struct PreCookTaskResult {
        QString targetSfen;
        QStringList targetPv;
        bool fromRepair = false;
        TsumeLocalSolver::MainLineCook cook;
    };

    struct FirstMoveInitResult {
        std::optional<TsumeFirstMoveCheck> check;
    };

    using LocalTaskResult = std::variant<
        std::monostate,
        ScreenTaskResult,
        PreCookTaskResult,
        FirstMoveInitResult>;

    bool loadCheckpointFile(const QString& path, QString* errorMessage);
    void saveCheckpointAsync();
    void waitForAsyncCheckpoint();
    bool ingestInputs(StateIngesting& ingest);
    bool canSaveCheckpoint() const;
    void restartEngineForRecovery();
    void scheduleStep();
    void driveNext();
    void beginCertification(const TsumeRetrogradeBeam::PendingCertifyItem& item);
    void evaluateQueuedCandidates();
    void submitEvalAnswer(const TsumeRetrogradeBeam::EvalItem& item, const MateAnswer& answer);
    void submitTargetCandidate(const TsumeRetrogradeBeam::EvalItem& item, const MateAnswer& answer, int plies);
    void handleScreenTaskResult(ScreenTaskResult&& res);
    void handlePreCookTaskResult(PreCookTaskResult&& res);
    void handleFirstMoveInitResult(FirstMoveInitResult&& res);
    void startFirstMoveCheck(const QString& sfen, const QStringList& pv,
                             const TsumeLineMetrics::Metrics& metrics, bool fromRepair);
    void stepFirstMoveCheck();
    void submitFirstMoveCheckAnswer(const MateAnswer& answer);
    void finishFirstMoveCheck();
    void stepCertifier();
    void submitCertifierAnswer(const MateAnswer& answer, qint64 elapsedMs);
    void finishCertifier();
    void askEngine(const QString& sfen, int limitMs, bool strictInfinite, int maxPlies = 0);
    void handleQueryUnknownOrTimeout(bool dueToTimeout);
    void finishRun(bool stopped);
    void failRun(const QString& message);
    void insertFastCache(const std::string& key, const MateAnswer& answer);
    const MateAnswer* cachedAnswer(const QString& sfen) const;
    qint64 elapsedMs() const;
    TsumeRetrogradeBeam::Config beamConfig() const;
    TsumeCertificationPipeline::Policy certifierPolicy() const;

    Settings m_settings;
    bool m_running = false;
    bool m_stopping = false;
    RunState m_state = StateIdle{};
    std::uint64_t m_generation = 0;

    /// チェックポイント復元直後、インジェスト完了まで保留する厳密証明パイプライン
    std::unique_ptr<TsumeCertificationPipeline> m_resumedCertifier;
    bool m_resumedCertifierAllowTrim = true;

    TsumeMateEngineClient* m_engine = nullptr; ///< QObject parent 所有
    QTimer m_stepTimer;
    QTimer m_progressTimer;
    QTimer m_checkpointTimer;
    QElapsedTimer m_sessionTimer;
    QFutureWatcher<bool> m_checkpointWatcher;
    QString m_asyncCheckpointPath;
    std::uint64_t m_asyncCheckpointGen = 0;

    TsumeRetrogradeBeam m_beam;
    std::shared_ptr<TsumeLocalSolver> m_localSolver;
    AsyncTaskRunner<LocalTaskResult> m_localRunner;

    BoundedCache<std::string, MateAnswer, CacheEvictionPolicy::Lru> m_fastCache;
    TsumeMateCache m_strictCache;
    TsumeImmuneFilter::EpitopeLibrary m_immuneLib;
    int m_immuneSkipped = 0;
};

Q_DECLARE_METATYPE(TsumeRetrogradeGenerator::Progress)

#endif // TSUMERETROGRADEGENERATOR_H
