#ifndef TSUMESHOGIGENERATOR_H
#define TSUMESHOGIGENERATOR_H

/// @file tsumeshogigenerator.h
/// @brief 詰将棋局面の自動生成（候補の待ち行列・問い合わせの中継・結果の集計）

#include "asynctaskrunner.h"
#include "tsumecertificationpipeline.h"
#include "tsumelocalsolver.h"
#include "tsumeshogipositiongenerator.h"

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <memory>

class AsyncMateQueryDriver;
class MateEngineClientBackend;
class TsumeMateEngineClient;

/**
 * @brief 詰将棋局面の自動生成
 *
 * ワーカースレッドでランダム局面を作って内蔵探索で候補を選び（バッチ）、候補を1つずつ TsumeCertificationPipeline で
 * 採択か棄却まで進める。外部 USI・内蔵 df-pn とも単一の TsumeMateEngineClient + MateEngineClientBackend +
 * AsyncMateQueryDriver(TimeoutPolicy::Abort) で駆動する。
 * このクラスは候補の待ち行列・問い合わせの中継・結果の集計（重複の除外・上限・進捗）だけを行う。
 * 判定できない・中断した候補は採択しない。大域的な最少駒数を保証するものではない。
 */
class TsumeshogiGenerator : public QObject
{
    Q_OBJECT

public:
    struct Settings {
        QString enginePath;
        QString engineName;
        int targetMoves = 3;         ///< 目標手数（奇数: 1,3,5,7,...）
        int timeoutMs = 5000;        ///< 候補探索・各トリミング探索・各余詰検査全体の時間(ms)
        int maxPositionsToFind = 10; ///< 見つける局面数の上限（0=無制限）
        bool allowFinalMoveAlternatives = true; ///< 主手順の最終手の複数解を許容する（最終手余詰）
        TsumeshogiPositionGenerator::Settings posGenSettings;

        /// 範囲（TsumeshogiSettings::GeneratorLimits。GUI と CLI で共通）に収め、目標手数を奇数にした値
        Settings normalized() const;
    };

    explicit TsumeshogiGenerator(QObject* parent = nullptr);
    ~TsumeshogiGenerator() override;

    void start(const Settings& settings);
    void stop();
    bool isRunning() const { return m_running; }

signals:
    void positionFound(const QString& sfen, const QStringList& pv);
    void progressUpdated(int tried, int found, qint64 elapsedMs);
    void searchPhaseStarted();                       ///< 探索フェーズに入った（開始時・候補の検査や除去を終えたとき）
    void trimmingProgress(int candidate, int total); ///< トリミング中の候補進捗（candidate は 1 始まり）
    void verificationProgress(int queries);
    void verificationStatsUpdated(int rejected, int inconclusive);
    void finished();
    void errorOccurred(const QString& message);

private slots:
    void onEngineReady();
    void onQueryStarted();
    void onCandidateFinished();
    void onUnsupported();
    void onNoResponse();
    void onEngineError(const QString& message);
    void onProgressTimerTimeout();
    void onBatchReady();

private:
    friend class TestTsumeshogiVerification;

    /// 単一の TsumeMateEngineClient + MateEngineClientBackend + AsyncMateQueryDriver を構築して接続する
    void createClient();
    void startBatchGeneration();
    void startNextCandidate();
    /// 候補の棄却の数を集計に足す（増えたら知らせる）
    void reportCandidateStats();
    void publish(const TsumeCertificationPipeline::Outcome& outcome);
    /// 生成を終える（finished を出す）
    void finish();
    void cleanup();

    Settings m_settings;
    bool m_running = false;
    bool m_useBuiltin = false;

    TsumeMateEngineClient* m_client = nullptr;     ///< parent ownership。後始末は cleanup() の deleteLater
    MateEngineClientBackend* m_backend = nullptr;  ///< m_client の子
    AsyncMateQueryDriver* m_driver = nullptr;      ///< m_client の子
    std::unique_ptr<TsumeCertificationPipeline> m_job; ///< 調べている候補
    int m_jobRejectedReported = 0;                 ///< m_job の棄却のうち集計に足した数
    int m_jobInconclusiveReported = 0;

    int m_generatedCount = 0;    ///< 生成して内蔵探索で選別した局面数（候補以外を含む）
    int m_foundCount = 0;        ///< 発見局面数
    QSet<QString> m_foundSfens;  ///< 発見済みSFEN（重複排除用）
    int m_verificationRejected = 0;
    int m_verificationInconclusive = 0;
    int m_screenUnknownCount = 0; ///< 事前選別が時間切れで未確定のままキューに積んだ局面数（終了時にログへ出す）

    QElapsedTimer m_elapsedTimer; ///< 全体経過時間
    QTimer m_progressTimer;       ///< プログレス更新タイマー

    // バッチ生成
    AsyncTaskRunner<TsumeLocalSolver::ScreenBatch> m_batchTask; ///< バッチ生成の非同期ランナー
    QStringList m_positionQueue;                                ///< 事前選別を通った候補局面のキュー
    bool m_waitingForPositions = false;                         ///< キュー空で生成待ちフラグ
};

#endif // TSUMESHOGIGENERATOR_H
