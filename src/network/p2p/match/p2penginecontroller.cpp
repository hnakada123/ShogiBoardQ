/// @file p2penginecontroller.cpp
/// @brief P2P対局の単一エンジン席（枠 E1）の起動・持ち時間算出・応答制御コントローラの実装

#include "p2penginecontroller.h"

#include "matchending.h"
#include "usigotime.h"

#include <utility>

P2pEngineController::P2pEngineController(EngineSlots* engines, Hooks hooks, QObject* parent)
    : QObject(parent)
    , m_engine(engines, this)
    , m_hooks(std::move(hooks))
{
    connect(&m_engine, &NetworkEnginePlayer::initialized, this, &P2pEngineController::onEngineInitialized);
    connect(&m_engine, &NetworkEnginePlayer::errorOccurred, this, &P2pEngineController::onEngineError);
    connect(&m_engine, &NetworkEnginePlayer::moveReady, this, &P2pEngineController::onEngineMoveReady);
    connect(&m_engine, &NetworkEnginePlayer::resigned, this, &P2pEngineController::onEngineResigned);
    connect(&m_engine, &NetworkEnginePlayer::declaredWin, this, &P2pEngineController::onEngineDeclaredWin);
}

P2pEngineController::~P2pEngineController() = default;

void P2pEngineController::resetForNegotiation()
{
    m_launched = false;
}

void P2pEngineController::resetForMatch()
{
    m_engine.resetMoveTracking();
    m_heldAnswer.reset();
}

void P2pEngineController::launch(bool isEngine, const QString& engineName, const QString& enginePath)
{
    // エンジンは、相手の HELLO を受け入れてから（名乗った ID・ブロック・友だちの照合の後）起動し、利用者が条件を
    // 確かめている間に初期化を済ませる（readyok まで開始署名を送らない。起動の失敗は戻った後に届く）。接続を開いた
    // だけの相手に、エンジンを起動させない（監査 2026-11-21 S9）
    if (!isEngine || m_launched) return;
    m_launched = true;
    NetworkEnginePlayer::LaunchConfig config;
    config.enginePath = enginePath;
    config.engineName = engineName;
    config.role = QStringLiteral("P2P");
    config.timingSnapshot = [this](Turn side, bool pondering) { return currentTimingSnapshot(side, pondering); };
    emit engineStarting();
    m_engine.start(config);
}

MatchSearchTiming P2pEngineController::currentTimingSnapshot(Turn side, bool pondering) const
{
    return timingSnapshot(m_hooks.match ? m_hooks.match() : nullptr, side, pondering);
}

MatchSearchTiming P2pEngineController::timingSnapshot(const P2p::Match* match, Turn side, bool pondering)
{
    if (!match) return MatchSearchTiming::fromInput(UsiGoTimeInput{});
    const P2p::TimeControlTerms terms = match->terms();
    // 残り時間は、双方が署名した最新の状態のもの。自分の手を送って承認を待つ間は、その手の消費を引いた残り
    const P2p::GameState* pending = match->pendingState();
    const P2p::GameState& state = pending ? *pending : match->lastState();
    const Turn mine = P2p::turnOf(match->iAmBlack());
    // 自分の今の手番の経過時間は、まだ残りから引いていない（先読みを始めるのは、指し手を送る直前。その手の消費を
    // 引いた残りが、次の自分の手番の持ち時間になる）。相手の手番の経過時間は、相手の申告が届くまで分からない
    const qint64 unsettled = !pending && match->isMyTurn() ? match->myTurnSpentMs() : 0;
    const auto remainingOf = [&state](Turn player) { return static_cast<qint64>(state.mainMs(player)); };
    const auto clockSide = [&](Turn player) {
        return UsiClockSide{remainingOf(player), false, player == mine ? unsettled : 0};
    };
    UsiGoTimeInput input = UsiGoTimeCalculator::fromClock(P2p::GameRules::timeControl(terms), side, pondering,
                                                          clockSide(Turn::Black), clockSide(Turn::White));
    // 基本の持ち時間を使い切った後は、秒読みの残りだけを使える
    const qint64 byoyomi = static_cast<qint64>(terms.byoyomiMs);
    if (!pondering && side == mine && byoyomi > 0) {
        input.moverByoyomiMs = qMax<qint64>(0, byoyomi - qMax<qint64>(0, unsettled - remainingOf(mine)));
    }
    return MatchSearchTiming::fromInput(input);
}

bool P2pEngineController::isEngineMoveExpected() const
{
    return m_hooks.isPlayingWithEngine && m_hooks.isPlayingWithEngine()
        && m_hooks.isMyMoveExpected && m_hooks.isMyMoveExpected();
}

void P2pEngineController::requestMove()
{
    if (!m_engine.isReady() || !isEngineMoveExpected()) return;
    const P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    if (!match || !m_hooks.usiPosition) return;
    const std::optional<UsiPosition> position = m_hooks.usiPosition();
    if (!position || position->isEmpty()) return;
    m_engine.requestMoveForPly(static_cast<qint64>(match->lastState().ply), *position);
}

void P2pEngineController::moveNow()
{
    if (isEngineMoveExpected()) m_engine.moveNow();
}

void P2pEngineController::cancelThinking()
{
    m_engine.cancelThinking();
    m_heldAnswer.reset();
}

void P2pEngineController::finishMatch(const P2p::FinalResult* result)
{
    m_heldAnswer.reset();
    const P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    const MatchGameEndInfo info =
        result ? P2p::GameRules::endInfo(*result) : MatchGameEndInfo{MatchCause::BreakOff, Turn::Black};
    m_engine.finishMatch(info, P2p::turnOf(!match || match->iAmBlack()), /*releaseSeat=*/true);
}

void P2pEngineController::release()
{
    m_heldAnswer.reset();
    m_engine.release();
}

void P2pEngineController::onEngineInitialized()
{
    // 条件確認画面の「開始」を押せるようにする
    if (m_hooks.isNegotiating && m_hooks.isNegotiating()) {
        emit negotiationChanged();
    }
}

void P2pEngineController::onEngineError(const QString& message)
{
    release();
    if (m_hooks.isNegotiating && m_hooks.isNegotiating() && m_hooks.hasNegotiation && m_hooks.hasNegotiation()) {
        // エンジンが指せないので、対局を始めない
        if (m_hooks.cancelNegotiation) m_hooks.cancelNegotiation();
        emit engineNotice(NoticeKind::StartFailed, message);
        return;
    }
    P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    if (!(m_hooks.isPlaying && m_hooks.isPlaying()) || !match
        || (m_hooks.isRecordFinished && m_hooks.isRecordFinished())) {
        return;
    }
    // 持ち時間の間に指し手が返らなかったときは、対局の状態機械が時間切れとして相手に知らせる
    if (m_hooks.isMyMoveExpected && m_hooks.isMyMoveExpected() && match->hasMyTurnRunOutOfTime()) {
        emit engineNotice(NoticeKind::TurnTimedOut, QString());
        return;
    }
    // エンジンが指せなくなったら、対局を中断する（結果未確定。通信対局と同じ）
    match->abort(P2p::ErrorCode::Cancelled);
    if (m_hooks.flushMatch) m_hooks.flushMatch();
    emit engineNotice(NoticeKind::StoppedInGame, message);
}

void P2pEngineController::onEngineMoveReady(const UsiMatchMove& result)
{
    P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    if (!match || !isEngineMoveExpected()) return;
    const Turn side = P2p::turnOf(match->iAmBlack());
    const int ply = static_cast<int>(match->lastState().ply) + 1;
    const P2p::Match::MoveError error =
        result.move.isValid() ? match->playMove(result.move) : P2p::Match::MoveError::Illegal;
    if (error == P2p::Match::MoveError::Illegal) {
        // 指せない手は相手に送らない（相手は不正な手として対局を止める）。反則は負けなので、投了にする
        settleTurn({TurnAnswer::Kind::IllegalMove, match->lastState().ply, result.move.toString()});
        return;
    }
    if (error == P2p::Match::MoveError::None) {
        if (m_hooks.onMoveSent) m_hooks.onMoveSent(/*notifySound=*/false);
        emit engineMovePlayed(side, ply, result.score);
    }
    // 時間切れ（TimeUp）は、対局の状態機械が相手に知らせる
    if (m_hooks.flushMatch) m_hooks.flushMatch();
    emit statusChanged();
}

void P2pEngineController::onEngineResigned(Turn /*side*/)
{
    const P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    if (match) settleTurn({TurnAnswer::Kind::Resign, match->lastState().ply, {}});
}

void P2pEngineController::onEngineDeclaredWin(Turn /*side*/)
{
    const P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    if (match) settleTurn({TurnAnswer::Kind::DeclareWin, match->lastState().ply, {}});
}

void P2pEngineController::settleTurn(const TurnAnswer& answer)
{
    P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    if (!match || !isEngineMoveExpected() || match->lastState().ply != answer.ply) return;
    // 回線が切れている間は、手は作れる（つなぎ直すと届く）が、投了・申し出は受け付けられない。エンジンは同じ手番で
    // 2度は答えないので、捨てずに持っておき、つなぎ直したときに送る（知らせも、送ったときに出す）
    if (match->phase() == P2p::Match::Phase::Reconnecting) {
        m_heldAnswer = answer;
        return;
    }
    std::optional<NoticeKind> notice;
    switch (answer.kind) {
    case TurnAnswer::Kind::Resign:
        if (!match->resign()) return;
        break;
    case TurnAnswer::Kind::IllegalMove:
        if (!match->resign()) return;
        notice = NoticeKind::IllegalMove;
        break;
    case TurnAnswer::Kind::DeclareWin:
        // P2P対局は入玉宣言を扱わない（実装仕様 1.1節。双方の合意による引き分けはできる）
        // 申し出たことは知らせに書くので、申し出の知らせ（offerPending）は重ねて出さない
        if (match->offer(P2p::Cause::AgreedDraw) == P2p::Match::OfferResult::Unavailable) return;
        notice = NoticeKind::DeclaredWin;
        break;
    }
    if (m_hooks.flushMatch) m_hooks.flushMatch();
    emit statusChanged();
    if (notice) emit engineNotice(*notice, answer.detail);
}

void P2pEngineController::onMatchResumed()
{
    const std::optional<TurnAnswer> held = std::exchange(m_heldAnswer, std::nullopt);
    const P2p::Match* match = m_hooks.match ? m_hooks.match() : nullptr;
    // 切れている間に持ち時間を使い切っていたら、時間切れは対局の状態機械が双方で同じ結果にする。投了を重ねて送ると、
    // 相手の時間切れの主張と行き違い、双方の結果が食い違う
    if (!held || !match || match->hasMyTurnRunOutOfTime()) return;
    settleTurn(*held);
}
