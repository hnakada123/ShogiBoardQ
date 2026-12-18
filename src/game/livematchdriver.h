#ifndef LIVEMATCHDRIVER_H
#define LIVEMATCHDRIVER_H

/// @file livematchdriver.h
/// @brief 対局中ランタイム（盤面・手順・時計・棋譜シンク・動作状態リース）の共通ドライバ

#include <QPointer>
#include <array>
#include <functional>
#include <optional>
#include <utility>

#include "appactivitystate.h"
#include "gameboard.h"
#include "matchending.h"
#include "matchrecordsink.h"
#include "recordentry.h"
#include "recordline.h"
#include "sennichitedetector.h"
#include "shogiclock.h"
#include "shogitypes.h"
#include "timecontrol.h"
#include "usimove.h"
#include "usiposition.h"

class QObject;

/**
 * @brief ローカル・CSA・P2P の各対局司令塔が共用する対局ランタイムドライバ
 *
 * 対局の開始（盤面初期化・時計設定・棋譜開始・動作状態リース取得）、着手送信時の時計停止と駒音通知、
 * 確定手の盤面/手順/棋譜/時計反映、待った、冪等な終局処理（時計停止・終局行追記・棋譜確定・リース解放）
 * を1か所に集約する。通信プロトコルや戦略（Strategy）は持たず、各司令塔が値メンバとして所有する。
 */
class LiveMatchDriver
{
public:
    struct Deps {
        GameBoard* gameBoard = nullptr;       ///< 非所有（テストでは nullptr 可）
        ShogiClock* clock = nullptr;          ///< 非所有（テストでは nullptr 可）
        AppActivityState* activity = nullptr; ///< 非所有（テストでは nullptr 可）
        QObject* leaseOwner = nullptr;        ///< 動作状態リースの所有者（司令塔自身）
    };

    enum class ClockMode {
        Authoritative, ///< ローカル対局（ShogiClock が時間切れ判定・消費時間確定の正本）
        Mirror,        ///< 通信/P2P 対局（外部の残り時間を表示用時計へ写す。時間切れで自動終局しない）
    };

    struct StartParams {
        AppActivityState::Activity activity = AppActivityState::Activity::DuringGame;
        ClockMode clockMode = ClockMode::Authoritative;
        RecordLine initialRecord;
        /// 指定時は beginRecord() と既存手順（再開局面）の appendRecord() を実行する（CSA・P2P）
        std::optional<MatchRecordStart> recordStart;
        TimeControl timeControl;
        bool loseOnTimeout = false;
        /// Mirror モードで時間無制限でないときに設定する初期残り時間 (blackMs, whiteMs)
        std::optional<std::pair<qint64, qint64>> initialRemainingMs;
        /// 時計の初期手番（未指定時は盤の手番）
        std::optional<Turn> initialTurn;
        bool startClockImmediately = false;
        /// 盤の初期化に newGame() を使うか setSfen() を使うか
        bool resetBoardWithNewGame = true;
        /// 中断再開時の時計スナップショット（指定時は timeControl 設定の代わりに restoreSnapshot を使う）
        std::optional<ShogiClock::Snapshot> restoreClock;

        /// ローカル対局（Authoritative 時計）向けの開始条件を組み立てる
        static StartParams forLocal(RecordLine record, const TimeControl& tc, bool enforceTimeout,
                                    std::optional<ShogiClock::Snapshot> clockSnapshot = std::nullopt);
        /// 通信・P2P 対局（Mirror 時計）向けの開始条件を組み立てる
        static StartParams forMirror(AppActivityState::Activity matchActivity, RecordLine record,
                                     MatchRecordStart startRecord, const TimeControl& tc,
                                     bool startClockNow, bool useNewGameReset,
                                     std::optional<std::pair<qint64, qint64>> remainingMs = std::nullopt,
                                     std::optional<Turn> turn = std::nullopt);
    };

    struct MirrorClockUpdate {
        /// nullopt なら残り時間は触らない（時間無制限時）
        std::optional<std::pair<qint64, qint64>> remainingMs;
        Turn nextTurn = Turn::Black;
        bool startClock = true;
    };

    struct MirrorMoveParams {
        UsiMove move;
        bool validateLegality = true;           ///< true: applyMove(合法検証), false: applyRecordedMove(サーバー裁定)
        qint64 spentMs = 0;                     ///< この手の消費時間（O(1) 累計計算に使う）
        std::optional<RecordTime> explicitTime; ///< 外部計算済みの RecordTime があれば優先
        MirrorClockUpdate clock;
        bool notifyPieceSound = true;
    };

    struct EndingParams {
        MatchGameEndInfo info;
        Turn sideToMove = Turn::Black;
        bool autoSave = false;
        bool markClockGameOver = false;         ///< ローカル対局のみ true
        bool commitClockForEnding = false;      ///< ローカル対局のみ true（終局行に時計の消費時間を入れる）
        bool requireCanAppendForEnding = false; ///< ローカル対局のみ true（canAppendRecord() 確認後に追記）
        bool releaseActivity = true;            ///< 終局後に動作状態リースを手放すか（CSA は publishGameState に委譲可）
        /// 外部構築の終局行（CSA の CsaGameProgress::endRecord）があれば優先
        std::optional<RecordEntry> explicitEndingEntry;
        /// 時計停止後・終局行追記前に呼ぶフック（ローカル対局のエンジン終局通知等）
        std::function<void()> beforeAppendEnding;
        /// 終局行追記後・finishRecord 前に呼ぶフック（CSA/P2P のエンジン終局・解放等）
        std::function<void()> beforeFinishRecord;

        /// ローカル対局向けの終局条件を組み立てる（時計の終局記録・消費時間確定・追記可否確認・リース解放）
        static EndingParams forLocal(const MatchGameEndInfo& endInfo, Turn mover, bool shouldAutoSave,
                                     std::function<void()> beforeAppend = {});
        /// 通信・P2P 対局向けの終局条件を組み立てる
        static EndingParams forMirror(const MatchGameEndInfo& endInfo, Turn mover, bool shouldAutoSave,
                                      bool shouldReleaseActivity,
                                      std::optional<RecordEntry> endingEntry = std::nullopt,
                                      std::function<void()> beforeFinish = {});
    };

    LiveMatchDriver() = default;
    explicit LiveMatchDriver(const Deps& deps);

    void setRecordSink(MatchRecordSink* sink) { m_sink = sink; }
    const MatchRecordSink* recordSink() const { return m_sink; }

    GameBoard* gameBoard() const { return m_gameBoard.data(); }
    ShogiClock* clock() const { return m_clock.data(); }

    // --- 状態参照 ---
    const RecordLine& record() const { return m_record; }
    int currentPly() const { return m_record.moveCount(); }
    BoardSquare lastMoveDestination() const { return m_record.destinationOf(currentPly()); }
    std::optional<UsiPosition> usiPosition() const { return m_usiPosition; }
    /// インクリメンタル保持している局面履歴から千日手を判定する（SFEN 再パースなし）
    SennichiteDetector::Result checkSennichite() const;
    Turn sideToMove() const;
    bool isLegalMove(const UsiMove& move) const;
    bool canAppendRecord() const { return !m_sink || m_sink->canAppendRecord(); }
    bool isRecordFinished() const { return m_recordFinished; }
    qint64 spentTotalMs(Turn side) const { return m_spentTotalMs[turnIndex(side)]; }

    // --- 対局ライフサイクル ---
    /// 盤面・手順・時計・棋譜シンク・動作状態リースを規定順で初期化する
    void beginMatch(const StartParams& params);

    /// 自分の手を通信相手へ送信した時点の処理（時計停止・任意で残り時間固定・任意で駒音通知）
    void notifyMoveSent(Turn mover, int ply,
                        std::optional<std::pair<qint64, qint64>> frozenRemainingMs = std::nullopt,
                        bool notifySound = true);

    /// ローカル対局の1手を確定する（時計精算・手順追記・棋譜シンク追記・時計表示更新）。駒音通知は呼び出し側
    std::optional<RecordEntry> commitLocalMove(RecordEntry played,
                                               std::optional<qint64> measuredElapsedMs = std::nullopt);

    /// 通信/P2P 対局の確定手を盤面・手順・棋譜シンク・表示用時計へ反映する
    std::optional<RecordEntry> commitMirrorMove(const MirrorMoveParams& params);

    /// Mirror モードの表示用時計を更新する（QSignalBlocker でまとめて反映）
    void syncMirrorClock(const MirrorClockUpdate& update, bool notifyNow = false);

    /// 駒を置いた通知（駒音）を盤面へ送る
    void notifyPiecePlaced(Turn mover, int ply) const;

    /// 終局処理（冪等: 既に確定済みなら false）。時計停止 → 終局行追記 → 棋譜確定 → リース解放を行う
    bool finishMatch(const EndingParams& params);

    /// 直近 count 手を取り消す（盤面・手順・時計・棋譜シンクを一括で戻す）
    bool undoPlies(int count);

    /// 動作状態を指定状態へ合わせる（既に同状態の現行リースなら何もしない）
    void ensureActivity(AppActivityState::Activity activity);
    void releaseActivity();
    void stopClock();
    /// 対局状態を初期値へ戻す（リース解放・完了フラグ解除・手順クリア）
    void reset();

private:
    void rebuildDerivedState();
    void appendDerivedMove(const UsiMove& move);

    QPointer<GameBoard> m_gameBoard;
    QPointer<ShogiClock> m_clock;
    AppActivityState* m_activity = nullptr;
    QObject* m_leaseOwner = nullptr;
    MatchRecordSink* m_sink = nullptr;

    ActivityLease m_activityLease;
    RecordLine m_record;
    std::optional<UsiPosition> m_usiPosition;
    QList<SennichiteDetector::PositionEntry> m_sennichiteHistory;
    std::array<qint64, 2> m_spentTotalMs = {0, 0};
    bool m_recordFinished = false;
};

#endif // LIVEMATCHDRIVER_H
