/// @file tsumelocalscreen.cpp
/// @brief 内蔵の詰み探索（Hayanagi）による、詰将棋の候補局面の事前ふるい分けの実装

#include "tsumelocalscreen.h"

#include "tsumelocalsolver.h"
#include "tsumepositionops.h"

namespace TsumeLocalScreen {

int defensePriority(const shogi::Position& beforeDefense, const shogi::Move& defense)
{
    return TsumePositionOps::defenseRefutationPriority(beforeDefense, defense);
}

bool hasImmediateMate(const shogi::Position& position)
{
    return TsumePositionOps::hasImmediateMate(position);
}

QString quickCookCheck(const QString& sfen, const QString& mainMove, int plies,
                       int perMoveBudgetMs, const std::atomic_bool* stop)
{
    const std::atomic_bool localStop{false};
    TsumeLocalSolver solver;
    return solver.quickCookCheck(sfen, mainMove, plies, perMoveBudgetMs, stop ? *stop : localStop);
}

MainLineCook quickMainLineCookCheck(const QString& sfen, const QStringList& pv,
                                    int perMoveBudgetMs, const std::atomic_bool* stop)
{
    const std::atomic_bool localStop{false};
    TsumeLocalSolver solver;
    return solver.quickMainLineCookCheck(sfen, pv, perMoveBudgetMs, stop ? *stop : localStop);
}

Outcome screenCandidate(const QString& sfen, int targetMoves, int minDesiredPlies,
                        int maxPliesReached, bool fromRepair, int stepTimeoutMs,
                        std::mt19937_64& rng, MateAnswer* solvedOut,
                        const std::atomic_bool* stop)
{
    const std::atomic_bool localStop{false};
    TsumeLocalSolver solver;
    return solver.screenForRetrograde(sfen, targetMoves, minDesiredPlies, maxPliesReached, fromRepair,
                                      stepTimeoutMs, rng, stop ? *stop : localStop, solvedOut);
}

} // namespace TsumeLocalScreen
