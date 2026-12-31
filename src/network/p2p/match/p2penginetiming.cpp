/// @file p2penginetiming.cpp
/// @brief P2P対局のエンジンに渡す持ち時間の実装

#include "p2penginetiming.h"

#include "p2pgamerules.h"
#include "p2pmatch.h"
#include "usigotime.h"

MatchSearchTiming P2pEngineTiming::snapshot(const P2p::Match* match, Turn side, bool pondering)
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
