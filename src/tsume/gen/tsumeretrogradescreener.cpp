/// @file tsumeretrogradescreener.cpp
/// @brief 逆算成長フェーズ用の事前選別ポリシーの実装

#include "tsumeretrogradescreener.h"

#include "tsumelocalsolver.h"

#include <position.h>
#include <tsume.h>

#include <algorithm>

namespace TsumeRetrogradeScreener {

Outcome screen(TsumeLocalSolver& solver,
               const QString& sfen, int targetMoves, int minDesiredPlies, int maxPliesReached,
               bool fromRepair, int stepTimeoutMs, std::mt19937_64& rng,
               const std::atomic_bool& stop, MateAnswer* solvedOut)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return Outcome::Reject;
    if (pos.side_to_move() != shogi::Color::Black || pos.is_in_check(shogi::Color::White)) {
        return Outcome::Reject;
    }

    const bool hasHighFrontier = (maxPliesReached >= std::max(3, targetMoves - 2));
    const bool dropShallow = (minDesiredPlies >= 9 && minDesiredPlies >= targetMoves - 2);

    if (targetMoves <= 19) {
        const int baseBudget = (targetMoves <= 9) ? 5 : (targetMoves <= 15 ? 5 : (targetMoves <= 17 ? 9 : 15));
        const int budgetMs = std::clamp(baseBudget, 2, std::max(2, stepTimeoutMs));
        const auto res = solver.solveBounded(pos, shogi::Color::Black, targetMoves, budgetMs, stop, 1);

        if (res.status == shogi::TsumeStatus::NoMate || res.status == shogi::TsumeStatus::Cancelled) {
            return Outcome::Reject;
        }
        if (res.status == shogi::TsumeStatus::Limit) {
            if (hasHighFrontier && targetMoves <= 17) return Outcome::Reject;
            const int deferPct = (dropShallow ? 4 : 15);
            std::uniform_int_distribution<int> pct(0, 99);
            return pct(rng) < deferPct ? Outcome::DeferToEngine : Outcome::Reject;
        }
        if (res.status == shogi::TsumeStatus::Mate) {
            if (dropShallow && res.plies < targetMoves - 2) return Outcome::Reject;
            const QStringList pv = solver.extractPv(pos, shogi::Color::Black, res.plies, res.move,
                                                    std::max(10, budgetMs), stop, 1);
            if (pv.size() == res.plies) {
                if (solvedOut) *solvedOut = MateAnswer{MateAnswer::Kind::Mate, pv};
                return Outcome::Solved;
            }
            return Outcome::Reject;
        }
        // Timeout
        if (hasHighFrontier && targetMoves <= 17) return Outcome::Reject;
        if (!hasHighFrontier && fromRepair) return Outcome::DeferToEngine;
        const int deferPct = (targetMoves <= 17) ? 10 : 20;
        std::uniform_int_distribution<int> pct(0, 99);
        return pct(rng) < deferPct ? Outcome::DeferToEngine : Outcome::Reject;
    }

    // 21手以上：15手以下の早詰と確定不詰を 4ms で弾き、真の深手数候補だけを外部エンジンへ送る
    const int earlyDepth = std::min(15, std::max(3, targetMoves - 4));
    const int budgetMs = std::clamp(4, 1, std::max(1, stepTimeoutMs));
    const auto res = solver.solveBounded(pos, shogi::Color::Black, earlyDepth, budgetMs, stop, 1);
    if (res.status == shogi::TsumeStatus::NoMate || res.status == shogi::TsumeStatus::Cancelled) {
        return Outcome::Reject;
    }
    if (res.status == shogi::TsumeStatus::Mate) {
        if (dropShallow && res.plies < targetMoves - 2) return Outcome::Reject;
        const QStringList pv = solver.extractPv(pos, shogi::Color::Black, res.plies, res.move, 10, stop, 1);
        if (pv.size() == res.plies) {
            if (solvedOut) *solvedOut = MateAnswer{MateAnswer::Kind::Mate, pv};
            return Outcome::Solved;
        }
        return Outcome::Reject;
    }
    if (res.status == shogi::TsumeStatus::Timeout) {
        std::uniform_int_distribution<int> pct(0, 99);
        return pct(rng) < 35 ? Outcome::DeferToEngine : Outcome::Reject;
    }
    return Outcome::DeferToEngine;
}

} // namespace TsumeRetrogradeScreener
