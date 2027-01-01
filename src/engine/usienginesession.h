#ifndef USIENGINESESSION_H
#define USIENGINESESSION_H

/// @file usienginesession.h
/// @brief USI エンジン1台への接続（起動・初期化・探索・終了）。GUI と CLI が共用する

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <optional>

#include "usiprotocolmachine.h"

class EngineProcessManager;

/**
 * @brief USI エンジン1台への接続
 *
 * プロセス（EngineProcessManager）・純粋状態機械（UsiProtocolMachine）・単一フェーズタイマーを持ち、
 * 起動から readyok まで、探索、ソフト復旧、終了を行う。
 * 初期化の間に頼まれたオプション・コマンド・探索は状態機械が保持し、初期化が終わってから順に実行する。
 * 探索は最後に頼まれたものだけを行い、探索中に次を頼まれたら stop を送って前の結果を捨ててから始める。
 */
class UsiEngineSession : public QObject
{
    Q_OBJECT

public:
    explicit UsiEngineSession(QObject* parent = nullptr);
    ~UsiEngineSession() override;

    /**
     * @brief エンジンを起動して初期化する。完了は ready、失敗は errorOccurred で知らせる
     *
     * 失敗（パスが空・実行できない・起動できない）は、同期では決して知らせない。必ずこの呼び出しから
     * 戻った後のイベントループで errorOccurred にする。知らせる前に quit()・次の起動をしたら、その失敗は知らせない。
     */
    void startAsync(const QString& enginePath, const QString& engineName);
    /// 起動して usi〜usiok だけ行う（エンジンの登録。名前・作者・オプションは reported*() に残る）
    void probeAsync(const QString& enginePath);
    /// 起動・usiok・readyok のそれぞれを待つ上限を1つの値にする（決めなければ、起動と usiok は5秒、readyok は30秒）
    void setInitializationTimeoutMs(int timeoutMs) { m_initializationTimeoutMs = m_readyTimeoutMs = qMax(1, timeoutMs); }
    /// プロセスを止める（quit を送り、応答がなければ強制終了する）
    void quit();
    /// 対局の終局手順（探索中なら stop → gameover <result> → quit）を原子的に実行する
    void finishGame(GameOverResult result);

    // --- 状態参照 ---
    bool isRunning() const;
    /// 起動待ちか初期化中か
    bool isInitializing() const { return m_machine.isInitializing(); }
    /// 初期化が完了して生存中か（Ready / Syncing / Searching / Stopping）
    bool isInitialized() const { return m_machine.isInitialized(); }
    bool isReady() const { return m_machine.isReady(); }
    bool isSyncing() const { return m_machine.isSyncing(); }
    bool isRecovering() const { return m_machine.isRecovering(); }
    bool isSearching() const { return m_machine.isSearching(); }
    bool isPondering() const { return m_machine.isPondering(); }
    std::optional<UsiSearchMode> searchMode() const { return m_machine.searchMode(); }
    UsiErrorKind lastErrorKind() const { return m_machine.lastErrorKind(); }

    // --- オプションとエンジンの報告 ---
    void setLaunchOptions(const EngineProfileStore::LaunchOptions& options) { m_machine.setLaunchOptions(options); }
    void setSessionOptions(const QList<QPair<QString, QString>>& options) { m_machine.setSessionOptions(options); }
    bool isPonderEnabled() const { return m_machine.isPonderEnabled(); }
    QString reportedEngineName() const { return m_machine.reportedEngineName(); }
    QString reportedEngineAuthor() const { return m_machine.reportedEngineAuthor(); }
    QStringList reportedOptionLines() const { return m_machine.reportedOptionLines(); }
    const QList<UsiProtocolMachine::ReportedOptionEntry>& reportedOptionEntries() const
    {
        return m_machine.reportedOptionEntries();
    }
    std::optional<EngineOption> reportedOption(const QString& name) const { return m_machine.reportedOption(name); }

    // --- 探索・同期・コマンド ---
    using UsiSearchResolver = std::function<std::optional<UsiSearchRequest>()>;

    /**
     * @brief 探索を頼む（最後に頼んだものだけを行う）
     * @return 局面が空、またはセッションが未起動・失敗状態なら false
     */
    bool search(const UsiSearchRequest& request);
    /**
     * @brief Ready 到達直前に最新の探索依頼（持ち時間・期限等）を解決して開始する
     * @return resolver が空、またはセッションが未起動・失敗状態なら false
     */
    bool searchDeferred(UsiSearchResolver resolver);
    /// 最後に頼んだ探索をできるだけ早く終わらせる（結果は届く）。まだ始めていなければ、始めてすぐ stop を送る
    void stop();
    /// 最後に頼んだ探索を取りやめる（結果は知らせない。探索中なら stop を送り、結果を捨てる）
    void cancelSearch();
    /// 探索・初期化の結果を待つのをやめる（遅れて届いた結果は知らせない）
    void cancelCurrentOperation();
    /// 先読み中に予想が当たったときに ponderhit を送る（replyTimeoutMs > 0 で応答期限タイマーを張る）
    bool sendPonderHit(int replyTimeoutMs = 0);
    /// タイムアウト後にプロセスを生かしたままソフト復旧する（成否は recoveryFinished(bool)）
    void recoverAfterTimeoutAsync(int stopTimeoutMs = 3000, int readyTimeoutMs = 3000, bool sendUsiNewGame = true);
    void sendSetOption(const QString& name, const QString& value);
    void sendConsoleCommand(const QString& command);
    void sendUsiNewGame();
    void sendGameOver(GameOverResult result);

    EngineProcessManager* process() const { return m_process; }

#ifdef SHOGIBOARDQ_TESTING
    /// テスト用: OS プロセス無しで Ready 状態へ直接遷移する
    void simulateReadyForTesting()
    {
        m_recoveryFailurePending = false;
        m_deferredSearch.reset();
        m_phaseTimer.stop();
        m_machine.forceReadyForTesting();
    }
    /// テスト用: エンジン出力1行を直接状態機械へ投入する
    void injectLineForTesting(const QString& line)
    {
        onDataReceived(line);
    }
#endif

signals:
    void ready();
    void errorOccurred(const QString& message);
    /// 探索の結果が replyTimeoutMs までに届かなかった
    void searchTimedOut();
    /// recoverAfterTimeoutAsync() の完了（true ならプロセスを維持したまま次探索可能）
    void recoveryFinished(bool ok);
    /// 探索の局面が決まった（position を送る直前）
    void positionChanged(const UsiPosition& position);
    /// 探索を始める（go を送る直前）
    void searchStarted();
    void bestMoveReceived(const UsiBestMove& result);
    void checkmateReceived(const UsiCheckmate& result);
    /// 探索が終わった（結果を知らせた後、または取り消した探索の結果を受け取った後）
    void searchEnded();
    void infoReceived(const UsiInfo& info);
    /// 探索を打ち切った（遅れて届く info は表示しない）
    void searchResultsDiscarded();

private slots:
    void onProcessStarted();
    void onDataReceived(const QString& line);
    void onProcessExited();
    void onProcessError(QProcess::ProcessError error, const QString& message);
    void onPhaseTimerTimeout();
    void reportLaunchFailure();
    void reportRecoveryFailure();

private:
    /// Ready 到達直前に解決する遅延探索スロット（last-request-wins で常に最大 1 件）
    struct DeferredSearchSlot {
        quint64 id = 0;
        UsiSearchResolver resolver;
    };

    void launch(const QString& enginePath, bool probeOnly);
    void executeEffects(UsiEffects effects);
    void executeEffect(UsiEffect&& effect, const QPointer<UsiEngineSession>& guard);
    void startQueuedSearch(UsiQueuedSearch&& queued, const QPointer<UsiEngineSession>& guard);

    EngineProcessManager* m_process = nullptr; ///< QObject parent 所有
    UsiProtocolMachine m_machine;
    std::optional<DeferredSearchSlot> m_deferredSearch;
    quint64 m_nextDeferredId = 0;
    QTimer m_phaseTimer;
    QElapsedTimer m_clock;
    int m_initializationTimeoutMs = 5000;
    /// エンジンは isready で評価関数（内蔵の NNUE は約 105 MB）を読み、数 GB の置換表を用意するので、usiok より長く待つ
    int m_readyTimeoutMs = 30000;
    bool m_recoveryFailurePending = false;
};

#endif // USIENGINESESSION_H
