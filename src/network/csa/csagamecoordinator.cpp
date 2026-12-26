/// @file csagamecoordinator.cpp
/// @brief CSA通信対局コーディネータクラスの実装

#include "csagamecoordinator.h"

#include <QMetaEnum>

#include "builtinengines.h"
#include "csamoveconverter.h"
#include "csaverdictwait.h"
#include "gameboard.h"
#include "logcategories.h"
#include "matchrecordsink.h"
#include "securememory.h"
#include "shogiboard.h"
#include "shogiclock.h"

CsaGameCoordinator::CsaGameCoordinator(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_driver({deps.gameBoard, deps.clock, deps.activity, this})
    , m_client(new CsaClient(this))
    , m_engine(deps.engines, this)
    , m_series(new CsaGameSeries(this))
    , m_verdict(new CsaVerdictWait(kVerdictTimeoutMs, this))
    , m_agreeDelay(new QTimer(this))
{
    connect(&m_engine, &NetworkEnginePlayer::initialized, this, &CsaGameCoordinator::onEngineInitialized);
    connect(&m_engine, &NetworkEnginePlayer::errorOccurred, this, &CsaGameCoordinator::onEngineError);
    connect(&m_engine, &NetworkEnginePlayer::resigned, this, &CsaGameCoordinator::onEngineResigned);
    connect(&m_engine, &NetworkEnginePlayer::declaredWin, this, &CsaGameCoordinator::onEngineDeclaredWin);
    connect(&m_engine, &NetworkEnginePlayer::moveReady, this, &CsaGameCoordinator::onEngineMoveReady);
    connect(m_verdict, &CsaVerdictWait::timedOut, this, &CsaGameCoordinator::onVerdictTimedOut);
    connect(m_series, &CsaGameSeries::reconnectDue, this, &CsaGameCoordinator::reconnectForNextGame);
    m_agreeDelay->setSingleShot(true);
    connect(m_agreeDelay, &QTimer::timeout, this, &CsaGameCoordinator::agreeToSummary);
    connect(m_client, &CsaClient::connectionStateChanged, this, &CsaGameCoordinator::onConnectionStateChanged);
    connect(m_client, &CsaClient::errorOccurred, this, &CsaGameCoordinator::onClientError);
    connect(m_client, &CsaClient::commandRejected, this, &CsaGameCoordinator::onCommandRejected);
    connect(m_client, &CsaClient::loginSucceeded, this, &CsaGameCoordinator::onLoginSucceeded);
    connect(m_client, &CsaClient::loginFailed, this, &CsaGameCoordinator::onLoginFailed);
    connect(m_client, &CsaClient::logoutCompleted, this, &CsaGameCoordinator::onLogoutCompleted);
    connect(m_client, &CsaClient::gameSummaryReceived, this, &CsaGameCoordinator::onGameSummaryReceived);
    connect(m_client, &CsaClient::gameStarted, this, &CsaGameCoordinator::onGameStarted);
    connect(m_client, &CsaClient::gameRejected, this, &CsaGameCoordinator::onGameRejected);
    connect(m_client, &CsaClient::moveReceived, this, &CsaGameCoordinator::onMoveReceived);
    connect(m_client, &CsaClient::moveConfirmed, this, &CsaGameCoordinator::onMoveConfirmed);
    connect(m_client, &CsaClient::gameEnded, this, &CsaGameCoordinator::onServerGameEnded);
    connect(m_client, &CsaClient::gameInterrupted, this, &CsaGameCoordinator::onGameInterrupted);
    connect(m_client, &CsaClient::rawMessageReceived, this, &CsaGameCoordinator::onRawMessageReceived);
    connect(m_client, &CsaClient::rawMessageSent, this, &CsaGameCoordinator::onRawMessageSent);
}

CsaGameCoordinator::~CsaGameCoordinator()
{
    cleanup();
}

// ============================================================
// 開始・停止・状態管理
// ============================================================

void CsaGameCoordinator::startGame(const StartOptions& options)
{
    const GameState state = gameState();
    if (state != GameState::Idle && state != GameState::Error && state != GameState::GameOver) {
        emit errorOccurred(tr("対局中は新しい対局を開始できません"));
        return;
    }

    cleanup();
    m_options = options;
    m_password = SecureMemory::SecureBytes::fromUtf8(m_options.password);
    SecureMemory::wipe(m_options.password);
    m_options.thinkingMarginMs = qMax(0, options.thinkingMarginMs);
    m_series->begin(options.gameLimit, options.reconnectAfterGame);
    m_client->setKeepAliveEnabled(options.keepAliveEnabled);
    m_client->setKeepAliveIntervalMs(options.keepAliveIntervalMs);
    m_client->setTcpKeepAliveEnabled(options.tcpKeepAliveEnabled);
    // ログインから START までの通信ログとエンジン起動ログを残すため、接続の前に前の対局のログを消す
    emit engineStarting();
    connectForGame();
}

void CsaGameCoordinator::stopGame()
{
    m_series->stop();
    if (m_phase == Phase::Playing && isMyTurn()) performResign();
    setPhase(Phase::Off);
    m_driver.stopClock();
    m_driver.releaseActivity();
    // 同意前の対局条件は、切断の前に拒否する（仕様 3.3。CsaClient::disconnectFromServer）
    cleanup();
}

CsaGameCoordinator::GameState CsaGameCoordinator::gameState() const
{
    switch (m_phase) {
    case Phase::Off: return GameState::Idle;
    case Phase::Failed: return GameState::Error;
    case Phase::Playing: return GameState::InGame;
    case Phase::Active:
    case Phase::Ended:
        break;
    }
    switch (m_client->connectionState()) {
    case CsaClient::ConnectionState::Disconnected:
        return m_phase == Phase::Ended ? GameState::GameOver : GameState::Error;
    case CsaClient::ConnectionState::Connecting: return GameState::Connecting;
    case CsaClient::ConnectionState::Connected: return GameState::LoggingIn;
    case CsaClient::ConnectionState::LoggedIn:
    case CsaClient::ConnectionState::WaitingForGame: return GameState::WaitingForMatch;
    case CsaClient::ConnectionState::GameReady: return GameState::WaitingForAgree;
    case CsaClient::ConnectionState::InGame: return GameState::InGame;
    case CsaClient::ConnectionState::GameOver: return GameState::GameOver;
    }
    return GameState::Error;
}

std::optional<QJsonObject> CsaGameCoordinator::statusJson() const
{
    const GameState state = gameState();
    if (state == GameState::Idle) return std::nullopt;
    return QJsonObject{
        {QStringLiteral("state"),
         QString::fromLatin1(QMetaEnum::fromType<GameState>().valueToKey(static_cast<quint64>(state)))},
        {QStringLiteral("is_my_turn"), isMyTurn()},
        {QStringLiteral("is_black"), isBlackSide()},
        {QStringLiteral("is_human"), isHumanPlayer()},
        {QStringLiteral("black_remaining_ms"), blackRemainingMs()},
        {QStringLiteral("white_remaining_ms"), whiteRemainingMs()},
        {QStringLiteral("black_consumed_ms"), blackTotalTimeMs()},
        {QStringLiteral("white_consumed_ms"), whiteTotalTimeMs()}};
}

void CsaGameCoordinator::setPhase(Phase phase)
{
    m_phase = phase;
    publishGameState();
}

bool CsaGameCoordinator::sessionContinues() const
{
    switch (m_phase) {
    case Phase::Off:
    case Phase::Failed:
        return false;
    case Phase::Playing:
        return true;
    case Phase::Active:
        return m_client->connectionState() != CsaClient::ConnectionState::Disconnected;
    case Phase::Ended:
        return moreGamesWanted() && (m_client->connectionState() != CsaClient::ConnectionState::Disconnected
                                     || m_series->isReconnectPending());
    }
    return false;
}

void CsaGameCoordinator::updateActivity()
{
    if (m_phase == Phase::Playing) return;
    if (!sessionContinues()) {
        m_driver.releaseActivity();
        return;
    }
    m_driver.ensureActivity(AppActivityState::Activity::DuringCsaConnection);
}

void CsaGameCoordinator::publishGameState()
{
    updateActivity();
    const GameState state = gameState();
    if (state == m_publishedState) return;
    m_publishedState = state;
    emit gameStateChanged(state);
}

bool CsaGameCoordinator::isMyTurn() const
{
    return turnState() == TurnState::MyTurn && !m_verdict->isPending();
}

bool CsaGameCoordinator::isBlackSide() const
{
    return m_progress.isBlackSide;
}

CsaGameCoordinator::TurnState CsaGameCoordinator::turnState() const
{
    if (m_phase != Phase::Playing) return TurnState::OpponentTurn;
    if (m_client->awaitingMoveConfirmation()) return TurnState::AwaitingConfirmation;
    return m_client->isMyTurn() ? TurnState::MyTurn : TurnState::OpponentTurn;
}

// ============================================================
// 操作（人間着手・投了・中断・宣言・即指し・生コマンド）
// ============================================================

bool CsaGameCoordinator::sendHumanMove(const UsiMove& move)
{
    if (m_phase != Phase::Playing || !isMyTurn() || !isHumanPlayer() || !m_driver.gameBoard())
        return false;
    if (!m_driver.isLegalMove(move)) return false;
    const Turn mySide = m_progress.isBlackSide ? Turn::Black : Turn::White;
    const QString csaMove = CsaMoveConverter::toCsa(move, mySide, m_driver.gameBoard()->board()->position());
    if (csaMove.isEmpty() || !m_client->sendMove(csaMove)) return false;
    // 駒を置いた時点に合わせて時計を止め、駒音を鳴らす（盤面はサーバー確認後に更新）
    m_driver.notifyMoveSent(mySide, m_driver.currentPly() + 1, std::nullopt, true);
    return true;
}

void CsaGameCoordinator::onResign()
{
    performResign();
}

void CsaGameCoordinator::performResign()
{
    if (m_phase != Phase::Playing) return;
    if (!isMyTurn()) {
        emit errorOccurred(tr("相手の手番です"));
        return;
    }
    m_driver.stopClock();
    // エンジンに指させている対局で人が投了したら、思考中のエンジンを直ちに止める（P2P 対局と同じ）
    m_engine.cancelThinking();
    m_progress.resignConsumedMs = static_cast<int>(elapsedThisTurn(m_progress.isBlackSide ? Turn::Black : Turn::White));
    qCDebug(lcNetwork) << "Resign consumed time:" << m_progress.resignConsumedMs << "ms";
    m_client->resign();
}

void CsaGameCoordinator::requestChudan()
{
    if (m_phase != Phase::Playing) return;
    if (!isMyTurn()) {
        emit errorOccurred(tr("相手の手番です"));
        return;
    }
    m_client->requestChudan();
}

void CsaGameCoordinator::declareWin()
{
    if (m_phase != Phase::Playing) return;
    if (!isMyTurn()) {
        emit errorOccurred(tr("相手の手番です"));
        return;
    }
    if (!m_progress.summary.allowsJishogiDeclaration()) {
        emit logMessage(tr("対局条件に入玉宣言ルール（Declaration:Jishogi）がありません。宣言は反則負けと判定される可能性があります"), true);
    }
    m_client->declareWin();
}

void CsaGameCoordinator::forceImmediateMove()
{
    if (m_phase != Phase::Playing || isHumanPlayer() || !isMyTurn()) return;
    m_engine.moveNow();
}

void CsaGameCoordinator::sendRawCommand(const QString& command)
{
    if (!m_client) {
        qCWarning(lcNetwork) << "sendRawCommand: client is null";
        return;
    }
    m_client->sendRawCommand(command);
}

// ============================================================
// 接続・対局条件・合意・エンジン起動
// ============================================================

void CsaGameCoordinator::connectForGame()
{
    m_series->setLastEndedByServer(false);
    m_phase = Phase::Active;
    emit logMessage(tr("サーバー %1:%2 に接続中...").arg(m_options.host).arg(m_options.port));
    m_client->connectToServer(m_options.host, m_options.port, m_options.transport);
    publishGameState();
}

void CsaGameCoordinator::onConnectionStateChanged(CsaClient::ConnectionState state)
{
    emit connectionStateChanged(isConnected());
    switch (state) {
    case CsaClient::ConnectionState::Connected: {
        emit logMessage(tr("接続完了。ログイン中..."));
        publishGameState();
        QString password = m_password.toUtf8String();
        m_client->login(m_options.username, password);
        SecureMemory::wipe(password);
        return;
    }
    case CsaClient::ConnectionState::Disconnected:
        switch (m_phase) {
        case Phase::Playing:
            endGame(CsaClient::GameResult::Chudan, CsaClient::GameEndCause::Chudan, 0, false);
            return;
        case Phase::Ended:
            if (m_series->scheduleReconnect()) {
                emit logMessage(tr("サーバーが切断しました。%1秒後に再接続します")
                                    .arg(CsaGameSeries::kReconnectDelayMs / 1000));
            }
            break;
        case Phase::Active:
            emit logMessage(tr("サーバーから切断されました"), true);
            break;
        case Phase::Off:
        case Phase::Failed:
            break;
        }
        break;
    default:
        break;
    }
    publishGameState();
}

void CsaGameCoordinator::onClientError(const QString& message)
{
    emit logMessage(tr("エラー: %1").arg(message), true);
    if (m_phase == Phase::Playing) {
        endGame(CsaClient::GameResult::Chudan, CsaClient::GameEndCause::Chudan, 0, false);
        return;
    }
    emit errorOccurred(message);
}

void CsaGameCoordinator::onCommandRejected(const QString& reason)
{
    emit logMessage(reason, true);
}

void CsaGameCoordinator::onLoginSucceeded()
{
    if (!m_options.reconnectAfterGame) {
        m_password.clear();
    }
    emit logMessage(tr("ログイン成功。対局待ち中..."));
    ensureEngineStarted();
}

void CsaGameCoordinator::onLoginFailed(const QString& reason)
{
    m_password.clear();
    emit logMessage(tr("ログイン失敗: %1").arg(reason), true);
    setPhase(Phase::Failed);
    m_client->disconnectFromServer();
    emit errorOccurred(reason);
}

void CsaGameCoordinator::onLogoutCompleted()
{
    emit logMessage(tr("ログアウト完了"));
    setPhase(Phase::Off);
}

void CsaGameCoordinator::ensureEngineStarted()
{
    if (isHumanPlayer() || m_engine.isActive()) return;
    if (m_options.enginePath.isEmpty()) {
        onEngineError(tr("エンジンパスが指定されていません"));
        return;
    }
    NetworkEnginePlayer::LaunchConfig config;
    config.enginePath = m_options.enginePath;
    config.engineName = m_options.engineName;
    config.role = QStringLiteral("CSA");
    config.side = m_progress.isBlackSide ? Turn::Black : Turn::White;
    config.timingSnapshot = [this](Turn side, bool pondering) {
        UsiGoTimeInput input = m_progress.engineTiming(pondering, elapsedThisTurn(m_progress.sideToMove()),
                                                       m_options.thinkingMarginMs);
        input.sideToMove = side;
        return MatchSearchTiming::fromInput(input);
    };
    m_engine.start(config);
}

void CsaGameCoordinator::onGameSummaryReceived(const CsaGameSummary& summary)
{
    if (m_phase == Phase::Off || m_phase == Phase::Failed) {
        emit logMessage(tr("通信対局を続けていないので、対局条件を拒否します"), true);
        m_client->reject(summary.gameId);
        m_client->disconnectFromServer();
        return;
    }

    m_progress = CsaGameProgress::forSummary(summary);
    emit logMessage(tr("対局条件を受信しました"));
    emit logMessage(tr("先手: %1, 後手: %2").arg(summary.blackName, summary.whiteName));
    const QList<CsaGameSummary::ConditionLine> conditionLines = summary.conditionLines();
    for (const CsaGameSummary::ConditionLine& line : conditionLines) emit logMessage(line.text, line.warning);

    if (!moreGamesWanted()) {
        emit logMessage(tr("予定の対局数を終えているので、対局条件を拒否します"), true);
        m_client->reject(summary.gameId);
        m_client->disconnectFromServer();
        return;
    }

    const QString rejectReason = summary.unsupportedReason(m_options.playerType == PlayerType::Engine);
    if (!rejectReason.isEmpty()) {
        emit logMessage(tr("対局条件を拒否します: %1").arg(rejectReason), true);
        m_client->reject(summary.gameId);
        if (++m_consecutiveRejects >= kMaxConsecutiveRejects) {
            failGame(tr("対局の拒否が連続して上限に達したため切断しました。"));
        }
        return;
    }

    QString positionProblem;
    const std::optional<RecordLine> startLine = m_progress.startLine(&positionProblem);
    if (!startLine) {
        emit logMessage(tr("対局条件を拒否します: 初期局面を読めません: %1").arg(positionProblem), true);
        m_client->reject(summary.gameId);
        if (++m_consecutiveRejects >= kMaxConsecutiveRejects) {
            failGame(tr("対局の拒否が連続して上限に達したため切断しました。"));
        }
        return;
    }
    m_initialRecord = *startLine;

    ensureEngineStarted();
    if (gameState() != GameState::WaitingForAgree) return;

    emit logMessage(tr("対局条件に同意します..."));
    agreeToSummary();
}

void CsaGameCoordinator::agreeToSummary()
{
    if (gameState() != GameState::WaitingForAgree) return;
    if (m_engine.isInitializing()) return;
    if (m_lastGameEnd.isValid() && m_lastGameEnd.elapsed() < kMinGameIntervalMs) {
        m_agreeDelay->start(static_cast<int>(kMinGameIntervalMs - m_lastGameEnd.elapsed()));
        return;
    }
    m_client->agree(m_progress.summary.gameId);
}

void CsaGameCoordinator::onGameStarted(const QString& gameId)
{
    if (m_phase == Phase::Off || m_phase == Phase::Failed) {
        m_client->disconnectFromServer();
        return;
    }
    if (!m_progress.summary.gameId.isEmpty() && gameId != m_progress.summary.gameId) {
        failGame(tr("対局IDが一致しません（期待: %1, 受信: %2）").arg(m_progress.summary.gameId, gameId));
        return;
    }

    m_consecutiveRejects = 0;
    emit logMessage(tr("対局開始！"));
    setPhase(Phase::Playing);

    m_progress.startClockFromSummary();
    m_turnTimer.start();

    const CsaGameSummary& summary = m_progress.summary;
    const bool myTurn = m_client->isMyTurn();

    std::optional<std::pair<qint64, qint64>> initialRemaining;
    if (!summary.isTimeUnlimited()) {
        initialRemaining = std::pair<qint64, qint64>{m_progress.blackRemainingMs, m_progress.whiteRemainingMs};
    }
    m_driver.beginMatch(LiveMatchDriver::StartParams::forMirror(
        AppActivityState::Activity::DuringCsaGame, m_initialRecord, recordStart(), summary.timeControl(),
        /*startClockNow=*/true, /*useNewGameReset=*/false, initialRemaining, summary.toMove));

    emit gameStarted(summary.blackName, summary.whiteName);
    if (!isHumanPlayer()) {
        emit matchEngineStarted(m_progress.isBlackSide ? Turn::Black : Turn::White,
                                BuiltinEngines::displayName(m_options.engineName));
    }
    if (!isHumanPlayer() && myTurn) startEngineThinking();
}

MatchRecordStart CsaGameCoordinator::recordStart() const
{
    MatchRecordStart start;
    start.startSfen = m_initialRecord.startSfen;
    start.players.seat(Turn::Black).humanName = m_progress.summary.blackName;
    start.players.seat(Turn::White).humanName = m_progress.summary.whiteName;
    start.timeControl = m_progress.summary.timeControl();
    start.autoSave = m_options.autoSave;
    return start;
}

void CsaGameCoordinator::onGameRejected(const QString& gameId, const QString& rejector)
{
    emit logMessage(tr("対局が拒否されました (ID: %1, 拒否者: %2)").arg(gameId, rejector), true);
    if (++m_consecutiveRejects >= kMaxConsecutiveRejects) {
        failGame(tr("対局の拒否が連続して上限に達したため切断しました。"));
    }
}

// ============================================================
// 指し手進行・裁定待ち・エンジン思考
// ============================================================

void CsaGameCoordinator::deferVerdict(const QString& logText, const QString& failureText)
{
    emit logMessage(logText, true);
    emit logMessage(tr("サーバーの裁定を待ちます"), false);
    m_verdict->begin(failureText);
}

bool CsaGameCoordinator::failIfVerdictPending()
{
    if (!m_verdict->isPending()) return false;
    failGame(m_verdict->take());
    return true;
}

void CsaGameCoordinator::onVerdictTimedOut(const QString& failureText)
{
    if (m_phase != Phase::Playing) return;
    emit logMessage(tr("サーバーの裁定が届きませんでした"), true);
    failGame(failureText);
}

bool CsaGameCoordinator::applyConfirmedMove(const QString& move, int consumedTimeMs, bool nowMyTurn)
{
    if (m_phase != Phase::Playing || !m_driver.gameBoard() || failIfVerdictPending()) return false;
    const int maxMoves = m_progress.summary.maxMoves;
    const int limit = maxMoves > 0 ? qMin(maxMoves, CsaGameSummary::kMaxGameMoves - 1) + 1 : CsaGameSummary::kMaxGameMoves;
    if (m_driver.currentPly() >= limit) {
        failGame(tr("手数の上限（%1手）を超えたので対局を中断しました").arg(limit));
        return false;
    }

    ShogiBoard* board = m_driver.gameBoard()->board();
    const std::optional<UsiMove> usiMove = board ? CsaMoveConverter::toUsi(move, board->position()) : std::nullopt;
    if (!usiMove) {
        deferVerdict(tr("指し手の適用に失敗しました: %1").arg(move),
                     tr("サーバーからの指し手を盤面に適用できません: %1").arg(move));
        return false;
    }
    const Piece targetPiece = board->pieceAt(usiMove->to);
    if (targetPiece == Piece::BlackKing || targetPiece == Piece::WhiteKing) {
        failGame(tr("サーバーからの指し手を盤面に適用できません: %1").arg(move));
        return false;
    }
    if (!m_driver.isLegalMove(*usiMove)) {
        deferVerdict(tr("指し手の適用に失敗しました: %1").arg(move),
                     tr("サーバーからの指し手を盤面に適用できません: %1").arg(move));
        return false;
    }

    const Turn mover = board->currentPlayer();
    const bool isBlackMove = (mover == Turn::Black);
    CsaGameProgress next = m_progress;
    next.recordMoveTime(isBlackMove, consumedTimeMs);

    const Turn mySide = next.isBlackSide ? Turn::Black : Turn::White;
    LiveMatchDriver::MirrorMoveParams params;
    params.move = *usiMove;
    params.validateLegality = true;
    params.spentMs = consumedTimeMs;
    params.explicitTime = next.moveTime(isBlackMove, consumedTimeMs);
    if (!next.summary.isTimeUnlimited()) {
        params.clock.remainingMs = std::pair<qint64, qint64>{next.blackRemainingMs, next.whiteRemainingMs};
    }
    params.clock.nextTurn = nowMyTurn ? mySide : opponent(mySide);
    params.clock.startClock = true;
    // 人間が盤で指した自分の手は、送ったとき（sendHumanMove）に駒音を鳴らしている
    params.notifyPieceSound = !(!nowMyTurn && isHumanPlayer());

    const std::optional<RecordEntry> committed = m_driver.commitMirrorMove(params);
    if (!committed) {
        deferVerdict(tr("指し手の適用に失敗しました: %1").arg(move),
                     tr("サーバーからの指し手を盤面に適用できません: %1").arg(move));
        return false;
    }

    m_progress = std::move(next);
    m_turnTimer.start();
    return true;
}

void CsaGameCoordinator::onMoveReceived(const QString& move, int consumedTimeMs)
{
    qCDebug(lcNetwork).noquote() << "opponent move:" << move << "consumed" << consumedTimeMs << "ms";
    if (applyConfirmedMove(move, consumedTimeMs, true) && !isHumanPlayer()) {
        startEngineThinking();
    }
}

void CsaGameCoordinator::onMoveConfirmed(const QString& move, int consumedTimeMs)
{
    qCDebug(lcNetwork).noquote() << "move confirmed:" << move << "consumed" << consumedTimeMs << "ms";
    applyConfirmedMove(move, consumedTimeMs, false);
}

void CsaGameCoordinator::startEngineThinking()
{
    if (!m_engine.isReady() || isHumanPlayer()) return;
    const std::optional<UsiPosition> position = m_driver.usiPosition();
    if (!position) {
        emit logMessage(tr("エンジンに送る局面を作れません"), true);
        return;
    }
    qCDebug(lcNetwork) << "engine starts thinking";
    m_engine.requestMove(*position);
}

void CsaGameCoordinator::onEngineMoveReady(const UsiMatchMove& result)
{
    if (!isMyTurn()) return;
    if (!result.move.isValid()) {
        emit logMessage(tr("エンジンが有効な指し手を返しませんでした"), true);
        performResign();
        return;
    }
    ShogiBoard* board = m_driver.gameBoard() ? m_driver.gameBoard()->board() : nullptr;
    if (!board) {
        emit logMessage(tr("盤面が取得できませんでした"), true);
        performResign();
        return;
    }

    const Turn mySide = m_progress.isBlackSide ? Turn::Black : Turn::White;
    const QString csaMove = CsaMoveConverter::toCsa(result.move, mySide, board->position());
    if (csaMove.isEmpty()) {
        emit logMessage(tr("指し手の駒種変換に失敗しました"), true);
        performResign();
        return;
    }
    qCDebug(lcNetwork).noquote() << "engine move in CSA format:" << csaMove;
    if (m_client->sendMove(csaMove)) {
        // 人間着手および P2P エンジン着手と同じく、送信時点で表示時計を止める（盤面と駒音はサーバー確認後）
        m_driver.notifyMoveSent(mySide, m_driver.currentPly() + 1, std::nullopt, false);
        emit engineMovePlayed(mySide, m_driver.currentPly() + 1, result.score);
    }
}

// ============================================================
// 終局・再接続・ログ・エンジン通知
// ============================================================

void CsaGameCoordinator::onServerGameEnded(CsaClient::GameResult result, CsaClient::GameEndCause cause,
                                           int consumedTimeMs)
{
    endGame(result, cause, consumedTimeMs, true);
}

void CsaGameCoordinator::endGame(CsaClient::GameResult result, CsaClient::GameEndCause cause, int consumedTimeMs,
                                 bool endedByServer)
{
    m_verdict->clear();
    if (m_phase != Phase::Playing) return;
    m_series->setLastEndedByServer(endedByServer);
    const bool isBlackSide = m_progress.isBlackSide;
    const bool blackToMove = m_progress.sideToMove() == Turn::Black;
    qCDebug(lcNetwork).noquote() << "endGame:"
                                 << "result=" << static_cast<int>(result)
                                 << "cause=" << static_cast<int>(cause)
                                 << "consumedTimeMs=" << consumedTimeMs
                                 << "isBlackSide=" << isBlackSide;

    int actualConsumedTimeMs = consumedTimeMs;
    if (consumedTimeMs == 0) {
        if (cause == CsaClient::GameEndCause::Resign
            && result == CsaClient::GameResult::Lose && m_progress.resignConsumedMs > 0) {
            actualConsumedTimeMs = m_progress.resignConsumedMs;
        } else if (cause == CsaClient::GameEndCause::Resign && result == CsaClient::GameResult::Win) {
            actualConsumedTimeMs = static_cast<int>(elapsedThisTurn(isBlackSide ? Turn::White : Turn::Black));
        }
    }

    qCInfo(lcNetwork) << "Game ended:" << result << cause;
    m_phase = Phase::Ended;

    const MatchGameEndInfo endInfo = m_progress.endInfo(result, cause);
    if (m_driver.beginFinish()) {
        m_driver.appendEndingRecord(m_progress.endRecord(result, cause, blackToMove, actualConsumedTimeMs));
        m_engine.finishMatch(endInfo, isBlackSide ? Turn::Black : Turn::White, /*releaseSeat=*/true);
        m_series->finishGame();
        m_lastGameEnd.start();
        m_driver.completeFinish(/*autoSave=*/endInfo.cause != MatchCause::BreakOff, /*releaseActivity=*/false);
    }

    publishGameState();
    handleGameCountAfterEnd();
    emit gameEnded(result, cause, actualConsumedTimeMs);
}

void CsaGameCoordinator::handleGameCountAfterEnd()
{
    if (!moreGamesWanted()) {
        m_password.clear();
        emit logMessage(tr("予定の対局数（%1局）を終えたのでログアウトします").arg(m_series->completedGames()));
        m_client->disconnectFromServer();
        return;
    }
    const int completed = m_series->completedGames();
    const QString progress = m_series->gameLimit() > 0 ? tr("%1/%2局").arg(completed).arg(m_series->gameLimit())
                                                       : tr("%1局目まで終了").arg(completed);
    if (m_client->isConnected()) {
        emit logMessage(tr("次の対局条件を待ちます（%1）").arg(progress));
    }
}

void CsaGameCoordinator::reconnectForNextGame()
{
    if (m_phase != Phase::Ended || !moreGamesWanted()) return;
    if (m_client->connectionState() != CsaClient::ConnectionState::Disconnected) return;
    emit logMessage(tr("次の対局のために再接続します（%1局目まで終了）").arg(m_series->completedGames()));
    connectForGame();
}

qint64 CsaGameCoordinator::elapsedThisTurn(Turn side) const
{
    return side == m_progress.sideToMove() && m_turnTimer.isValid() ? m_turnTimer.elapsed() : 0;
}

void CsaGameCoordinator::onGameInterrupted()
{
    emit logMessage(tr("対局が中断されました"));
}

void CsaGameCoordinator::onRawMessageReceived(const QString& message)
{
    emit csaCommLogAppended(QStringLiteral("▶ ") + message);
}

void CsaGameCoordinator::onRawMessageSent(const QString& message)
{
    emit csaCommLogAppended(QStringLiteral("◀ ") + message);
}

void CsaGameCoordinator::onEngineResigned(Turn /*side*/)
{
    if (m_phase == Phase::Playing) {
        emit logMessage(tr("エンジンが投了を選択しました"));
        performResign();
    }
}

void CsaGameCoordinator::onEngineDeclaredWin(Turn /*side*/)
{
    if (m_phase == Phase::Playing) {
        emit logMessage(tr("エンジンが入玉宣言を選択しました"));
        declareWin();
    }
}

void CsaGameCoordinator::onEngineInitialized()
{
    emit logMessage(tr("エンジン %1 を起動しました").arg(BuiltinEngines::displayName(m_options.engineName)));
    agreeToSummary();
}

void CsaGameCoordinator::onEngineError(const QString& message)
{
    m_engine.release();
    emit logMessage(message, true);
    failGame(message);
}

void CsaGameCoordinator::failGame(const QString& message)
{
    m_password.clear();
    const bool inGame = (m_phase == Phase::Playing);
    if (!inGame) setPhase(Phase::Failed);
    m_client->disconnectFromServer();
    if (inGame) {
        endGame(CsaClient::GameResult::Chudan, CsaClient::GameEndCause::Chudan, 0, false);
    }
    emit errorOccurred(message);
}

void CsaGameCoordinator::cleanup()
{
    m_consecutiveRejects = 0;
    m_verdict->clear();
    m_agreeDelay->stop();
    m_engine.release();
    m_client->disconnectFromServer();
    m_driver.reset();
    m_initialRecord = {};
    m_password.clear();
    SecureMemory::wipe(m_options.password);
}
