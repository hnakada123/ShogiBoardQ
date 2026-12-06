#ifndef CSAPROTOCOLSESSION_H
#define CSAPROTOCOLSESSION_H

/// @file csaprotocolsession.h
/// @brief CSA サーバープロトコル V1.2.1 の純粋 Sans-I/O 状態機械

#include "csagamesummary.h"
#include "csagamesummaryreader.h"

#include <QString>

#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

/**
 * @brief CSA サーバープロトコル V1.2.1 の純粋 C++17 Sans-I/O 状態機械
 *
 * ソケット・タイマー・Qt シグナルを一切持たず、入力イベントに対して
 * 排他的 std::variant 状態を遷移させ、実行すべき副作用列（Effect）を返す。
 */
class CsaProtocolSession
{
public:
    enum class State {
        Disconnected = 0,
        Connecting = 1,
        Connected = 2,
        LoggedIn = 3,
        WaitingForGame = 4,
        GameReady = 5,
        InGame = 6,
        GameOver = 7
    };

    enum class GameResult {
        Win = 0,
        Lose = 1,
        Draw = 2,
        Censored = 3,
        Chudan = 4,
        Unknown = 5
    };

    enum class GameEndCause {
        Resign = 0,
        TimeUp = 1,
        IllegalMove = 2,
        Sennichite = 3,
        OuteSennichite = 4,
        Jishogi = 5,
        MaxMoves = 6,
        Chudan = 7,
        IllegalAction = 8,
        Unknown = 9
    };

    enum class WriteKind {
        General,
        Logout,
        Agree,
        TurnBound
    };

    enum class ErrorKind {
        AlreadyConnected,
        InvalidPort,
        TlsUnavailable,
        NotConnectedForLogin,
        TlsNotEncrypted,
        NotGameReady,
        NotInGame,
        InvalidLineChars,
        OversizedInput,
        ConnectTimeout,
        UnexpectedStartBeforeAgree,
        TransportError
    };

    enum class RejectReason {
        NotMyTurn,
        AwaitingConfirmation,
        KeepAliveGameOnly,
        KeepAliveTooSoon
    };

    struct ConnectTransport {
        QString host;
        quint16 port = 0;
        bool useTls = false;
    };
    struct CloseTransport {};
    struct AbortTransport {};
    struct SendLine {
        QString wire;
        QString display;
        WriteKind kind = WriteKind::General;
    };
    struct SendKeepAlive {};
    struct ArmLogoutTimer {};
    struct DisarmLogoutTimer {};
    struct ArmKeepAlive {};
    struct DisarmKeepAlive {};
    struct StateChanged {
        State state = State::Disconnected;
    };
    struct LoginSucceeded {};
    struct LoginFailed {};
    struct LogoutCompleted {};
    struct GameSummaryReceived {
        CsaGameSummary summary;
    };
    struct GameStarted {
        QString gameId;
    };
    struct GameRejected {
        QString gameId;
        QString rejector;
    };
    struct MoveConfirmed {
        QString move;
        int consumedTimeMs = 0;
    };
    struct MoveReceived {
        QString move;
        int consumedTimeMs = 0;
    };
    struct GameEnded {
        GameResult result = GameResult::Unknown;
        GameEndCause cause = GameEndCause::Unknown;
        int consumedTimeMs = 0;
    };
    struct GameInterrupted {};
    struct CommandRejected {
        RejectReason reason = RejectReason::NotMyTurn;
        QString what;
    };
    struct ProtocolError {
        ErrorKind kind = ErrorKind::TransportError;
        QString detail;
        int port = 0;
    };

    using Effect = std::variant<
        ConnectTransport,
        CloseTransport,
        AbortTransport,
        SendLine,
        SendKeepAlive,
        ArmLogoutTimer,
        DisarmLogoutTimer,
        ArmKeepAlive,
        DisarmKeepAlive,
        StateChanged,
        LoginSucceeded,
        LoginFailed,
        LogoutCompleted,
        GameSummaryReceived,
        GameStarted,
        GameRejected,
        MoveConfirmed,
        MoveReceived,
        GameEnded,
        GameInterrupted,
        CommandRejected,
        ProtocolError>;

    using Effects = std::vector<Effect>;

    struct MoveRequestResult {
        Effects effects;
        bool queued = false;
    };

    static constexpr int kMinPort = 1;
    static constexpr int kMaxPort = 65535;
    static constexpr int kKeepAliveMinIntervalMs = 30000;

    static bool isWaitingState(State state);
    static bool isTurnBoundCommand(QStringView command);
    static QString redactSensitiveCommand(const QString& command);

    // --- 状態参照 ---
    State state() const;
    const CsaGameSummary& gameSummary() const;
    bool isMyTurn() const;
    bool awaitingMoveConfirmation() const;
    bool isLogoutPending() const;

    // --- クライアント操作入力 ---
    Effects requestConnect(const QString& host, int port, bool useTls, bool sslSupported);
    Effects requestDisconnect(bool transportConnected);
    Effects requestLogin(const QString& username, const QString& password, bool transportEncrypted);
    Effects requestLogout();
    Effects requestAgree(const QString& gameId);
    Effects requestReject(const QString& gameId);
    MoveRequestResult requestMove(const QString& move);
    Effects requestResign();
    Effects requestDeclareWin();
    Effects requestChudan();
    Effects requestRawCommand(const QString& command, std::optional<qint64> msSinceLastSend);

    // --- トランスポート・タイマー入力 ---
    Effects onTransportConnected();
    Effects onTransportDisconnected();
    Effects onTransportError(bool isRemoteHostClosed, const QString& errorMessage);
    Effects onConnectTimeout();
    Effects onOversizedInput();
    Effects onLogoutTimeout();
    Effects onKeepAliveDue(bool transportConnected);
    Effects onLineReceived(const QString& line);
    Effects onWriteFailed(WriteKind kind);

private:
    struct DisconnectedPhase {};
    struct ConnectingPhase {
        bool useTls = false;
    };
    struct ConnectedPhase {
        bool useTls = false;
    };
    struct WaitingPhase {
        State subState = State::LoggedIn;
        std::optional<CsaGameSummaryReader> summaryReader;
        CsaGameSummary lastSummary;
    };
    struct LoggingOutPhase {
        State visibleState = State::LoggedIn;
        CsaGameSummary lastSummary;
        bool completed = false;
    };
    struct GameReadyPhase {
        CsaGameSummary summary;
        bool agreeSent = false;
    };
    struct InGamePhase {
        CsaGameSummary summary;
        bool isMyTurn = false;
        bool awaitingMoveConfirmation = false;
        std::optional<QString> pendingEndCauseLine;
        int endMoveConsumedTimeMs = 0;
    };

    using Phase = std::variant<
        DisconnectedPhase,
        ConnectingPhase,
        ConnectedPhase,
        WaitingPhase,
        LoggingOutPhase,
        GameReadyPhase,
        InGamePhase>;

    Effects transitionTo(Phase next, bool emitStateChange = true);
    void processLoginLine(const QString& line, Effects& out);
    void processWaitingLine(const QString& line, Effects& out);
    void processSummaryLine(const QString& line, Effects& out);
    void processGameReadyLine(const QString& line, Effects& out);
    void processInGameLine(const QString& line, Effects& out);
    void processResultLine(const QString& line, Effects& out);
    void processMoveLine(const QString& line, Effects& out);
    void handleLogoutResponse(Effects& out);
    bool checkTurnBoundAllowed(const InGamePhase& inGame, const QString& what, Effects& out) const;
    Effects requestTurnBoundSpecial(const QString& command);

    Phase m_phase = DisconnectedPhase{};
    CsaGameSummary m_emptySummary;
};

#endif // CSAPROTOCOLSESSION_H
