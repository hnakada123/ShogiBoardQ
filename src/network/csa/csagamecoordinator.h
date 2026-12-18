#ifndef CSAGAMECOORDINATOR_H
#define CSAGAMECOORDINATOR_H

/// @file csagamecoordinator.h
/// @brief CSA通信対局コーディネータクラスの定義

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <optional>

#include "appactivitystate.h"
#include "csaclient.h"
#include "csagameprogress.h"
#include "csagameseries.h"
#include "livematchdriver.h"
#include "matchautosave.h"
#include "networkengineplayer.h"
#include "recordline.h"
#include "securememory.h"
#include "usimatchhandler.h"
#include "usimove.h"

class GameBoard;
class ShogiClock;
class EngineSlots;
class CsaVerdictWait;
class MatchRecordSink;
struct MatchRecordStart;

/**
 * @brief CSA通信対局コーディネータクラス
 *
 * CSAプロトコルを使用した通信対局の進行を管理するクラス。
 * CsaClient を通じてサーバーと通信し、共通ランタイム LiveMatchDriver（盤・手順・時計・棋譜・動作状態）と
 * MatchEngineSeat + CallbackTimeSource（エンジン席・持ち時間供給）を連携して対局を進行させる。
 *
 * 1局ぶんの持ち時間・消費時間は値型 CsaGameProgress（m_progress）が持ち、
 * 時間の計算や終局行の組み立てはその関数が値で返す。指し手列（RecordLine）の正本は LiveMatchDriver が持つ。
 * 解釈できない指し手行（不正な書式・盤面に適用できない手）は、サーバーが続けて送る
 * #ILLEGAL_MOVE などの裁定を待つ（仕様 3.4）。裁定が届かなければ中断として終局させる。
 */
class CsaGameCoordinator : public QObject
{
    Q_OBJECT
    friend class TestAppGameSession;  ///< 手番の状態はサーバーとのやり取りでしか変わらないため、テストで直接設定する

public:
    enum class GameState {
        Idle,               ///< 待機中
        Connecting,         ///< 接続中
        LoggingIn,          ///< ログイン中
        WaitingForMatch,    ///< マッチング待ち
        WaitingForAgree,    ///< 対局条件確認中
        InGame,             ///< 対局中
        GameOver,           ///< 対局終了（ログインは続き、次の対局条件を受け付ける）
        Error               ///< エラー状態
    };
    Q_ENUM(GameState)

    enum class PlayerType {
        Human,              ///< 人間
        Engine              ///< エンジン
    };

    struct Deps {
        GameBoard* gameBoard = nullptr;
        ShogiClock* clock = nullptr;
        EngineSlots* engines = nullptr;  ///< エンジンで指すとき、エンジンを置く枠
        AppActivityState* activity = nullptr;  ///< 対局中を「通信対局中」にする（無ければ動作状態を変えない）
    };

    struct StartOptions {
        QString host;
        int port = 4081;
        CsaClient::Transport transport = CsaClient::Transport::Plain;
        QString username;
        QString password;
        PlayerType playerType = PlayerType::Human;
        QString enginePath;
        QString engineName;

        // 接続の維持
        bool keepAliveEnabled = true;       ///< 対局中に空行キープアライブを送る
        int keepAliveIntervalMs = 40000;    ///< 空行キープアライブの間隔
        bool tcpKeepAliveEnabled = true;    ///< OS の TCP キープアライブを使う

        // 対局の進め方
        int thinkingMarginMs = 1000;        ///< エンジンに渡す持時間から差し引く通信の余裕
        int gameLimit = 1;                  ///< この接続で行う対局数（0 は無制限）
        bool reconnectAfterGame = false;    ///< 終局後にサーバーが切断したら再接続して次の対局を待つ
        MatchAutoSave autoSave;             ///< 終局した棋譜の自動保存（棋譜の受け手が行う）
    };

    /// 依存が無ければ盤・時計を動かさない（通信の手順だけを試すテスト用）
    explicit CsaGameCoordinator(const Deps& deps, QObject* parent = nullptr);
    CsaGameCoordinator() : CsaGameCoordinator(Deps{}) {}
    ~CsaGameCoordinator() override;

    /// 棋譜の受け手（ローカル対局と同じセッション）。未設定なら棋譜には書かない
    void setRecordSink(MatchRecordSink* sink) { m_driver.setRecordSink(sink); }
    void startGame(const StartOptions& options);
    /// 接続を切って止める（対局中で自分の手番なら投了してから。動作状態は待機に戻す）
    void stopGame();

    GameState gameState() const;
    /// 自動化 API 等へ返す現在状態の JSON スナップショット（Idle 時は std::nullopt）
    std::optional<QJsonObject> statusJson() const;
    bool isConnected() const
    {
        // RemoteHostClosedErrorではソケットの状態が切り替わる前に切断通知が届く。
        return m_client->connectionState() != CsaClient::ConnectionState::Disconnected
            && m_client->connectionState() != CsaClient::ConnectionState::Connecting
            && m_client->isConnected();
    }
    enum class TurnState { MyTurn, AwaitingConfirmation, OpponentTurn };
    TurnState turnState() const;
    bool isMyTurn() const;
    bool isBlackSide() const;
    bool isHumanPlayer() const { return m_options.playerType == PlayerType::Human; }
    int blackTotalTimeMs() const { return m_progress.blackTotalMs; }
    int whiteTotalTimeMs() const { return m_progress.whiteTotalMs; }
    int blackRemainingMs() const { return m_progress.blackRemainingMs; }
    int whiteRemainingMs() const { return m_progress.whiteRemainingMs; }
    const CsaGameProgress& progress() const { return m_progress; }
    void requestChudan();
    void declareWin();
    /// エンジンが自分の手番で思考中なら、すぐ指させる
    void forceImmediateMove();

    void sendRawCommand(const QString& command);
    /// この対局の手順（開始局面と指した手）
    const RecordLine& record() const { return m_driver.record(); }
    /// この接続でまだ対局を続けるか（対局数の上限に達していない。CsaGameSeries）
    bool moreGamesWanted() const { return m_series->moreGamesWanted(); }
    /// 自分の手を指すエンジンの持ち時間供給源（エンジンで指す対局を始めるまで nullptr）
    const MatchTimeSource* engineTimeSource() const { return m_engine.timeSource(); }

    /// 裁定が届かないときに中断とみなすまでの時間
    static constexpr int kVerdictTimeoutMs = 5000;
    /// 同じ接続で続ける局の、前の局の終わりから同意を送るまでの最短の間隔
    static constexpr int kMinGameIntervalMs = 1000;

    /// side の今の手番の考慮時間（サーバーが消費時間を知らせないときの投了の消費時間にも使う）
    qint64 elapsedThisTurn(Turn side) const;

signals:
    void connectionStateChanged(bool connected);
    void gameStateChanged(CsaGameCoordinator::GameState state);
    void errorOccurred(const QString& message);
    /// 通信対局を開始する（サーバーへ接続する前。前の対局の通信ログを消す）
    void engineStarting();
    /// 対局が始まった（棋譜を作って再開局面の既存手順を書き、通信対局中にした後）
    void gameStarted(const QString& blackName, const QString& whiteName);
    /// 自分のエンジンで指す対局が始まった（gameStarted の後。side は自分の手番、engineName は登録名）
    void matchEngineStarted(Turn side, const QString& engineName);
    /// 対局が終わった（終局の行を書いた棋譜を確定し、動作状態を接続中か待機に戻した後）
    void gameEnded(CsaClient::GameResult result, CsaClient::GameEndCause cause, int consumedTimeMs);
    void logMessage(const QString& message, bool isError = false);
    void csaCommLogAppended(const QString& line);
    void engineMovePlayed(Turn side, int ply, const UsiScore& score);

public:
    /// 人間が盤で選んだ手をサーバーへ送る（盤は確認を受けてから動かす。合法手かはここで確かめる）。送ったら true
    bool sendHumanMove(const UsiMove& move);

public slots:
    void onResign();

private slots:
    void onConnectionStateChanged(CsaClient::ConnectionState state);
    void onClientError(const QString& message);
    void onCommandRejected(const QString& reason);
    void onLoginSucceeded();
    void onLoginFailed(const QString& reason);
    void onLogoutCompleted();
    void onGameSummaryReceived(const CsaGameSummary& summary);
    void onGameStarted(const QString& gameId);
    void onGameRejected(const QString& gameId, const QString& rejector);
    void onMoveReceived(const QString& move, int consumedTimeMs);
    void onMoveConfirmed(const QString& move, int consumedTimeMs);
    /// 対局を終える。endedByServer はサーバーの裁定による終局か（切断・こちらの失敗なら false）
    void endGame(CsaClient::GameResult result, CsaClient::GameEndCause cause, int consumedTimeMs, bool endedByServer);
    void onServerGameEnded(CsaClient::GameResult result, CsaClient::GameEndCause cause, int consumedTimeMs);
    void onGameInterrupted();
    void reconnectForNextGame();
    void onRawMessageReceived(const QString& message);
    void onRawMessageSent(const QString& message);
    void onEngineResigned(Turn side);
    void onEngineDeclaredWin(Turn side);
    void onEngineInitialized();
    void onEngineError(const QString& message);
    void onEngineMoveReady(const UsiMatchMove& move);
    void onVerdictTimedOut(const QString& failureText);

private:
    enum class Phase {
        Off,        ///< 始めていない・止めた・ログアウトした
        Active,     ///< 接続してから対局が始まるまで（再接続の後も）
        Playing,    ///< 対局が始まってから終局を記録するまで
        Ended,      ///< 終局を記録した後（同じ接続で次の対局条件を待つ。サーバーが切っても GameOver のまま）
        Failed      ///< 続けられない失敗（ログイン失敗・エンジンの失敗）
    };
    void setPhase(Phase phase);
    void publishGameState();
    bool sessionContinues() const;
    void updateActivity();
    MatchRecordStart recordStart() const;
    void performResign();
    void failGame(const QString& message);
    void cleanup();
    void agreeToSummary();
    /// エンジン対局で未起動・未準備なら枠 E1 でエンジンを起動する（ログイン時・対局条件受信時の共通経路）
    void ensureEngineStarted();
    void connectForGame();
    void handleGameCountAfterEnd();
    void startEngineThinking();
    void deferVerdict(const QString& logText, const QString& failureText);
    bool failIfVerdictPending();
    bool applyConfirmedMove(const QString& move, int consumedTimeMs, bool nowMyTurn);

    LiveMatchDriver m_driver;
    CsaClient* m_client;
    NetworkEnginePlayer m_engine;              ///< 自分の手を指す単一エンジン席（枠 E1）

    Phase m_phase = Phase::Off;
    GameState m_publishedState = GameState::Idle;
    CsaGameSeries* m_series;
    CsaVerdictWait* m_verdict;
    StartOptions m_options;
    SecureMemory::SecureBytes m_password;
    CsaGameProgress m_progress;
    RecordLine m_initialRecord;                ///< 同意前に検証した開始局面・再開手順（開始時に m_driver へ渡す）

    QElapsedTimer m_turnTimer;
    QElapsedTimer m_lastGameEnd;
    QTimer* m_agreeDelay;
    int m_consecutiveRejects = 0;
    static constexpr int kMaxConsecutiveRejects = 16;
};

#endif // CSAGAMECOORDINATOR_H
