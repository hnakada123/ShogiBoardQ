/// @file tsumedefensesearch.cpp
/// @brief 詰将棋対局の内蔵の判定（攻め方が指した後の局面の、玉方の応手と詰みまでの手数）

#include "tsumedefensesearch.h"

#include "tsumecomputescheduler.h"
#include "tsumeparallelproofsearch.h"
#include "tsumesearchlimits.h"
#include "tsumethreadbudget.h"

#include <algorithm>
#include <variant>

namespace {

using Outcome = DualTsumeSearchRunner::Outcome;

Outcome runExactDefense(shogi::Position position, shogi::Color attacker, int remainingPlies,
                        bool exactLimitConcludes, int timeLimitMs, const std::atomic_bool& stop)
{
    const TsumeThreadBudget budget;
    shogi::TsumeSearch solver;
    shogi::TsumeResult result = solver.solve(position, attacker, remainingPlies, timeLimitMs, stop, budget.threads());

    using Status = shogi::TsumeStatus;
    const bool limitConcludes = result.status == Status::Limit && exactLimitConcludes;
    if (result.status == Status::Mate || result.status == Status::NoMate || limitConcludes) {
        return Outcome{result, true, false};
    }
    if (result.status == Status::Limit) result.status = Status::Timeout;
    return Outcome{result, false, false};
}

Outcome runProofDefense(std::shared_ptr<TsumeParallelProofSearch> pool, shogi::Position position,
                        shogi::Color attacker, int maxPlies, int timeLimitMs, const std::atomic_bool& stop)
{
    const TsumeParallelProofSearch::Result proof =
        TsumeComputeScheduler::runProofOn(*pool, position, attacker, maxPlies, timeLimitMs, false, stop);

    using Status = TsumeParallelProofSearch::Status;
    shogi::TsumeResult result;
    switch (proof.status) {
    case Status::Mate:
        if (!proof.exact) return Outcome{shogi::TsumeResult{}, false, false};
        result.status = shogi::TsumeStatus::Mate;
        result.plies = proof.plies;
        break;
    case Status::TooLong:
        result.status = shogi::TsumeStatus::Limit;
        break;
    case Status::NoMate:
        result.status = shogi::TsumeStatus::NoMate;
        break;
    case Status::Unknown:
    case Status::Cancelled:
        return Outcome{shogi::TsumeResult{}, false, false};
    }
    result.move = proof.move;
    result.nodes = proof.nodes;
    return Outcome{result, true, true};
}

} // namespace

TsumeDefenseSearch::TsumeDefenseSearch(QObject* parent)
    : QObject(parent)
    , m_runner(new DualTsumeSearchRunner(this))
{
    connect(m_runner, &DualTsumeSearchRunner::finished, this, &TsumeDefenseSearch::onRunnerFinished);
}

TsumeDefenseSearch::~TsumeDefenseSearch()
{
    cancel();
}

void TsumeDefenseSearch::cancel()
{
    m_runner->cancel();
}

void TsumeDefenseSearch::start(const shogi::Position& position, shogi::Color attacker, int remainingPlies,
                               int timeLimitMs)
{
    const bool exactLimitConcludes = TsumeSearchLimits::iterativeLimitIsConclusive(remainingPlies);
    const int maxPlies = std::max(remainingPlies, 0);

    const auto proofPool = TsumeComputeScheduler::shared()->proofPool();
    auto exactTask = [position, attacker, remainingPlies, exactLimitConcludes](int limitMs,
                                                                               const std::atomic_bool& stop) {
        return runExactDefense(position, attacker, remainingPlies, exactLimitConcludes, limitMs, stop);
    };
    auto proofTask = [proofPool, position, attacker, maxPlies](int limitMs, const std::atomic_bool& stop) {
        return runProofDefense(proofPool, position, attacker, maxPlies, limitMs, stop);
    };

    shogi::TsumeResult timeoutFallback;
    timeoutFallback.status = shogi::TsumeStatus::Timeout;
    m_runner->start(std::move(exactTask), std::move(proofTask), timeLimitMs, kExactSearchGraceMs, timeoutFallback);
}

void TsumeDefenseSearch::onRunnerFinished(const DualTsumeSearchRunner::Payload& payload)
{
    emit finished(std::get<shogi::TsumeResult>(payload));
}
