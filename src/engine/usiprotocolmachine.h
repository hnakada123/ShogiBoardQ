#ifndef USIPROTOCOLMACHINE_H
#define USIPROTOCOLMACHINE_H

/// @file usiprotocolmachine.h
/// @brief USI エンジン1台の純粋状態機械（std::variant による排他的状態管理・単一正本）

#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QStringView>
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

/// 探索の種類（Searching / Stopping* 中のみ有効）
enum class UsiSearchMode {
    Main,
    Ponder,
    Mate,
};

/// 探索1回の依頼（解決済みの UsiGo のみを保持する純粋データ）
struct UsiSearchRequest {
    UsiPosition position;      ///< 探索する局面（空の依頼は受け付けない）
    UsiGo go;                  ///< 解決済みの go の種類と時間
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
    quint64 deferredId = 0; ///< >0 のとき UsiEngineSession 側で Ready 到達時に解決
    quint64 token = 0;      ///< UsiStateReady::pendingToken と照合する世代トークン
};

/// 初期化中（StartingProcess / Handshaking）に依頼された保留操作（状態機械が直接所有）
struct UsiInitPending {
    QStringList commands;                       ///< setoption / consoleCommand を投入順(FIFO)で保持
    std::optional<UsiQueuedSearch> nextSearch;  ///< 最後の探索依頼のみ保持
};

/// 初期化済み生存状態でのみ持ち回すプロトコル文脈（未消費の遅延 readyok 件数）
struct UsiLiveContext {
    int staleReadyOk = 0;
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
    int readyTimeoutMs = 5000; ///< isready から readyok までの上限
    UsiInitPending pending;
};

struct UsiStateHandshaking {
    enum class Step { WaitingUsiOk, WaitingReadyOk };
    Step step = Step::WaitingUsiOk;
    bool probeOnly = false;
    int readyTimeoutMs = 5000; ///< isready から readyok までの上限
    UsiInitPending pending;
};

struct UsiStateReady {
    UsiLiveContext live;
    quint64 pendingToken = 0; ///< EmitReady / EmitSearchEnded / EmitRecoveryFinished 直後に開始予定のトークン
    bool pendingStop = false; ///< その開始予定に対する stop() 再入要求
};

struct UsiStateSyncing {
    UsiLiveContext live;
    int timeoutMs = 3000;
    std::optional<UsiQueuedSearch> nextSearch;
};

/// 実行中または停止待ちの探索コンテキスト（UsiStateSearching / UsiStateStopping* で共有）
struct UsiActiveSearch {
    UsiSearchMode mode = UsiSearchMode::Main;
    UsiPosition position;
    qint64 startTimeMs = 0;
    UsiScore bestScore;
    int replyTimeoutMs = 0;
    bool timedOutNotified = false;
};

struct UsiStateSearching {
    UsiLiveContext live;
    UsiActiveSearch search;
    int stopAfterMs = 0;
};

/// stop() / stopAfterMs 満了により停止待ち（結果を stopped=true で通知し Ready へ）
struct UsiStateStoppingUser {
    UsiLiveContext live;
    UsiActiveSearch search;
};

/// 次探索への切替のため旧探索の回収待ち（結果を破棄して nextSearch を開始）
struct UsiStateStoppingForNext {
    UsiLiveContext live;
    UsiActiveSearch search;
    UsiQueuedSearch nextSearch;
};

/// cancelSearch / cancelCurrentOperation による回収待ち（結果を破棄して Ready へ）
struct UsiStateStoppingCancel {
    UsiLiveContext live;
    UsiActiveSearch search;
};

/// recoverAfterTimeout による回収待ち（結果を破棄して Syncing(Recovery) へ）
struct UsiStateStoppingRecover {
    UsiLiveContext live;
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
    UsiStateStoppingUser,
    UsiStateStoppingForNext,
    UsiStateStoppingCancel,
    UsiStateStoppingRecover,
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
    UsiEffectEmitRecoveryFinished,
    UsiEffectEmitError,
    UsiEffectStartQueuedSearch>;

using UsiEffects = std::vector<UsiEffect>;

/**
 * @brief USI エンジン1台の純粋状態機械
 *
 * QObject・QTimer・QProcess・クロージャ・初期化前キューを持たず、解決済み UsiGo のみを扱う。
 * 全遷移を std::visit で網羅実装し、単一タイマー・state-first/emit-last・不正遷移拒否を構造的に保証する。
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

    // --- オプション設定とエンジンの報告 ---
    /// ハンドシェイク中に受信した 1 行ぶんの option 報告（受信順・1 回のみ解析）
    struct ReportedOptionEntry {
        QString rawLine;
        std::optional<EngineOption> option;
        QString parseError;
    };

    void setLaunchOptions(const EngineProfileStore::LaunchOptions& options) { m_launchOptions = options; }
    void setSessionOptions(const QList<QPair<QString, QString>>& options) { m_sessionOptions = options; }
    bool isPonderEnabled() const { return m_launchOptions.ponderEnabled; }
    QString reportedEngineName() const { return m_reportedEngineName; }
    QString reportedEngineAuthor() const { return m_reportedEngineAuthor; }
    QStringList reportedOptionLines() const { return m_reportedOptionLines; }
    const QList<ReportedOptionEntry>& reportedOptionEntries() const { return m_reportedOptionEntries; }
    std::optional<EngineOption> reportedOption(const QString& name) const;
    static std::optional<QString> formatSetOption(const QString& name, const QString& value);

    // --- 起動・終了・エラーイベント ---
    /// timeoutMs は起動と usiok のそれぞれの上限、readyTimeoutMs は isready から readyok までの上限（0 なら timeoutMs と同じ）
    UsiEffects beginStartup(int timeoutMs, bool probeOnly, int readyTimeoutMs = 0);
    UsiEffects onLaunchFailed(UsiErrorKind kind, const QString& message);
    UsiEffects deliverLaunchFailure();
    UsiEffects onProcessStarted();
    UsiEffects onProcessError(UsiErrorKind kind, const QString& message);
    UsiEffects onProcessExited();
    UsiEffects quit();
    UsiEffects finishGame(GameOverResult result);

    // --- 探索・同期・キャンセル・復旧イベント ---
    /// 探索を依頼する。Ready なら即開始、初期化中・探索中・同期中なら Ready 到達後に開始
    bool requestSearch(const UsiSearchRequest& request, qint64 nowMs, UsiEffects& effects);
    /// Ready 到達直前に UsiEngineSession 側で解決する遅延探索を依頼する
    bool requestDeferredSearch(quint64 deferredId, UsiEffects& effects);
    /// Ready 状態の開始予定トークンを照合・消費し、stop() 再入有無を返す（不一致・非 Ready なら nullopt）
    std::optional<bool> takePendingStart(quint64 token);
    /// Ready 状態で解決済み探索を直ちに開始する（stopImmediately=true なら直後に stop を送る）
    bool startSearch(const UsiSearchRequest& request, bool stopImmediately, qint64 nowMs, UsiEffects& effects);
    UsiEffects stop();
    UsiEffects cancelSearch();
    UsiEffects cancelCurrentOperation();
    bool sendPonderHit(qint64 nowMs, UsiEffects& effects, int replyTimeoutMs = 0);
    UsiEffects recoverAfterTimeout(int stopTimeoutMs, int readyTimeoutMs, bool sendUsiNewGame);
    UsiEffects sendSetOption(const QString& name, const QString& value);
    UsiEffects sendConsoleCommand(const QString& command);
    UsiEffects sendUsiNewGame();
    UsiEffects sendGameOver(GameOverResult result);

    // --- 受信・単一タイマー満了イベント ---
    enum class InfoLineResult { NotInfo, Ignored, Emit };
    /// 高頻度な info 行の高速パス（UsiEffects ベクタを確保せずに処理する）
    InfoLineResult tryHandleInfoLine(const QString& line, UsiInfo& outInfo);
    UsiEffects onLineReceived(const QString& line, qint64 nowMs);
    UsiEffects onPhaseTimerFired(const QString& currentEnginePath);

    /// テスト用: OS プロセス無しで Ready 状態へ直接遷移する
    void forceReadyForTesting();

private:
    static bool isValidOptionName(QStringView name);
    static UsiSearchMode modeOf(const UsiGo& go);
    void clearReportedInfo();
    void appendConfiguredOptions(UsiEffects& effects) const;
    void enterLaunchFailed(UsiErrorKind kind, const QString& message, UsiEffects& effects);
    void failTo(UsiErrorKind kind, const QString& message, UsiEffects& effects);
    UsiStateReady makeReadyState(UsiLiveContext live, std::optional<UsiQueuedSearch>& next);
    bool enqueueSearch(UsiQueuedSearch queued, qint64 nowMs, UsiEffects& effects);
    void startSearchFromReady(UsiLiveContext live, const UsiSearchRequest& request, bool stopImmediately,
                              qint64 nowMs, UsiEffects& effects);
    void finishDiscardedSearch(UsiEffects& effects);
    void handleUsiOk(UsiEffects& effects);
    void handleReadyOk(UsiEffects& effects);
    void handleBestMove(const QString& line, qint64 nowMs, UsiEffects& effects);
    void handleCheckmate(const UsiCheckmate& checkmate, UsiEffects& effects);
    bool acceptsInfo() const;
    void handleInfo(UsiInfo&& info, UsiEffects& effects);

    UsiState m_state = UsiStateIdle{};

    UsiErrorKind m_lastErrorKind = UsiErrorKind::None;
    quint64 m_nextPendingToken = 0;

    EngineProfileStore::LaunchOptions m_launchOptions;
    QList<QPair<QString, QString>> m_sessionOptions;
    QHash<QString, EngineOption> m_reportedOptions;
    QStringList m_reportedOptionLines;
    QList<ReportedOptionEntry> m_reportedOptionEntries;
    QString m_reportedEngineName;
    QString m_reportedEngineAuthor;
};

#endif // USIPROTOCOLMACHINE_H
