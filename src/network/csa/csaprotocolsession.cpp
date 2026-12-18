/// @file csaprotocolsession.cpp
/// @brief CSA サーバープロトコル V1.2.1 の純粋 Sans-I/O 状態機械の実装

#include "csaprotocolsession.h"
#include "securememory.h"
#include "logcategories.h"

#include <QRegularExpression>

#include <utility>

namespace {

constexpr qsizetype kRejectPrefixLength = 7; // "REJECT:"

std::optional<CsaProtocolSession::GameResult> parseResultLine(QStringView line)
{
    if (line == QLatin1String("#WIN")) return CsaProtocolSession::GameResult::Win;
    if (line == QLatin1String("#LOSE")) return CsaProtocolSession::GameResult::Lose;
    if (line == QLatin1String("#DRAW")) return CsaProtocolSession::GameResult::Draw;
    if (line == QLatin1String("#CENSORED")) return CsaProtocolSession::GameResult::Censored;
    return std::nullopt;
}

CsaProtocolSession::GameEndCause parseEndCauseLine(QStringView line)
{
    if (line == QLatin1String("#RESIGN")) return CsaProtocolSession::GameEndCause::Resign;
    if (line == QLatin1String("#TIME_UP")) return CsaProtocolSession::GameEndCause::TimeUp;
    if (line == QLatin1String("#ILLEGAL_MOVE")) return CsaProtocolSession::GameEndCause::IllegalMove;
    if (line == QLatin1String("#SENNICHITE")) return CsaProtocolSession::GameEndCause::Sennichite;
    if (line == QLatin1String("#OUTE_SENNICHITE")) return CsaProtocolSession::GameEndCause::OuteSennichite;
    if (line == QLatin1String("#JISHOGI")) return CsaProtocolSession::GameEndCause::Jishogi;
    if (line == QLatin1String("#MAX_MOVES")) return CsaProtocolSession::GameEndCause::MaxMoves;
    if (line == QLatin1String("#ILLEGAL_ACTION")) return CsaProtocolSession::GameEndCause::IllegalAction;
    return CsaProtocolSession::GameEndCause::Unknown;
}

void appendEffects(CsaProtocolSession::Effects& dst, CsaProtocolSession::Effects src)
{
    for (auto& effect : src) {
        dst.push_back(std::move(effect));
    }
}

} // namespace

bool CsaProtocolSession::isTurnBoundCommand(QStringView command)
{
    if (command.startsWith(QLatin1Char('+')) || command.startsWith(QLatin1Char('-'))) {
        return true;
    }
    return command.startsWith(QLatin1Char('%')) && !command.startsWith(QLatin1String("%%"));
}

QString CsaProtocolSession::redactSensitiveCommand(const QString& command)
{
    QString display = command;
    static const QRegularExpression kLoginPrefix(
        QStringLiteral("^\\s*LOGIN\\b"), QRegularExpression::CaseInsensitiveOption);
    if (kLoginPrefix.match(command).hasMatch()) {
        static const QRegularExpression kPasswordPattern(
            QStringLiteral("^(\\s*LOGIN\\s+\\S+)\\s+.*$"), QRegularExpression::CaseInsensitiveOption);
        if (kPasswordPattern.match(display).hasMatch()) {
            display.replace(kPasswordPattern, QStringLiteral("\\1 *****"));
        } else {
            display = QStringLiteral("LOGIN *****");
        }
    }
    return display;
}

CsaProtocolSession::State CsaProtocolSession::state() const
{
    return std::visit([](const auto& phase) -> State {
        using T = std::decay_t<decltype(phase)>;
        if constexpr (std::is_same_v<T, DisconnectedPhase>) {
            return State::Disconnected;
        } else if constexpr (std::is_same_v<T, ConnectingPhase>) {
            return State::Connecting;
        } else if constexpr (std::is_same_v<T, ConnectedPhase> || std::is_same_v<T, LoggingInPhase>) {
            return State::Connected;
        } else if constexpr (std::is_same_v<T, WaitingPhase>) {
            return phase.subState;
        } else if constexpr (std::is_same_v<T, LoggingOutPhase>) {
            return phase.visibleState;
        } else if constexpr (std::is_same_v<T, GameReadyPhase>) {
            return State::GameReady;
        } else {
            return State::InGame;
        }
    }, m_phase);
}

const CsaGameSummary& CsaProtocolSession::gameSummary() const
{
    return std::visit([this](const auto& phase) -> const CsaGameSummary& {
        using T = std::decay_t<decltype(phase)>;
        if constexpr (std::is_same_v<T, WaitingPhase> || std::is_same_v<T, LoggingOutPhase>) {
            return phase.lastSummary;
        } else if constexpr (std::is_same_v<T, GameReadyPhase> || std::is_same_v<T, InGamePhase>) {
            return phase.summary;
        } else {
            return m_emptySummary;
        }
    }, m_phase);
}

bool CsaProtocolSession::isMyTurn() const
{
    const auto* inGame = std::get_if<InGamePhase>(&m_phase);
    return inGame != nullptr && inGame->isMyTurn;
}

bool CsaProtocolSession::awaitingMoveConfirmation() const
{
    const auto* inGame = std::get_if<InGamePhase>(&m_phase);
    return inGame != nullptr && inGame->awaitingMoveConfirmation;
}

CsaProtocolSession::Effects CsaProtocolSession::transitionTo(Phase next, bool emitStateChange)
{
    Effects out;
    const State prevState = state();
    const bool wasInGame = std::holds_alternative<InGamePhase>(m_phase);
    const bool wasLoggingIn = std::holds_alternative<LoggingInPhase>(m_phase);
    const bool wasLoggingOut = std::holds_alternative<LoggingOutPhase>(m_phase);

    m_phase = std::move(next);

    const State nextState = state();
    const bool nowInGame = std::holds_alternative<InGamePhase>(m_phase);
    const bool nowLoggingIn = std::holds_alternative<LoggingInPhase>(m_phase);
    const bool nowLoggingOut = std::holds_alternative<LoggingOutPhase>(m_phase);

    if (wasLoggingIn && !nowLoggingIn) {
        out.push_back(DisarmLoginTimer{});
    }
    if (wasLoggingOut && !nowLoggingOut) {
        out.push_back(DisarmLogoutTimer{});
    }
    if (wasInGame && !nowInGame) {
        out.push_back(DisarmKeepAlive{});
    } else if (!wasInGame && nowInGame) {
        out.push_back(ArmKeepAlive{});
    }
    if (emitStateChange && prevState != nextState) {
        out.push_back(StateChanged{nextState});
    }
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::requestConnect(
    const QString& host, int port, bool useTls, bool sslSupported)
{
    const bool isDisconnected = std::holds_alternative<DisconnectedPhase>(m_phase);
    const bool isLoggingOut = std::holds_alternative<LoggingOutPhase>(m_phase);
    if (!isDisconnected && !isLoggingOut) {
        return {ProtocolError{ErrorKind::AlreadyConnected, {}, 0}};
    }

    // 引数・環境検証を先に行い、失敗時に LOGOUT 待機中の既存接続を壊さない
    bool hostInvalid = host.isEmpty() || Csa::containsInvalidLineChars(host);
    for (const QChar ch : host) {
        if (ch.isSpace() || ch.unicode() < 0x20 || ch.unicode() == 0x7F) {
            hostInvalid = true;
            break;
        }
    }
    if (hostInvalid) {
        return {ProtocolError{ErrorKind::InvalidHost, {}, 0}};
    }
    if (port < kMinPort || port > kMaxPort) {
        return {ProtocolError{ErrorKind::InvalidPort, {}, port}};
    }
    if (useTls && !sslSupported) {
        return {ProtocolError{ErrorKind::TlsUnavailable, {}, 0}};
    }

    Effects out;
    if (isLoggingOut) {
        qCInfo(lcNetwork) << "Abandoning pending LOGOUT to reconnect";
        out.push_back(AbortTransport{});
    }

    appendEffects(out, transitionTo(ConnectingPhase{useTls}));
    out.push_back(ConnectTransport{host, static_cast<quint16>(port), useTls});
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::requestDisconnect(bool transportConnected)
{
    if (std::holds_alternative<LoggingOutPhase>(m_phase)) {
        return {};
    }

    Effects out;
    if (const auto* ready = std::get_if<GameReadyPhase>(&m_phase); ready && transportConnected) {
        const QString gameId = ready->summary.gameId;
        appendEffects(out, requestReject(gameId));
    }
    if (std::holds_alternative<WaitingPhase>(m_phase) && transportConnected) {
        appendEffects(out, requestLogout());
        return out;
    }

    out.push_back(CloseTransport{});
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::requestLogin(
    const QString& username, const QString& password, bool transportEncrypted)
{
    const auto* connected = std::get_if<ConnectedPhase>(&m_phase);
    if (!connected) {
        return {ProtocolError{ErrorKind::NotConnectedForLogin, {}, 0}};
    }
    if (connected->useTls && !transportEncrypted) {
        Effects out;
        out.push_back(AbortTransport{});
        appendEffects(out, transitionTo(DisconnectedPhase{}));
        out.push_back(ProtocolError{ErrorKind::TlsNotEncrypted, {}, 0});
        return out;
    }

    auto hasSpace = [](const QString& s) {
        for (const QChar ch : s) {
            if (ch.isSpace()) return true;
        }
        return false;
    };
    if (username.isEmpty() || password.isEmpty() || hasSpace(username) || hasSpace(password)
        || Csa::containsInvalidLineChars(username) || Csa::containsInvalidLineChars(password)) {
        return {ProtocolError{ErrorKind::InvalidLineChars, {}, 0}};
    }
    QString cmd = QStringLiteral("LOGIN %1 %2").arg(username, password);
    if (Csa::containsInvalidLineChars(cmd)) {
        SecureMemory::wipe(cmd);
        return {ProtocolError{ErrorKind::InvalidLineChars, {}, 0}};
    }
    const QString redacted = redactSensitiveCommand(cmd);
    const bool useTls = connected->useTls;
    Effects out = transitionTo(LoggingInPhase{useTls, username}, false);
    out.push_back(SendLine{std::move(cmd), redacted, WriteKind::Login});
    out.push_back(ArmLoginTimer{});
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::requestLogout()
{
    auto* waiting = std::get_if<WaitingPhase>(&m_phase);
    if (!waiting) {
        return {};
    }

    const State visible = waiting->subState;
    CsaGameSummary summary = std::move(waiting->lastSummary);
    // 読みかけの Game_Summary は LoggingOut 遷移時に自動破棄される
    Effects out = transitionTo(LoggingOutPhase{visible, std::move(summary), false}, false);
    out.push_back(SendLine{QStringLiteral("LOGOUT"), QStringLiteral("LOGOUT"), WriteKind::Logout});
    out.push_back(ArmLogoutTimer{});
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::requestAgree(const QString& gameId)
{
    auto* ready = std::get_if<GameReadyPhase>(&m_phase);
    if (!ready) {
        return {ProtocolError{ErrorKind::NotGameReady, {}, 0}};
    }
    if (ready->agreeSent) {
        return {};
    }
    if (Csa::containsInvalidLineChars(gameId)) {
        return {ProtocolError{ErrorKind::InvalidLineChars, {}, 0}};
    }

    QString cmd = QStringLiteral("AGREE");
    if (!gameId.isEmpty()) {
        cmd += QLatin1Char(' ') + gameId;
    }
    ready->agreeSent = true;
    return {SendLine{cmd, cmd, WriteKind::Agree}};
}

CsaProtocolSession::Effects CsaProtocolSession::requestReject(const QString& gameId)
{
    auto* ready = std::get_if<GameReadyPhase>(&m_phase);
    if (!ready) {
        return {};
    }
    if (Csa::containsInvalidLineChars(gameId)) {
        return {ProtocolError{ErrorKind::InvalidLineChars, {}, 0}};
    }

    QString cmd = QStringLiteral("REJECT");
    if (!gameId.isEmpty()) {
        cmd += QLatin1Char(' ') + gameId;
    }
    CsaGameSummary summary = std::move(ready->summary);
    Effects out;
    out.push_back(SendLine{cmd, cmd, WriteKind::General});
    // 仕様 3.3: 拒否後はサーバーの REJECT: 通知を待たず対局待ち状態に戻る
    appendEffects(out, transitionTo(WaitingPhase{State::WaitingForGame, std::nullopt, std::move(summary)}));
    return out;
}

bool CsaProtocolSession::checkTurnBoundAllowed(
    const InGamePhase& inGame, const QString& what, Effects& out) const
{
    if (!inGame.isMyTurn) {
        out.push_back(CommandRejected{RejectReason::NotMyTurn, what});
        return false;
    }
    if (inGame.awaitingMoveConfirmation) {
        out.push_back(CommandRejected{RejectReason::AwaitingConfirmation, what});
        return false;
    }
    return true;
}

CsaProtocolSession::MoveRequestResult CsaProtocolSession::requestMove(const QString& move)
{
    auto* inGame = std::get_if<InGamePhase>(&m_phase);
    if (!inGame) {
        return {{ProtocolError{ErrorKind::NotInGame, {}, 0}}, false};
    }

    Effects out;
    if (!checkTurnBoundAllowed(*inGame, move, out)) {
        return {std::move(out), false};
    }
    if (Csa::containsInvalidLineChars(move)) {
        return {{ProtocolError{ErrorKind::InvalidLineChars, {}, 0}}, false};
    }

    inGame->awaitingMoveConfirmation = true;
    inGame->pendingMove = move;
    out.push_back(SendLine{move, move, WriteKind::TurnBound});
    return {std::move(out), true};
}

CsaProtocolSession::Effects CsaProtocolSession::requestTurnBoundSpecial(const QString& command)
{
    auto* inGame = std::get_if<InGamePhase>(&m_phase);
    if (!inGame) {
        return {};
    }
    Effects out;
    if (!checkTurnBoundAllowed(*inGame, command, out)) {
        return out;
    }
    inGame->awaitingMoveConfirmation = true;
    inGame->pendingMove.reset();
    out.push_back(SendLine{command, command, WriteKind::TurnBound});
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::requestResign()
{
    return requestTurnBoundSpecial(QStringLiteral("%TORYO"));
}

CsaProtocolSession::Effects CsaProtocolSession::requestDeclareWin()
{
    return requestTurnBoundSpecial(QStringLiteral("%KACHI"));
}

CsaProtocolSession::Effects CsaProtocolSession::requestChudan()
{
    return requestTurnBoundSpecial(QStringLiteral("%CHUDAN"));
}

CsaProtocolSession::Effects CsaProtocolSession::requestRawCommand(
    const QString& command, std::optional<qint64> msSinceLastSend)
{
    if (command.isEmpty()) {
        if (!std::holds_alternative<InGamePhase>(m_phase)) {
            return {CommandRejected{RejectReason::KeepAliveGameOnly, {}}};
        }
        if (msSinceLastSend.has_value() && *msSinceLastSend < kKeepAliveMinIntervalMs) {
            return {CommandRejected{RejectReason::KeepAliveTooSoon, {}}};
        }
        return {SendKeepAlive{}};
    }

    if (Csa::containsInvalidLineChars(command)) {
        return {ProtocolError{ErrorKind::InvalidLineChars, {}, 0}};
    }

    if (auto* inGame = std::get_if<InGamePhase>(&m_phase); inGame && isTurnBoundCommand(command)) {
        Effects out;
        if (!checkTurnBoundAllowed(*inGame, command, out)) {
            return out;
        }
        inGame->awaitingMoveConfirmation = true;
        if (command.startsWith(QLatin1Char('+')) || command.startsWith(QLatin1Char('-'))) {
            inGame->pendingMove = command;
        } else {
            inGame->pendingMove.reset();
        }
        out.push_back(SendLine{command, redactSensitiveCommand(command), WriteKind::TurnBound});
        return out;
    }

    return {SendLine{command, redactSensitiveCommand(command), WriteKind::General}};
}

CsaProtocolSession::Effects CsaProtocolSession::onTransportConnected()
{
    const auto* connecting = std::get_if<ConnectingPhase>(&m_phase);
    if (!connecting) {
        return {};
    }
    return transitionTo(ConnectedPhase{connecting->useTls});
}

CsaProtocolSession::Effects CsaProtocolSession::onTransportDisconnected()
{
    return transitionTo(DisconnectedPhase{});
}

CsaProtocolSession::Effects CsaProtocolSession::onTransportError(
    bool isRemoteHostClosed, const QString& errorMessage)
{
    const bool expectedClose = std::holds_alternative<LoggingOutPhase>(m_phase)
        || (std::holds_alternative<WaitingPhase>(m_phase)
            && std::get<WaitingPhase>(m_phase).subState == State::GameOver);

    if (expectedClose && isRemoteHostClosed) {
        qCInfo(lcNetwork) << "Connection closed by server (expected)";
        return transitionTo(DisconnectedPhase{});
    }

    Effects out;
    out.push_back(AbortTransport{});
    out.push_back(ProtocolError{ErrorKind::TransportError, errorMessage, 0});
    appendEffects(out, transitionTo(DisconnectedPhase{}));
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::onConnectTimeout()
{
    if (!std::holds_alternative<ConnectingPhase>(m_phase)) {
        return {};
    }
    Effects out;
    out.push_back(ProtocolError{ErrorKind::ConnectTimeout, {}, 0});
    appendEffects(out, transitionTo(DisconnectedPhase{}));
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::onLoginTimeout()
{
    if (!std::holds_alternative<LoggingInPhase>(m_phase)) {
        return {};
    }
    Effects out;
    out.push_back(AbortTransport{});
    out.push_back(ProtocolError{ErrorKind::LoginTimeout, {}, 0});
    appendEffects(out, transitionTo(DisconnectedPhase{}));
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::onOversizedInput()
{
    Effects out;
    appendEffects(out, transitionTo(DisconnectedPhase{}));
    out.push_back(ProtocolError{ErrorKind::OversizedInput, {}, 0});
    return out;
}

CsaProtocolSession::Effects CsaProtocolSession::onLogoutTimeout()
{
    auto* loggingOut = std::get_if<LoggingOutPhase>(&m_phase);
    if (!loggingOut || loggingOut->completed) {
        return {};
    }
    qCWarning(lcNetwork) << "LOGOUT:completed not received; closing the connection";
    loggingOut->completed = true;
    return {CloseTransport{}};
}

CsaProtocolSession::Effects CsaProtocolSession::onKeepAliveDue(bool transportConnected)
{
    if (!std::holds_alternative<InGamePhase>(m_phase) || !transportConnected) {
        return {DisarmKeepAlive{}};
    }
    return {SendKeepAlive{}};
}

CsaProtocolSession::Effects CsaProtocolSession::onWriteFailed(WriteKind kind)
{
    switch (kind) {
    case WriteKind::General:
        return {};
    case WriteKind::Login:
        if (const auto* loggingIn = std::get_if<LoggingInPhase>(&m_phase)) {
            return transitionTo(ConnectedPhase{loggingIn->useTls}, false);
        }
        return {};
    case WriteKind::Logout:
        if (auto* loggingOut = std::get_if<LoggingOutPhase>(&m_phase)) {
            loggingOut->completed = true;
            return {DisarmLogoutTimer{}, CloseTransport{}};
        }
        return {};
    case WriteKind::Agree:
        if (auto* ready = std::get_if<GameReadyPhase>(&m_phase)) {
            ready->agreeSent = false;
        }
        return {};
    case WriteKind::TurnBound:
        if (auto* inGame = std::get_if<InGamePhase>(&m_phase)) {
            inGame->awaitingMoveConfirmation = false;
            inGame->pendingMove.reset();
        }
        return {};
    }
    return {};
}

CsaProtocolSession::Effects CsaProtocolSession::onLineReceived(const QString& line)
{
    Effects out;
    if (std::holds_alternative<ConnectedPhase>(m_phase) || std::holds_alternative<LoggingInPhase>(m_phase)) {
        processLoginLine(line, out);
    } else if (auto* waiting = std::get_if<WaitingPhase>(&m_phase)) {
        if (waiting->summaryReader) {
            processSummaryLine(line, out);
        } else {
            processWaitingLine(line, out);
        }
    } else if (std::holds_alternative<LoggingOutPhase>(m_phase)) {
        // LOGOUT 応答待ち中は新しい Game_Summary を無視し、LOGOUT: 応答のみ処理する（セキュリティ監査 V11）
        if (line.startsWith(QLatin1String("LOGOUT:"))) {
            handleLogoutResponse(out);
        }
    } else if (std::holds_alternative<GameReadyPhase>(m_phase)) {
        processGameReadyLine(line, out);
    } else if (std::holds_alternative<InGamePhase>(m_phase)) {
        processInGameLine(line, out);
    }
    return out;
}

void CsaProtocolSession::processLoginLine(const QString& line, Effects& out)
{
    if (!line.startsWith(QLatin1String("LOGIN:"))) {
        return;
    }
    const auto* loggingIn = std::get_if<LoggingInPhase>(&m_phase);
    // CSA 1.2.1: 失敗は "LOGIN:incorrect"、成功は "LOGIN:<username> OK"（部分一致・未要求ログインを防ぐ。L-8 / L8）
    if (line == QLatin1String("LOGIN:incorrect")) {
        if (loggingIn) {
            appendEffects(out, transitionTo(ConnectedPhase{loggingIn->useTls}, false));
        }
        out.push_back(LoginFailed{});
    } else if (loggingIn && line.endsWith(QLatin1String(" OK")) && line.size() > 9) {
        const QStringView userPart = QStringView(line).mid(6, line.size() - 9);
        bool validUser = !userPart.isEmpty() && userPart != u"incorrect" && userPart == loggingIn->username;
        for (const QChar ch : userPart) {
            if (ch.isSpace()) {
                validUser = false;
                break;
            }
        }
        if (validUser) {
            appendEffects(out, transitionTo(WaitingPhase{State::LoggedIn, std::nullopt, {}}));
            out.push_back(LoginSucceeded{});
        }
    }
}

void CsaProtocolSession::processWaitingLine(const QString& line, Effects& out)
{
    auto* waiting = std::get_if<WaitingPhase>(&m_phase);
    if (!waiting) {
        return;
    }
    if (line == QLatin1String("BEGIN Game_Summary")) {
        waiting->summaryReader.emplace();
    } else if (line.startsWith(QLatin1String("LOGOUT:"))) {
        handleLogoutResponse(out);
    }
}

void CsaProtocolSession::processSummaryLine(const QString& line, Effects& out)
{
    auto* waiting = std::get_if<WaitingPhase>(&m_phase);
    if (!waiting || !waiting->summaryReader) {
        return;
    }
    switch (waiting->summaryReader->read(line)) {
    case CsaGameSummaryReader::Status::Reading:
        break;
    case CsaGameSummaryReader::Status::Finished: {
        CsaGameSummary summary = waiting->summaryReader->summary();
        appendEffects(out, transitionTo(GameReadyPhase{summary, false}));
        out.push_back(GameSummaryReceived{std::move(summary)});
        break;
    }
    case CsaGameSummaryReader::Status::TooLarge:
        out.push_back(AbortTransport{});
        appendEffects(out, transitionTo(DisconnectedPhase{}));
        out.push_back(ProtocolError{ErrorKind::OversizedInput, {}, 0});
        break;
    }
}

void CsaProtocolSession::processGameReadyLine(const QString& line, Effects& out)
{
    auto* ready = std::get_if<GameReadyPhase>(&m_phase);
    if (!ready) {
        return;
    }

    if (line.startsWith(QLatin1String("START:"))) {
        // 同意を送っていない対局は始めない（セキュリティ監査 V17）
        if (!ready->agreeSent) {
            qCWarning(lcNetwork) << "START received before AGREE";
            out.push_back(AbortTransport{});
            appendEffects(out, transitionTo(DisconnectedPhase{}));
            out.push_back(ProtocolError{ErrorKind::UnexpectedStartBeforeAgree, {}, 0});
            return;
        }
        const QString gameId = line.mid(6);
        if (!ready->summary.gameId.isEmpty() && gameId != ready->summary.gameId) {
            qCWarning(lcNetwork) << "START gameId mismatch:" << gameId << "expected:" << ready->summary.gameId;
            out.push_back(AbortTransport{});
            appendEffects(out, transitionTo(DisconnectedPhase{}));
            out.push_back(ProtocolError{ErrorKind::UnexpectedStartBeforeAgree, {}, 0});
            return;
        }
        CsaGameSummary summary = std::move(ready->summary);
        const bool myTurn = summary.movesFirst();
        appendEffects(out, transitionTo(InGamePhase{std::move(summary), myTurn, false, std::nullopt, std::nullopt, 0}));
        out.push_back(GameStarted{gameId});
    } else if (line.startsWith(QLatin1String("REJECT:"))) {
        const qsizetype byIndex = line.indexOf(QLatin1String(" by "));
        if (byIndex < kRejectPrefixLength || byIndex + 4 >= line.size()) {
            qCWarning(lcNetwork) << "Malformed REJECT line:" << line;
            return;
        }
        const QString gameId = line.mid(kRejectPrefixLength, byIndex - kRejectPrefixLength);
        const QString rejector = line.mid(byIndex + 4);
        CsaGameSummary summary = std::move(ready->summary);
        appendEffects(out, transitionTo(WaitingPhase{State::WaitingForGame, std::nullopt, std::move(summary)}));
        out.push_back(GameRejected{gameId, rejector});
    } else if (line.startsWith(QLatin1String("LOGOUT:"))) {
        handleLogoutResponse(out);
    }
}

void CsaProtocolSession::processInGameLine(const QString& line, Effects& out)
{
    auto* inGame = std::get_if<InGamePhase>(&m_phase);
    if (!inGame) {
        return;
    }

    // shogi-server の拡張コマンド応答（例: ##[WHO]）は対局状態に反映しない
    if (line.startsWith(QLatin1String("##"))) {
        return;
    }

    if (line.startsWith(QLatin1Char('#'))) {
        processResultLine(line, out);
        return;
    }

    if (line.startsWith(QLatin1Char('%'))) {
        // CSA 仕様の既知の特殊指し手行のみ受理し、未知の '%' 行で保留中の着手を破棄させない（L-3）
        QStringView token = line;
        const qsizetype comma = line.indexOf(QLatin1Char(','));
        bool validFormat = true;
        if (comma >= 0) {
            token = QStringView(line).left(comma);
            const QStringView suffix = QStringView(line).mid(comma + 1);
            if (suffix.size() < 2 || suffix.at(0) != QLatin1Char('T')) {
                validFormat = false;
            } else {
                for (qsizetype i = 1; i < suffix.size(); ++i) {
                    if (!suffix.at(i).isDigit()) {
                        validFormat = false;
                        break;
                    }
                }
            }
        }
        const bool knownToken = validFormat
            && (token == u"%TORYO" || token == u"%CHUDAN" || token == u"%SENNICHITE"
                || token == u"%TIME_UP" || token == u"%ILLEGAL_MOVE"
                || token == u"%+ILLEGAL_ACTION" || token == u"%-ILLEGAL_ACTION"
                || token == u"%JISHOGI" || token == u"%KACHI" || token == u"%HIKIWAKE"
                || token == u"%MATTA" || token == u"%TUMI" || token == u"%FUZUMI"
                || token == u"%ERROR");
        if (!knownToken) {
            qCWarning(lcNetwork) << "Ignoring unknown CSA special line:" << line;
            return;
        }
        const int consumedTime = CsaGameSummary::consumedUnits(line);
        const bool moverIsBlack = inGame->isMyTurn ? inGame->summary.isBlackSide() : !inGame->summary.isBlackSide();
        inGame->endMoveConsumedTimeMs = inGame->summary.unitsToMs(moverIsBlack, consumedTime);
        inGame->awaitingMoveConfirmation = false;
        inGame->pendingMove.reset();
        return;
    }

    if ((line.startsWith(QLatin1Char('+')) || line.startsWith(QLatin1Char('-'))) && line.length() > 1) {
        processMoveLine(line, out);
    }
}

void CsaProtocolSession::processResultLine(const QString& line, Effects& out)
{
    auto* inGame = std::get_if<InGamePhase>(&m_phase);
    if (!inGame) {
        return;
    }

    if (line == QLatin1String("#CHUDAN")) {
        const int consumedMs = inGame->endMoveConsumedTimeMs;
        CsaGameSummary summary = std::move(inGame->summary);
        appendEffects(out, transitionTo(WaitingPhase{State::GameOver, std::nullopt, std::move(summary)}));
        out.push_back(GameInterrupted{});
        out.push_back(GameEnded{GameResult::Chudan, GameEndCause::Chudan, consumedMs});
        return;
    }

    // 勝敗行（#WIN / #LOSE / #DRAW / #CENSORED）が到着したときだけ終局を確定する。
    // 非結果の # 行（原因行や未知の拡張 # 行）が連続しても誤って早期終局させず、最新の原因候補を保持する。
    if (const auto result = parseResultLine(line); result.has_value()) {
        const GameEndCause cause = inGame->pendingEndCauseLine
            ? parseEndCauseLine(*inGame->pendingEndCauseLine)
            : GameEndCause::Unknown;
        const int consumedMs = inGame->endMoveConsumedTimeMs;
        CsaGameSummary summary = std::move(inGame->summary);
        appendEffects(out, transitionTo(WaitingPhase{State::GameOver, std::nullopt, std::move(summary)}));
        out.push_back(GameEnded{*result, cause, consumedMs});
        return;
    }

    inGame->pendingEndCauseLine = line;
}

void CsaProtocolSession::processMoveLine(const QString& line, Effects& out)
{
    auto* inGame = std::get_if<InGamePhase>(&m_phase);
    if (!inGame) {
        return;
    }

    inGame->pendingEndCauseLine.reset();

    const qsizetype commaPos = line.indexOf(QLatin1Char(','));
    const QString move = (commaPos > 0) ? line.left(commaPos) : line;
    const int consumedTime = CsaGameSummary::consumedUnits(line);

    const bool isBlackMove = move.startsWith(QLatin1Char('+'));
    const int consumedTimeMs = inGame->summary.unitsToMs(isBlackMove, consumedTime);
    const bool wasMyTurn = inGame->isMyTurn;
    const bool mySideIsBlack = inGame->summary.isBlackSide();

    if (wasMyTurn) {
        if (!inGame->awaitingMoveConfirmation || !inGame->pendingMove || *inGame->pendingMove != move
            || isBlackMove != mySideIsBlack) {
            qCWarning(lcNetwork) << "Unexpected move confirmation from server:" << move;
            out.push_back(AbortTransport{});
            appendEffects(out, transitionTo(DisconnectedPhase{}));
            out.push_back(ProtocolError{ErrorKind::UnexpectedMove, move, 0});
            return;
        }
    } else if (isBlackMove == mySideIsBlack) {
        qCWarning(lcNetwork) << "Opponent move has own turn sign:" << move;
        out.push_back(AbortTransport{});
        appendEffects(out, transitionTo(DisconnectedPhase{}));
        out.push_back(ProtocolError{ErrorKind::UnexpectedMove, move, 0});
        return;
    }

    inGame->isMyTurn = (inGame->summary.myTurn == (isBlackMove ? Turn::White : Turn::Black));
    inGame->awaitingMoveConfirmation = false;
    inGame->pendingMove.reset();

    if (wasMyTurn) {
        out.push_back(MoveConfirmed{move, consumedTimeMs});
    } else {
        out.push_back(MoveReceived{move, consumedTimeMs});
    }
}

void CsaProtocolSession::handleLogoutResponse(Effects& out)
{
    if (auto* loggingOut = std::get_if<LoggingOutPhase>(&m_phase)) {
        if (loggingOut->completed) {
            return;
        }
        loggingOut->completed = true;
    } else {
        // 頼んでいない LOGOUT: でも閉じる（セキュリティ監査 V11）
        const State visible = state();
        CsaGameSummary summary = gameSummary();
        appendEffects(out, transitionTo(LoggingOutPhase{visible, std::move(summary), true}, false));
    }

    out.push_back(DisarmLogoutTimer{});
    out.push_back(LogoutCompleted{});
    out.push_back(CloseTransport{});
}
