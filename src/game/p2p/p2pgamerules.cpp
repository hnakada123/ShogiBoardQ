/// @file p2pgamerules.cpp
/// @brief P2P対局の将棋の規則の実装

#include "p2pgamerules.h"

#include <QStringList>

#include "enginemovevalidator.h"
#include "matchending.h"
#include "sennichitedetector.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "timecontrol.h"

namespace P2p {

namespace GameRules {

namespace {

std::optional<Position> positionOf(const GameState& state)
{
    return Position::fromSfen(QString::fromLatin1(state.sfen));
}

void setError(QString* error, const QString& text)
{
    if (error) *error = text;
}

} // namespace

QByteArray sfenFor(const Position& position, quint32 ply)
{
    return position.toSfen(sideToMove(ply), static_cast<int>(ply) + 1).toLatin1();
}

GameState initialState(const QByteArray& gameId, const TimeControlTerms& terms)
{
    GameState s;
    s.gameId = gameId;
    s.ply = 0;
    s.previousStateHash = zeroHash();
    s.sfen = Rules::initialSfen();
    s.spentMs = 0;
    s.blackMainMs = terms.mainMs;
    s.whiteMainMs = terms.mainMs;
    return s;
}

bool canMoveWithin(quint64 remainingMainMs, quint64 byoyomiMs, quint64 spentMs)
{
    // 境界と同値なら時間切れ（R と B は上限があるので足しても桁あふれしない）
    return spentMs < remainingMainMs + byoyomiMs;
}

std::optional<GameState> nextState(const GameState& previous, const UsiMove& move, quint64 spentMs,
                                   const TimeControlTerms& terms, QString* error)
{
    if (previous.ply >= kMaxPly) {
        setError(error, QStringLiteral("ply limit reached"));
        return std::nullopt;
    }
    std::optional<Position> position = positionOf(previous);
    if (!position || position->sideToMove() != sideToMove(previous.ply)) {
        setError(error, QStringLiteral("previous state has no valid position"));
        return std::nullopt;
    }
    const Turn mover = sideToMove(previous.ply);
    const quint64 remaining = previous.mainMs(mover);
    if (!canMoveWithin(remaining, terms.byoyomiMs, spentMs)) {
        setError(error, QStringLiteral("time is up"));
        return std::nullopt;
    }
    if (!move.isValid() || !EngineMoveValidator::applyIfLegal(*position, move)) {
        setError(error, QStringLiteral("illegal move"));
        return std::nullopt;
    }
    GameState next;
    next.gameId = previous.gameId;
    next.ply = previous.ply + 1;
    next.previousStateHash = previous.hash();
    next.moveUsi = move.toString().toLatin1();
    next.sfen = sfenFor(*position, next.ply);
    next.spentMs = spentMs;
    next.blackMainMs = previous.blackMainMs;
    next.whiteMainMs = previous.whiteMainMs;
    const quint64 left = remaining > spentMs ? remaining - spentMs : 0;
    next.mainMs(mover) = left;
    return next;
}

StateCheck checkNext(const GameState& previous, const QByteArray& previousHash, const Position& previousPosition,
                     const GameState& next, const TimeControlTerms& terms, Position* nextPositionOut)
{
    if (next.gameId != previous.gameId) return StateCheck::WrongGame;
    if (next.ply != previous.ply + 1) return StateCheck::WrongPly;
    if (next.previousStateHash != previousHash) return StateCheck::WrongPrevious;
    const std::optional<UsiMove> move = UsiMove::parse(QString::fromLatin1(next.moveUsi));
    // 読めた手を書き直して元の文字列と一致すること（前後の空白・小文字の駒打ちを通さない）
    if (!move || move->toString().toLatin1() != next.moveUsi) return StateCheck::IllegalMove;
    const Turn mover = sideToMove(previous.ply);
    const quint64 remaining = previous.mainMs(mover);
    if (!canMoveWithin(remaining, terms.byoyomiMs, next.spentMs)) return StateCheck::ClockMismatch;
    if (previous.ply >= kMaxPly || previousPosition.sideToMove() != mover || !move->isValid()) {
        return StateCheck::IllegalMove;
    }
    Position applied = previousPosition;
    if (!EngineMoveValidator::applyIfLegal(applied, *move)) return StateCheck::IllegalMove;
    if (sfenFor(applied, next.ply) != next.sfen) return StateCheck::SfenMismatch;
    const quint64 expectedLeft = remaining > next.spentMs ? remaining - next.spentMs : 0;
    const quint64 expectedBlack = (mover == Turn::Black) ? expectedLeft : previous.blackMainMs;
    const quint64 expectedWhite = (mover == Turn::White) ? expectedLeft : previous.whiteMainMs;
    if (expectedBlack != next.blackMainMs || expectedWhite != next.whiteMainMs) {
        return StateCheck::ClockMismatch;
    }
    if (nextPositionOut) *nextPositionOut = std::move(applied);
    return StateCheck::Ok;
}

StateCheck checkNext(const GameState& previous, const GameState& next, const TimeControlTerms& terms)
{
    if (next.gameId != previous.gameId) return StateCheck::WrongGame;
    if (next.ply != previous.ply + 1) return StateCheck::WrongPly;
    const QByteArray prevHash = previous.hash();
    if (next.previousStateHash != prevHash) return StateCheck::WrongPrevious;
    const std::optional<Position> prevPos = positionOf(previous);
    if (!prevPos) return StateCheck::IllegalMove;
    return checkNext(previous, prevHash, *prevPos, next, terms);
}

std::optional<Terminal> TerminalJudge::append(const GameState& state)
{
    const std::optional<Position> position = positionOf(state);
    if (!position) {
        const QString key = SfenUtils::normalizeSfenKey(QString::fromLatin1(state.sfen));
        m_history.append({key, Turn::Black, false, false});
        ++m_occurrences[key];
        return std::nullopt;
    }
    return append(state, *position);
}

std::optional<Terminal> TerminalJudge::append(const GameState& state, const Position& position)
{
    const QString key = position.positionKey();
    const int occurrences = ++m_occurrences[key];

    // 合法手のない手番側の負け（王手がかかっていなくても詰みとして扱う）
    const EngineMoveValidator::Context ctx = EngineMoveValidator::load(position);
    const bool inCheck = EngineMoveValidator::checkCount(ctx) > 0;
    m_history.append({key, position.sideToMove(), inCheck, true});

    if (state.ply > 0 && !EngineMoveValidator::hasLegalMove(ctx)) {
        return Terminal{winnerOutcome(opponent(position.sideToMove())), Cause::Checkmate};
    }

    const SennichiteDetector::Result repetition =
        occurrences >= SennichiteDetector::kRepetitions ? SennichiteDetector::check(m_history)
                                                        : SennichiteDetector::Result::None;
    switch (repetition) {
    case SennichiteDetector::Result::ContinuousCheckByBlack:
        return Terminal{Outcome::WhiteWins, Cause::PerpetualCheck};
    case SennichiteDetector::Result::ContinuousCheckByWhite:
        return Terminal{Outcome::BlackWins, Cause::PerpetualCheck};
    case SennichiteDetector::Result::Draw:
        return Terminal{Outcome::Draw, Cause::Repetition};
    case SennichiteDetector::Result::None:
        break;
    }

    if (state.ply >= kMaxPly) return Terminal{Outcome::Draw, Cause::MaxPly};
    return std::nullopt;
}

TimeControl timeControl(const TimeControlTerms& terms)
{
    TimeControl tc;
    tc.black.mainMs = static_cast<qint64>(terms.mainMs);
    tc.black.byoyomiMs = static_cast<qint64>(terms.byoyomiMs);
    tc.white = tc.black;
    return tc;
}

MatchGameEndInfo endInfo(const FinalResult& result)
{
    const Turn loser = result.outcome == Outcome::BlackWins ? Turn::White : Turn::Black;
    switch (result.cause) {
    case Cause::Resign: return {MatchCause::Resignation, loser};
    case Cause::Checkmate: return {MatchCause::Checkmate, loser};
    case Cause::Timeout: return {MatchCause::Timeout, loser};
    case Cause::Repetition: return {MatchCause::Sennichite, loser};
    case Cause::PerpetualCheck: return {MatchCause::OuteSennichite, loser};
    case Cause::AgreedDraw: return {MatchCause::AgreedDraw, loser};
    case Cause::MaxPly: return {MatchCause::MaxMoves, loser};
    case Cause::AgreedAbort: return {MatchCause::BreakOff, loser};
    }
    return {MatchCause::BreakOff, loser};
}

} // namespace GameRules

} // namespace P2p
