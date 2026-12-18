#ifndef TSUMERETROGRADEGENERATOR_H
#define TSUMERETROGRADEGENERATOR_H

/// @file tsumeretrogradegenerator.h
/// @brief 詰み局面からの逆算・盤面編集・余詰リペア・多層ビームサーチによる長手数詰将棋自動生成器

#include "asynctaskrunner.h"
#include "mateoracle.h"
#include "threadtypes.h"
#include "tsumecertificationpipeline.h"
#include "tsumefirstmovecheck.h"
#include "tsumelocalsolver.h"
#include "tsumeretrogradebeam.h"
#include "tsumeretrogradecheckpointmanager.h"
#include "tsumeretrogradequerycache.h"
#include "tsumeretrogradescreener.h"
#include "tsumeretrogradesettings.h"
#include "tsumeshogiverifier.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>
#include <optional>
#include <variant>

class AsyncMateQueryDriver;
class MateEngineClientBackend;
class TsumeMateEngineClient;

/**
 * @brief 詰み局面（0手）または種局面から逆算・駒追加移動・余詰リペアで長手数詰将棋を育成・厳密証明する生成器
 *
 * 内部状態は std::variant<StateIdle, StateIngesting, StateEvaluating, StateFirstMoveChecking, StateCertifying>
 * として単一正本化し、ローカル事前選別・事前余詰検査・初手余詰初期化などの重い探索計算は
 * AsyncTaskRunner 経由でワーカースレッドへ逃がしてメインスレッドの応答性を保つ。
 * 2 層キャッシュ・免疫フィルタは TsumeRetrogradeQueryCache、チェックポイント永続化は
 * TsumeRetrogradeCheckpointManager へ委譲する。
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
    void onCertifierFinished();
    void onCertifierTimedOut();
    void onStepTimer();
    void onProgressTimer();
    void onPeriodicCheckpointRequested();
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

    void saveCheckpointAsync();
    bool ingestInputs(StateIngesting& ingest);
    bool canSaveCheckpoint() const;
    void restartEngineForRecovery();
    void scheduleStep();
    void driveNext();
    void beginCertification(const TsumeRetrogradeBeam::PendingCertifyItem& item);
    void evaluateQueuedCandidates();
    void submitEvalAnswer(const TsumeRetrogradeBeam::EvalItem& item, const MateAnswer& answer);
    void submitTargetCandidate(const TsumeRetrogradeBeam::EvalItem& item, const MateAnswer& answer,
                               const TsumeLineMetrics::Metrics& metrics);
    void handleScreenTaskResult(ScreenTaskResult&& res);
    void handlePreCookTaskResult(PreCookTaskResult&& res);
    void handleFirstMoveInitResult(FirstMoveInitResult&& res);
    void startFirstMoveCheck(const QString& sfen, const QStringList& pv,
                             const TsumeLineMetrics::Metrics& metrics, bool fromRepair);
    void stepFirstMoveCheck();
    void submitFirstMoveCheckAnswer(const MateAnswer& answer);
    void finishFirstMoveCheck();
    void startCertifierDriver();
    void finishCertifier();
    void askEngine(const QString& sfen, int limitMs, bool strictInfinite, int maxPlies = 0);
    void handleQueryUnknownOrTimeout(bool dueToTimeout);
    bool stopRunInternal();
    void finishRun(bool stopped);
    void failRun(const QString& message);
    const MateAnswer* cachedAnswer(const QString& sfen) const;
    qint64 elapsedMs() const;
    TsumeRetrogradeBeam::Config beamConfig() const;
    TsumeCertificationPipeline::Policy certifierPolicy() const;

    Settings m_settings;
    bool m_running = false;
    bool m_stopping = false;
    RunState m_state = StateIdle{};

    /// チェックポイント復元直後、インジェスト完了まで保留する厳密証明パイプライン
    TsumeRetrogradeCheckpointManager::RestoredCertifier m_resumedCertifier;

    TsumeMateEngineClient* m_engine = nullptr;    ///< QObject parent 所有
    MateEngineClientBackend* m_backend = nullptr; ///< QObject parent 所有
    AsyncMateQueryDriver* m_driver = nullptr;     ///< QObject parent 所有
    QTimer m_stepTimer;
    QTimer m_progressTimer;
    QElapsedTimer m_sessionTimer;
    TsumeRetrogradeCheckpointManager m_checkpoints;

    TsumeRetrogradeBeam m_beam;
    std::shared_ptr<TsumeLocalSolver> m_localSolver;
    AsyncTaskRunner<LocalTaskResult> m_localRunner;
    TsumeRetrogradeQueryCache m_queryCache;
};

Q_DECLARE_METATYPE(TsumeRetrogradeGenerator::Progress)

#endif // TSUMERETROGRADEGENERATOR_H
