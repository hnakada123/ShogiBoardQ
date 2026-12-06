#ifndef USIPROTOCOLMACHINE_H
#define USIPROTOCOLMACHINE_H

/// @file usiprotocolmachine.h
/// @brief USI エンジン1台の純粋状態機械（std::variant による排他的状態管理・単一正本）

#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <variant>
#include <vector>

#include "engineoption.h"
#include "engineprofilestore.h"
#include "usigotime.h"
#include "usiinfo.h"
#include "usimessages.h"
#include "usiposition.h"

/// USI セッションのエラー種別
enum class UsiErrorKind {
    None,
    LaunchFailed,      ///< パスが空・実行不可・起動拒否
    StartTimeout,      ///< プロセス起動タイムアウト
    HandshakeTimeout,  ///< usiok / readyok タイムアウト
    ProcessCrashed,    ///< QProcess エラー（クラッシュ・入出力エラー等）
    ProcessExited,     ///< 予期しないプロセス終了
    StopTimeout,       ///< abandonSearch / cancel 後の bestmove 無応答
    ProtocolError,     ///< bestmove フォーマット不正等
};

/// 探索の種類（Searching / Stopping 中のみ有効）
enum class UsiSearchMode {
    Main,
    Ponder,
    Mate,
};

/// 探索1回の依頼
struct UsiSearchRequest {
    UsiPosition position;      ///< 探索する局面（空の依頼は受け付けない）
    UsiGo go;                  ///< go の種類と時間
    /// 始める直前に go を決める（あれば go の代わりに使う。nullopt を返した場合は時間切れ等として開始しない）
    std::function<std::optional<UsiGo>()> goAtStart;
    /// position の前に送るオプション（検討の候補手の数など。前の探索を止めた後に送る）
    QList<QPair<QString, QString>> options;
    /// position の前に usinewgame を送る（置換表をリセットする詰み探索など）
    bool sendUsiNewGameBefore = false;
    int stopAfterMs = 0;       ///< この時間が過ぎたら stop を送る（0 は送らない）
    /// 結果を待つ時間。stopAfterMs があれば stop の後から、なければ go の後から数える（0 は待ち続ける）。
    /// 過ぎたら searchTimedOut を知らせる
    int replyTimeoutMs = 0;

    /// 制限時間を過ぎても答えない詰み探索に stop を送るまでの余裕
    static constexpr int kMateStopMarginMs = 5000;
    /// stop を送った後に結果を待つ上限
    static constexpr int kStopReplyMs = 3000;

    /// 詰み探索（go mate）の依頼
    static UsiSearchRequest mate(const UsiPosition& position, int timeLimitMs, bool resetHashBefore = false)
    {
        UsiSearchRequest request;
        request.position = position;
        request.go = UsiGo::mate(timeLimitMs);
        request.sendUsiNewGameBefore = resetHashBefore;
        if (timeLimitMs > 0) {
            request.stopAfterMs = timeLimitMs + kMateStopMarginMs;
            request.replyTimeoutMs = kStopReplyMs;
        }
        return request;
    }
};

/// 待機中の探索依頼（開始直後に stop するかを含む）
struct UsiQueuedSearch {
    UsiSearchRequest request;
    bool stopImmediately = false;
};

/// 初期化完了後に順に送る保留操作
struct UsiPendingInitOps {
    QList<QPair<QString, QString>> options;
    QStringList consoleCommands;
    std::optional<UsiQueuedSearch> search;
};

// ============================================================
// 排他的状態（std::variant メンバ）
// ============================================================

struct UsiStateIdle {};

struct UsiStateLaunchFailed {
    UsiErrorKind kind = UsiErrorKind::LaunchFailed;
    QString message;
};

struct UsiStateStartingProcess {
    bool probeOnly = false;
    int timeoutMs = 5000;
    UsiPendingInitOps pending;
};

struct UsiStateHandshaking {
    enum class Step { WaitingUsiOk, WaitingReadyOk };
    Step step = Step::WaitingUsiOk;
    bool probeOnly = false;
    int timeoutMs = 5000;
    UsiPendingInitOps pending;
};

struct UsiStateReady {};

struct UsiStateSyncing {
    enum class Purpose { Explicit, Recovery };
    Purpose purpose = Purpose::Explicit;
    int timeoutMs = 3000;
    std::optional<UsiQueuedSearch> nextSearch;
};

/// 実行中または停止待ちの探索コンテキスト（UsiStateSearching / UsiStateStopping で共有）
struct UsiActiveSearch {
    UsiSearchMode mode = UsiSearchMode::Main;
    UsiPosition position;
    qint64 startTimeMs = 0;
    UsiScore bestScore;
    int replyTimeoutMs = 0;
    bool timedOutNotified = false;
};

struct UsiStateSearching {
    UsiActiveSearch search;
    int stopAfterMs = 0;
};

struct UsiStateStopping {
    enum class Reason {
        UserStop,        ///< stop() / stopAfterMs 満了 → 結果を通知 (stopped=true)
        AbandonForNext,  ///< 次探索切替 → 結果を破棄し回収後に nextSearch を開始
        CancelOnly,      ///< cancelSearch / cancelCurrentOperation → 結果を破棄し Ready へ
        Recovering,      ///< recoverAfterTimeoutAsync → 結果を破棄し Syncing(Recovery) へ
    };
    Reason reason = Reason::UserStop;
    UsiActiveSearch search;
    std::optional<UsiQueuedSearch> nextSearch;
    int recoveryReadyTimeoutMs = 3000;
    bool recoverySendUsiNewGame = true;
};

struct UsiStateFailed {
    UsiErrorKind kind = UsiErrorKind::ProtocolError;
    QString message;
};

using UsiState = std::variant<
    UsiStateIdle,
    UsiStateLaunchFailed,
    UsiStateStartingProcess,
    UsiStateHandshaking,
    UsiStateReady,
    UsiStateSyncing,
    UsiStateSearching,
    UsiStateStopping,
    UsiStateFailed>;

// ============================================================
// 状態遷移から返される型付きエフェクト
// ============================================================

struct UsiEffectSendCommand { QString command; };
struct UsiEffectStopProcess {};
struct UsiEffectArmTimer { int timeoutMs = 0; };       ///< >0 で単一タイマー開始、<=0 で停止
struct UsiEffectScheduleLaunchFailure {};
struct UsiEffectScheduleRecoveryFailure {};
struct UsiEffectEmitReady {};
struct UsiEffectEmitPositionChanged { UsiPosition position; };
struct UsiEffectEmitSearchStarted {};
struct UsiEffectEmitBestMove { UsiBestMove result; };
struct UsiEffectEmitCheckmate { UsiCheckmate result; };
struct UsiEffectEmitSearchEnded {};
struct UsiEffectEmitInfo { UsiInfo info; };
struct UsiEffectEmitSearchDiscarded {};
struct UsiEffectEmitSearchTimedOut {};
struct UsiEffectEmitReadySynced { bool ok = false; };
struct UsiEffectEmitRecoveryFinished { bool ok = false; };
struct UsiEffectEmitError { UsiErrorKind kind = UsiErrorKind::ProtocolError; QString message; };
struct UsiEffectStartQueuedSearch { UsiQueuedSearch queued; };

using UsiEffect = std::variant<
    UsiEffectSendCommand,
    UsiEffectStopProcess,
    UsiEffectArmTimer,
    UsiEffectScheduleLaunchFailure,
    UsiEffectScheduleRecoveryFailure,
    UsiEffectEmitReady,
    UsiEffectEmitPositionChanged,
    UsiEffectEmitSearchStarted,
    UsiEffectEmitBestMove,
    UsiEffectEmitCheckmate,
    UsiEffectEmitSearchEnded,
    UsiEffectEmitInfo,
    UsiEffectEmitSearchDiscarded,
    UsiEffectEmitSearchTimedOut,
    UsiEffectEmitReadySynced,
    UsiEffectEmitRecoveryFinished,
    UsiEffectEmitError,
    UsiEffectStartQueuedSearch>;

using UsiEffects = std::vector<UsiEffect>;

/**
 * @brief USI エンジン1台の純粋状態機械
 *
 * QObject・QTimer・QProcess を持たず、型付きイベントを受け取って状態遷移を確定し、
 * 実行すべきエフェクト列（送信コマンド・単一タイマー更新・シグナル発火）を返す。
 * これにより全遷移の不変条件（単一タイマー、state-first/emit-last、不正遷移拒否）を構造的に保証する。
 */
class UsiProtocolMachine
{
public:
    UsiProtocolMachine() = default;

    // --- 状態参照 ---
    const UsiState& state() const { return m_state; }
    bool isIdle() const { return std::holds_alternative<UsiStateIdle>(m_state); }
    bool isInitializing() const;
    bool isInitialized() const;
    bool isReady() const { return std::holds_alternative<UsiStateReady>(m_state); }
    bool isSyncing() const { return std::holds_alternative<UsiStateSyncing>(m_state); }
    bool isRecovering() const;
    bool isSearching() const;
    bool isPondering() const;
    std::optional<UsiSearchMode> searchMode() const;
    UsiErrorKind lastErrorKind() const { return m_lastErrorKind; }
    QString lastErrorMessage() const { return m_lastErrorMessage; }

    // --- オプション設定とエンジンの報告 ---
    void setLaunchOptions(const EngineProfileStore::LaunchOptions& options) { m_launchOptions = options; }
    void setSessionOptions(const QList<QPair<QString, QString>>& options) { m_sessionOptions = options; }
    bool isPonderEnabled() const { return m_launchOptions.ponderEnabled; }
    QString reportedEngineName() const { return m_reportedEngineName; }
    QString reportedEngineAuthor() const { return m_reportedEngineAuthor; }
    QStringList reportedOptionLines() const { return m_reportedOptionLines; }
    std::optional<EngineOption> reportedOption(const QString& name) const;

    // --- 起動・終了・エラーイベント ---
    UsiEffects beginStartup(int timeoutMs, bool probeOnly);
    UsiEffects onLaunchFailed(UsiErrorKind kind, const QString& message);
    UsiEffects deliverLaunchFailure();
    UsiEffects onProcessStarted();
    UsiEffects onProcessError(UsiErrorKind kind, const QString& message);
    UsiEffects onProcessExited();
    UsiEffects quit();
    UsiEffects finishGame(GameOverResult result);

    // --- 探索・同期・キャンセル・復旧イベント ---
    /// 探索を受け付けた場合は true。即開始すべき場合は effects に UsiEffectStartQueuedSearch が入る
    bool requestSearch(const UsiSearchRequest& request, UsiEffects& effects);
    /// Ready 状態で解決済みの go を使って探索を開始する（goAtStart 評価後に呼ぶ）
    bool startResolvedSearch(const UsiSearchRequest& request, const UsiGo& resolvedGo,
                             bool stopImmediately, qint64 nowMs, UsiEffects& effects);
    UsiEffects stop();
    UsiEffects cancelSearch();
    UsiEffects cancelCurrentOperation();
    bool sendPonderHit(qint64 nowMs, UsiEffects& effects);
    bool requestReadySync(int timeoutMs, UsiEffects& effects);
    UsiEffects recoverAfterTimeout(int stopTimeoutMs, int readyTimeoutMs, bool sendUsiNewGame);
    UsiEffects sendSetOption(const QString& name, const QString& value);
    UsiEffects sendConsoleCommand(const QString& command);
    UsiEffects sendUsiNewGame();
    UsiEffects sendGameOver(GameOverResult result);

    // --- 受信・単一タイマー満了イベント ---
    UsiEffects onLineReceived(const QString& line, qint64 nowMs);
    UsiEffects onPhaseTimerFired(const QString& currentEnginePath);

    /// テスト用: OS プロセス無しで Ready 状態へ直接遷移する
    void forceReadyForTesting();

private:
    static bool isValidOptionName(QStringView name);
    static std::optional<QString> formatSetOption(const QString& name, const QString& value);
    static UsiSearchMode modeOf(const UsiGo& go);
    void clearReportedInfo();
    void appendConfiguredOptions(UsiEffects& effects) const;
    void failTo(UsiErrorKind kind, const QString& message, UsiEffects& effects);
    void handleUsiOk(UsiEffects& effects);
    void handleReadyOk(UsiEffects& effects);
    void handleBestMove(const QString& line, qint64 nowMs, UsiEffects& effects);
    void handleCheckmate(const UsiCheckmate& checkmate, UsiEffects& effects);
    void handleInfo(const UsiInfo& info, UsiEffects& effects);
    void transitionToStopping(UsiStateSearching& searching, UsiStateStopping::Reason reason,
                              int timerMs, UsiEffects& effects, bool emitDiscarded,
                              std::optional<UsiQueuedSearch> nextSearch = std::nullopt,
                              int recoveryReadyTimeoutMs = 3000, bool recoverySendUsiNewGame = true);
    void finishDiscardedSearch(UsiStateStopping&& stopping, UsiEffects& effects);

    UsiState m_state = UsiStateIdle{};
    int m_unmatchedReadyOk = 0;

    UsiErrorKind m_lastErrorKind = UsiErrorKind::None;
    QString m_lastErrorMessage;

    EngineProfileStore::LaunchOptions m_launchOptions;
    QList<QPair<QString, QString>> m_sessionOptions;
    QHash<QString, EngineOption> m_reportedOptions;
    QStringList m_reportedOptionLines;
    QString m_reportedEngineName;
    QString m_reportedEngineAuthor;
};

#endif // USIPROTOCOLMACHINE_H
