/// @file matchcoordinator.cpp
/// @brief ローカル対局の司令塔: 開始・一手の確定・エンジンへの思考の依頼・時計の通知

#include "matchcoordinator.h"

#include <QRandomGenerator>

#include "appactivitystate.h"
#include "engineslots.h"
#include "enginevsenginestrategy.h"
#include "gameboard.h"
#include "humanvsenginestrategy.h"
#include "humanvshumanstrategy.h"
#include "josekimovepicker.h"
#include "kifudocument.h"
#include "kifupresentation.h"
#include "logcategories.h"
#include "matchengineseat.h"
#include "matchrecordsink.h"
#include "nyugyokujudgement.h"
#include "sennichitedetector.h"
#include "shogiboard.h"
#include "shogiclock.h"
#include "usimatchhandler.h"
#include "usiposition.h"

namespace {
/// 定跡手を指すまで待つ時間（定跡手でもエンジンが指したと分かるように、最低これだけ置く）
constexpr int kBookMoveDelayMs = 1000;
} // namespace

// ============================================================
// 初期化
// ============================================================

MatchCoordinator::MatchCoordinator(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_driver({deps.gameBoard, deps.clock, deps.activity, this})
    , m_engines(deps.engines)
    , m_clockTime(deps.clock)
    , m_document(deps.document)
{
    Q_ASSERT(deps.gameBoard && deps.clock && deps.activity && deps.engines);
    connect(deps.clock, &ShogiClock::playerTimeOut, this, &MatchCoordinator::handlePlayerTimeOut);
}

MatchCoordinator::~MatchCoordinator() = default;

// ============================================================
// 開始
// ============================================================

void MatchCoordinator::start(const StartOptions& opt)
{
    discardInterruptedGame();

    // 開始局面は SFEN で受け取る（対局開始の条件を作る GameStartOptionsBuilder::canonicalizeSfen が整える）
    StartOptions resolved = opt;
    resolved.recordLine = resolved.recordLine.upTo(resolved.recordLine.currentPly);

    clearGameEnd();
    m_session.begin(resolved);

    const TimeControl rules = resolved.time.rules.normalized();
    qCDebug(lcGame).noquote()
        << "applyTimeSettings: limited=" << !rules.isUnlimited()
        << " P1{mainMs=" << rules.black.mainMs << " byoMs=" << rules.black.byoyomiMs << " incMs=" << rules.black.incrementMs << "}"
        << " P2{mainMs=" << rules.white.mainMs << " byoMs=" << rules.white.byoyomiMs << " incMs=" << rules.white.incrementMs << "}";

    LiveMatchDriver::StartParams params;
    params.activity = AppActivityState::Activity::DuringGame;
    params.clockMode = LiveMatchDriver::ClockMode::Authoritative;
    params.initialRecord = resolved.recordLine;
    params.timeControl = rules;
    params.loseOnTimeout = resolved.time.loseOnTimeout;
    params.startClockImmediately = false;
    params.resetBoardWithNewGame = true;
    m_driver.beginMatch(params);

    m_playing = false;
    m_waitingForEngines = false;
    createStrategy(resolved);
}

void MatchCoordinator::beginPlay()
{
    m_playing = true;
    if (!m_waitingForEngines && m_driver.clock()) m_driver.clock()->startClock();
    if (m_strategy) m_strategy->startInitialMoveIfNeeded();
}

void MatchCoordinator::setWaitingForEngines(bool waiting)
{
    m_waitingForEngines = waiting;
    if (waiting) m_driver.stopClock();
    else if (m_playing && !isGameOver() && m_driver.clock()) m_driver.clock()->startClock();
}

Turn MatchCoordinator::sideToMove() const
{
    return m_driver.sideToMove();
}

void MatchCoordinator::createStrategy(const StartOptions& opt)
{
    m_strategy.reset();
    const MatchPlayers& players = opt.players;
    if (players.engineVsEngine()) {
        m_strategy = std::make_unique<EngineVsEngineStrategy>(
            strategyHost(), EngineVsEngineStrategy::Engines{opt.engine(Turn::Black).path, players.engineName(Turn::Black),
                                                            opt.engine(Turn::White).path, players.engineName(Turn::White)});
    } else if (players.hasEngine()) {
        const Turn side = players.isEngine(Turn::Black) ? Turn::Black : Turn::White;
        m_strategy = std::make_unique<HumanVsEngineStrategy>(strategyHost(), side, opt.engine(side).path,
                                                             players.engineName(side));
    } else {
        m_strategy = std::make_unique<HumanVsHumanStrategy>(strategyHost());
    }
    // エンジンの投了・宣言勝ちと、起動の失敗・異常終了を受ける
    for (const Turn side : {Turn::Black, Turn::White}) {
        MatchEngineSeat* seat = m_strategy->engineSeat(side);
        if (!seat) continue;
        connect(seat, &MatchEngineSeat::resigned, this, &MatchCoordinator::handleEngineResign);
        connect(seat, &MatchEngineSeat::declaredWin, this, &MatchCoordinator::handleEngineWin);
        connect(seat, &MatchEngineSeat::errorOccurred, this, &MatchCoordinator::handleEngineError);
    }
    m_strategy->start();
}

MatchEngineSeat* MatchCoordinator::engineSeatFor(Turn side) const
{
    return m_strategy ? m_strategy->engineSeat(side) : nullptr;
}

bool MatchCoordinator::usesHandicapNames() const
{
    return m_document && m_document->usesHandicapNames();
}

bool MatchCoordinator::isHumanSide(Turn side) const
{
    return m_session.started() && players().isHuman(side);
}

// ============================================================
// 着手
// ============================================================

bool MatchCoordinator::canAcceptMove() const
{
    return !isGameOver() && m_driver.canAppendRecord();
}

bool MatchCoordinator::playHumanMove(const UsiMove& move)
{
    if (!m_strategy || !canAcceptMove() || !isHumanSide(sideToMove())) return false;
    const std::optional<RecordEntry> played = m_driver.gameBoard()->applyMove(move, lastMoveDestination());
    if (!played) {
        qCDebug(lcGame) << "human move rejected:" << move.toString();
        return false;
    }
    m_strategy->onHumanMove(*played);
    return true;
}

bool MatchCoordinator::completeHumanMove(const RecordEntry& played)
{
    return completeMove(played, std::nullopt);
}

bool MatchCoordinator::applyEngineMove(const UsiMatchMove& move)
{
    if (!canAcceptMove()) return false;
    const std::optional<RecordEntry> played = m_driver.gameBoard()->applyMove(move.move, lastMoveDestination());
    if (!played) {
        handleEngineIllegalMove(move.side);
        return false;
    }
    return completeMove(*played, move.score, move.elapsedMs);
}

bool MatchCoordinator::completeMove(RecordEntry played, std::optional<UsiScore> engineScore,
                                    std::optional<qint64> measuredElapsedMs)
{
    if (isGameOver()) return false;
    const Turn mover = played.mover;
    if (!m_driver.commitLocalMove(std::move(played), measuredElapsedMs)) return false;

    if (engineScore) emit engineMovePlayed(mover, currentPly(), *engineScore);
    m_driver.notifyPiecePlaced(mover, currentPly());

    if (checkAndHandleSennichite()) return false;
    if (m_session.maxMoves() > 0 && currentPly() >= m_session.maxMoves()) {
        handleMaxMoves();
        return false;
    }
    return !isGameOver();
}

void MatchCoordinator::requestEngineMove(Turn side)
{
    MatchEngineSeat* seat = engineSeatFor(side);
    if (!seat || !seat->engine()) return;
    const std::optional<UsiPosition> position = m_driver.usiPosition();
    if (!position) {
        handleEngineError(tr("エンジンに送る局面を作れません"));
        return;
    }
    // 定跡を使う対局者なら、条件に合う定跡手をエンジンに探索させずに指す
    const StartOptions& opt = m_session.options();
    const JosekiPlayOptions& joseki = opt.engine(side).joseki;
    if (joseki.enabled) {
        const QString sfen = m_driver.record().lastSfen();
        if (const std::optional<JosekiPick> pick =
                JosekiMovePicker::pick(opt.josekiBook, sfen, joseki, *QRandomGenerator::global())) {
            if (const std::optional<UsiMove> move = UsiMove::parse(pick->move.move)) {
                seat->requestBookMove(*position, *move, kBookMoveDelayMs, bookMoveLabel(sfen, *pick));
                return;
            }
        }
    }
    seat->requestMove(*position);
}

QString MatchCoordinator::bookMoveLabel(const QString& sfen, const JosekiPick& pick)
{
    return KifuPresentation::bookMove(KifuPresentation::move(sfen, pick.move.move, KifuPresentation::options()),
                                      pick.ratioPercent);
}

void MatchCoordinator::forceImmediateMove()
{
    if (isGameOver()) return;
    // 人間の手番に「すぐ指させる」を押しても先読みは止めない
    if (MatchEngineSeat* seat = engineSeatFor(sideToMove())) seat->moveNow();
}

// ============================================================
// 終局の原因ごとの処理
// ============================================================

void MatchCoordinator::handleResign()
{
    if (isGameOver()) return;
    endGame({Cause::Resignation, sideToMove()}, Notice::Announce);
}

void MatchCoordinator::handleEngineResign(Turn side)
{
    if (isGameOver()) return;
    endGame({Cause::Resignation, side}, Notice::Announce);
}

void MatchCoordinator::handleEngineIllegalMove(Turn side)
{
    if (isGameOver()) return;
    endGame({Cause::IllegalMove, side}, Notice::Announce);
}

void MatchCoordinator::handlePlayerTimeOut(Turn player)
{
    if (isGameOver()) return;
    endGame({Cause::Timeout, player}, Notice::Announce);
}

void MatchCoordinator::handleEngineWin(Turn side)
{
    if (isGameOver()) return;
    const NyugyokuJudgement::Result result = declareNyugyoku(side);
    if (isGameOver()) emit gameOverMessage(NyugyokuJudgement::resultTitle(), result.message);
}

NyugyokuJudgement::Result MatchCoordinator::declareNyugyoku(Turn declarer)
{
    const NyugyokuJudgement::Result result = NyugyokuJudgement::judgeDeclaration(
        m_driver.gameBoard()->board()->position(), declarer == Turn::Black, options().jishogiRule, usesHandicapNames());
    handleNyugyokuDeclaration(declarer, result.success, result.isDraw);
    return result;
}

void MatchCoordinator::handleNyugyokuDeclaration(Turn declarer, bool success, bool isDraw)
{
    if (isGameOver()) return;
    qCInfo(lcGame) << "handleNyugyokuDeclaration(): declarer=" << declarer
                   << " success=" << success << " isDraw=" << isDraw;
    if (isDraw) {
        endGame({Cause::Jishogi, declarer}, Notice::Declaration);
    } else if (success) {
        endGame({Cause::NyugyokuWin, opponent(declarer)}, Notice::Declaration);
    } else {
        endGame({Cause::IllegalMove, declarer}, Notice::Declaration);
    }
}

void MatchCoordinator::handleBreakOff()
{
    if (isGameOver()) return;
    captureInterruptedGame();
    // 時計の精算時に時間切れが確定した場合、中断に上書きしない。
    if (isGameOver()) return;
    endGame({Cause::BreakOff, sideToMove()}, Notice::Interrupt);
}

void MatchCoordinator::handleMaxMoves()
{
    if (isGameOver()) return;
    qCInfo(lcGame) << "handleMaxMoves(): max moves reached";
    endGame({Cause::MaxMoves, Turn::Black}, Notice::Announce);
}

bool MatchCoordinator::checkAndHandleSennichite()
{
    if (isGameOver() || currentPly() < 3) return false;
    switch (SennichiteDetector::check(m_driver.record().sfens())) {
    case SennichiteDetector::Result::None:
        return false;
    case SennichiteDetector::Result::Draw:
        qCInfo(lcGame) << "draw by repetition";
        endGame({Cause::Sennichite, Turn::Black}, Notice::Announce);
        return true;
    case SennichiteDetector::Result::ContinuousCheckByBlack:
        endGame({Cause::OuteSennichite, Turn::Black}, Notice::Announce);
        return true;
    case SennichiteDetector::Result::ContinuousCheckByWhite:
        endGame({Cause::OuteSennichite, Turn::White}, Notice::Announce);
        return true;
    }
    return false;
}

void MatchCoordinator::handleEngineError(const QString& message)
{
    if (isGameOver() || !m_strategy) return;
    qCWarning(lcGame).noquote() << "[USI-ERROR]" << message;
    for (const Turn side : {Turn::Black, Turn::White}) {
        if (MatchEngineSeat* seat = engineSeatFor(side)) seat->cancelThinking();
    }
    if (!players().hasEngine()) return;
    handleBreakOff();
    emit gameOverMessage(tr("対局中断"), tr("エンジンエラー: %1").arg(message));
}

// ============================================================
// 終局の記録
// ============================================================

void MatchCoordinator::clearGameEnd()
{
    m_session.clearEnd();
}

void MatchCoordinator::endGame(const GameEndInfo& info, Notice notice)
{
    if (!m_session.finish(info)) {
        qCDebug(lcGame) << "endGame() ignored: already over";
        return;
    }
    m_playing = false;
    m_waitingForEngines = false;

    LiveMatchDriver::EndingParams ending;
    ending.info = info;
    ending.sideToMove = sideToMove();
    ending.autoSave = (info.cause != Cause::BreakOff);
    ending.markClockGameOver = true;
    ending.commitClockForEnding = true;
    ending.requireCanAppendForEnding = true;
    ending.releaseActivity = true;
    ending.beforeAppendEnding = [this, &info]() {
        for (const Turn side : {Turn::Black, Turn::White}) {
            if (MatchEngineSeat* seat = engineSeatFor(side)) seat->finishMatch(info, side);
        }
    };
    m_driver.finishMatch(ending);
    emit gameEnded(info);

    switch (notice) {
    case Notice::Announce:
        emit gameOverMessage(tr("対局終了"), resultMessage(info));
        [[fallthrough]];
    case Notice::Declaration:
        emit gameEndProcessed(info);
        break;
    case Notice::Interrupt:
        if (m_interruptedGame) emit gameInterrupted();
        break;
    }
}

QString MatchCoordinator::resultMessage(const GameEndInfo& info) const
{
    const QString blackJP = usesHandicapNames() ? tr("下手") : tr("先手");
    const QString whiteJP = usesHandicapNames() ? tr("上手") : tr("後手");
    const QString loserJP = (info.loser == Turn::Black) ? blackJP : whiteJP;
    const QString winnerJP = (info.loser == Turn::Black) ? whiteJP : blackJP;

    switch (info.cause) {
    case Cause::Resignation:
        return tr("%1の投了。%2の勝ちです。").arg(loserJP, winnerJP);
    case Cause::Timeout:
        return tr("%1の時間切れ。%2の勝ちです。").arg(loserJP, winnerJP);
    case Cause::MaxMoves:
        return tr("最大手数に達しました。持将棋です。");
    case Cause::IllegalMove:
        return tr("%1の反則負け。%2の勝ちです。").arg(loserJP, winnerJP);
    case Cause::Sennichite:
        return tr("千日手が成立しました。");
    case Cause::OuteSennichite:
        return tr("%1の連続王手の千日手。%2の勝ちです。").arg(loserJP, winnerJP);
    case Cause::Jishogi:
    case Cause::NyugyokuWin:
    case Cause::BreakOff:
    case Cause::Checkmate:
    case Cause::AgreedDraw:
        break;
    }
    return tr("対局が終了しました。");
}

// ============================================================
// 待った
// ============================================================

bool MatchCoordinator::undoTwoPlies()
{
    if (isGameOver() || !isHumanSide(sideToMove())) return false;
    if (!m_driver.undoPlies(2)) return false;

    // 戻す前の局面で始めた先読みは当たらない
    for (const Turn side : {Turn::Black, Turn::White}) {
        if (MatchEngineSeat* seat = engineSeatFor(side)) seat->forgetPonder();
    }
    emit movesUndone(currentPly());
    return true;
}

// ============================================================
// 中断・再開
// ============================================================

void MatchCoordinator::captureInterruptedGame()
{
    if (!m_session.started() || m_driver.record().isEmpty()) return;

    auto state = std::make_unique<InterruptedGameState>();
    // 時計を止めて精算する（この間に時間切れになれば、中断ではなく時間切れで終局する）
    state->clock = m_driver.clock()->pauseAndSnapshot();
    if (isGameOver()) return;
    state->options = m_session.options();
    state->record = m_driver.record();
    m_interruptedGame = std::move(state);
}

void MatchCoordinator::attachInterruptedRecord(int terminalNodeId)
{
    if (!m_interruptedGame) return;
    m_interruptedGame->terminalNodeId = terminalNodeId;
    emit resumeAvailabilityChanged();
}

void MatchCoordinator::discardInterruptedGame()
{
    if (!m_interruptedGame) return;
    const bool couldResume = canResumeInterruptedGame();
    m_interruptedGame.reset();
    if (couldResume) emit resumeAvailabilityChanged();
}

bool MatchCoordinator::resumeInterruptedGame()
{
    if (!m_interruptedGame || !m_driver.gameBoard()->board()) return false;
    const auto state = std::move(m_interruptedGame);
    emit resumeAvailabilityChanged();

    clearGameEnd();
    m_session.begin(state->options);

    LiveMatchDriver::StartParams params;
    params.activity = AppActivityState::Activity::DuringGame;
    params.clockMode = LiveMatchDriver::ClockMode::Authoritative;
    params.initialRecord = state->record;
    params.resetBoardWithNewGame = false;
    params.restoreClock = state->clock;
    m_driver.beginMatch(params);

    m_playing = false;
    m_waitingForEngines = false;
    createStrategy(state->options);
    return true;
}
