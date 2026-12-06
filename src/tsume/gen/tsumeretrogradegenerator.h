#ifndef TSUMERETROGRADEGENERATOR_H
#define TSUMERETROGRADEGENERATOR_H

/// @file tsumeretrogradegenerator.h
/// @brief 詰み局面からの逆算・盤面編集・余詰リペア・多層ビームサーチによる長手数詰将棋自動生成器

#include "boundedcache.h"
#include "mateoracle.h"
#include "threadtypes.h"
#include "tsumecertificationpipeline.h"
#include "tsumefirstmovecheck.h"
#include "tsumeimmunefilter.h"
#include "tsumematecache.h"
#include "tsumeretrogradebeam.h"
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

class TsumeLocalSolver;
class TsumeMateEngineClient;

/**
 * @brief 詰み局面（0手）または種局面から逆算・駒追加移動・余詰リペアで長手数詰将棋を育成・厳密証明する生成器
 *
 * GUI・CLI から共通利用できる QObject として設計されている。エンジンへの問い合わせと、その答えで
 * 何をするか（候補の評価 → 初手余詰の検査 → 厳密証明）の順番を受け持つ。エンジンを使わない部分は別の部品:
 * 探索の状態と候補の供給は TsumeRetrogradeBeam、エンジンの起動・問い合わせ・再起動は TsumeMateQueryLink、
 * 内蔵探索による事前ふるい分けは TsumeLocalScreen、初手余詰の軽い検査は TsumeFirstMoveCheck、
 * 厳密証明は TsumeStrictCertifier、途中保存ファイルの形式は TsumeRetrogradeCheckpoint。
 * - 多層ビームサーチ（手数層ごとに有望・多様な局面を保持）
 * - 案B 長手数ヒューリスティック（駒余りゼロ優先・玉移動距離・捨駒・合駒・展開回数制御）
 * - 初手余詰検出と標的型リペアキュー
 * - 目標手数到達後の完全厳密証明（TsumeStrictCertifier: 全主手順一意・駒余りなし・全1枚除去）
 * - KomoringHeights 向け MinLength セッション設定と askWithin（自然終了のみ確定）＋タイムアウト時自動再起動
 * - チェックポイントの原子的保存（QSaveFile）と完全再開（厳密検証キャッシュ含む）
 */
class TsumeRetrogradeGenerator : public QObject
{
    Q_OBJECT

public:
    using Settings = TsumeRetrogradeSettings;
    using Progress = TsumeRetrogradeProgress;

    /// 採択した局面
    using FoundPosition = TsumeRetrogradeBeam::FoundPosition;

    explicit TsumeRetrogradeGenerator(QObject* parent = nullptr);
    ~TsumeRetrogradeGenerator() override;

    /// 生成を開始する（resumeFromCheckpoint=true のときはチェックポイントを読み込んで再開）
    /// 読込エラー等の同期失敗は errorOccurred を出して false を返す。
    bool start(const Settings& settings);
    /// 安全に停止する（チェックポイント指定時は最新状態を保存してから finished を出す）
    void stop();
    bool isRunning() const { return m_running; }

    /// 実行中に外部（並列オーケストレータ等）から除外対象（"SFEN" または "SFEN moves ..."）を追加する
    void addExcludeLine(const QString& line);
    /// 実行中に外部から新しい種局面（"SFEN moves ..." 等）を追加する
    void addSeedLine(const QString& line);
    /// 実行中に外部から De Bruijn エクソン辞書へドナー作品（"SFEN moves ..."）を追加する
    void addDonorLine(const QString& line);
    /// 実行中に外部（並列オーケストレータ等）から獲得免疫の余詰エピトープ抗体を取り込む
    void addImmuneEpitope(const QString& token);

    /// 現在の進捗スナップショット
    Progress progress() const;
    /// これまでに採択した局面一覧（チェックポイントから復元した分も含む）
    const QList<FoundPosition>& foundPositions() const { return m_beam.foundPositions(); }
    /// 現在のチェックポイント JSON（テスト・永続化用）
    QJsonObject buildCheckpointJson() const;
    /// チェックポイントファイルへ原子的に保存する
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

private:
    enum class ActiveMode {
        Idle,
        EvalCandidate,
        FirstMoveCheck,
        Certifying,
    };

    /// 種局面・ドナー・除外の取り込みの段階（多いと時間がかかるので、driveNext() で時間を区切って取り込む）
    enum class IngestStage {
        Seeds,
        Donors,
        Excludes,
        Done,
    };

    bool loadCheckpointFile(const QString& path, QString* errorMessage);
    void saveCheckpointAsync();
    void waitForAsyncCheckpoint();
    /// 種局面・除外を時間を区切って取り込む。すべて取り込んだら true
    bool ingestInputs();
    /// 途中保存を書いてよいか（新しい生成で種局面を取り込み終える前は、書くと残りの種局面を失う）
    bool canSaveCheckpoint() const;
    void restartEngineForRecovery();
    void scheduleStep();
    void driveNext();
    void beginCertification(const TsumeRetrogradeBeam::PendingCertifyItem& item);
    void evaluateQueuedCandidates();
    void submitEvalAnswer(const MateAnswer& answer);
    void submitTargetCandidate(const MateAnswer& answer, int plies);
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
    /// 成長フェーズで分かった答え（無ければ nullptr）
    const MateAnswer* cachedAnswer(const QString& sfen) const;
    /// 再開前を含む経過時間
    qint64 elapsedMs() const;
    TsumeRetrogradeBeam::Config beamConfig() const;
    TsumeCertificationPipeline::Policy certifierPolicy() const;

    Settings m_settings;
    bool m_running = false;
    bool m_stopping = false;
    ActiveMode m_mode = ActiveMode::Idle;
    IngestStage m_ingestStage = IngestStage::Done;
    qsizetype m_ingestIndex = 0;
    std::uint64_t m_generation = 0;

    /// エンジンへの問い合わせの窓口（QObject parent 所有）
    TsumeMateEngineClient* m_engine = nullptr;
    QTimer m_stepTimer;
    QTimer m_progressTimer;
    QTimer m_checkpointTimer;
    QElapsedTimer m_sessionTimer;
    QFutureWatcher<bool> m_checkpointWatcher;
    QString m_asyncCheckpointPath;
    std::uint64_t m_asyncCheckpointGen = 0;

    /// 探索の状態（ビーム・待ち行列・既出の記録・統計・乱数）
    TsumeRetrogradeBeam m_beam;
    std::unique_ptr<TsumeLocalSolver> m_localSolver;
    CancelFlag m_cancelFlag;
    // 進行中の処理（どれも無ければ、評価待ちの候補を評価する）
    bool m_activeCertifierAllowTrim = true;
    std::optional<TsumeFirstMoveCheck> m_firstCheck;
    std::unique_ptr<TsumeCertificationPipeline> m_activeCertifier;
    TsumeRetrogradeBeam::EvalItem m_activeEval;

    // 成長フェーズ用キャッシュ（LRU）と厳密証明フェーズ用キャッシュ（共有・手数なし正規化キー）
    BoundedCache<std::string, MateAnswer, CacheEvictionPolicy::Lru> m_fastCache;
    TsumeMateCache m_strictCache;
    TsumeImmuneFilter::EpitopeLibrary m_immuneLib;
    int m_immuneSkipped = 0;
};

Q_DECLARE_METATYPE(TsumeRetrogradeGenerator::Progress)

#endif // TSUMERETROGRADEGENERATOR_H
