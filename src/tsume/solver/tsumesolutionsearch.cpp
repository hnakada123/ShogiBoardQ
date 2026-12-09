/// @file tsumesolutionsearch.cpp
/// @brief 詰将棋の問題の内蔵の判定（開始局面の、最短の詰み手数と初手・手順）

#include "tsumesolutionsearch.h"

#include "tsume.h"
#include "tsumecomputescheduler.h"
#include "tsumeparallelproofsearch.h"
#include "tsumesearchlimits.h"
#include "tsumethreadbudget.h"

#include <QElapsedTimer>

#include <variant>

namespace {

using Outcome = DualTsumeSearchRunner::Outcome;
using DetailLevel = TsumeEvaluation::DetailLevel;

Outcome concludedEvaluation(TsumeEvaluation eval, bool waitForExactGrace = false)
{
    return Outcome{std::move(eval), true, waitForExactGrace};
}

/// 反復深化の探索で判定する。深さを延ばしながら調べるので最初に見つかった詰みが最短の手数。
Outcome searchIteratively(shogi::Position position, int milliseconds, DetailLevel detailLevel,
                          const std::atomic_bool& stop)
{
    QElapsedTimer elapsed;
    elapsed.start();
    const TsumeThreadBudget budget;
    shogi::TsumeSearch solver;
    const auto attacker = position.side_to_move();
    auto search = solver.solve(position, attacker, TsumeSearchLimits::kIterativeMaxPlies, milliseconds, stop,
                               budget.threads());
    if (search.status == shogi::TsumeStatus::NoMate) {
        return concludedEvaluation(TsumeEvaluation{TsumeEvaluation::Status::NoMate, 0, {}, {}});
    }
    if (search.status != shogi::TsumeStatus::Mate) return Outcome{TsumeEvaluation{}, false, false};

    TsumeEvaluation eval;
    eval.status = TsumeEvaluation::Status::Mate;
    eval.plies = search.plies;
    if (search.move.is_valid()) {
        eval.bestMove = QString::fromStdString(position.move_to_usi(search.move));
    }
    if (detailLevel == DetailLevel::LengthOnly) return concludedEvaluation(std::move(eval));
    if (detailLevel == DetailLevel::FirstMove) {
        if (eval.bestMove.isEmpty()) return Outcome{TsumeEvaluation{}, false, false};
        return concludedEvaluation(std::move(eval));
    }

    // FullLine: 攻方の最短手・玉方の最長応手を順に取得する（手順全体で制限時間と中止フラグを共有）
    for (int remaining = search.plies; remaining > 0; --remaining) {
        if (stop.load(std::memory_order_relaxed) || search.status != shogi::TsumeStatus::Mate
            || search.plies != remaining || !search.move.is_valid() || !position.is_legal_move(search.move)) {
            return Outcome{TsumeEvaluation{}, false, false};
        }
        eval.pv.append(QString::fromStdString(position.move_to_usi(search.move)));
        position.do_move(search.move);
        if (remaining > 1) {
            int stepLimit = 0;
            if (milliseconds > 0) {
                const qint64 timeLeft = milliseconds - elapsed.elapsed();
                if (timeLeft <= 0) return Outcome{TsumeEvaluation{}, false, false};
                stepLimit = static_cast<int>(timeLeft);
            }
            search = solver.solve(position, attacker, remaining - 1, stepLimit, stop, budget.threads());
        }
    }
    if (!eval.pv.isEmpty()) eval.bestMove = eval.pv.first();
    return concludedEvaluation(std::move(eval));
}

/// 並列証明数探索（空間ピグー混雑課金＋獲得免疫結論共有＋ポートフォリオ）で判定する（手数は限らない）。
/// 最短の手数だと確かめられた詰みだけを結論にする
Outcome searchByProofNumbers(std::shared_ptr<TsumeParallelProofSearch> pool, shogi::Position position,
                             int milliseconds, DetailLevel detailLevel, const std::atomic_bool& stop)
{
    const auto attacker = position.side_to_move();
    const int maxPlies = TsumeParallelProofSearch::kNoPlyLimit;
    const bool wantFullLine = (detailLevel == DetailLevel::FullLine);
    const auto search =
        TsumeComputeScheduler::runProofOn(*pool, position, attacker, maxPlies, milliseconds, wantFullLine, stop);
    using Status = TsumeParallelProofSearch::Status;
    if (search.status == Status::NoMate) {
        return concludedEvaluation(TsumeEvaluation{TsumeEvaluation::Status::NoMate, 0, {}, {}}, false);
    }
    if (search.status != Status::Mate || !search.exact) return Outcome{TsumeEvaluation{}, false, false};

    TsumeEvaluation eval;
    eval.status = TsumeEvaluation::Status::Mate;
    eval.plies = search.plies;
    if (search.move.is_valid()) {
        eval.bestMove = QString::fromStdString(position.move_to_usi(search.move));
    }
    if (detailLevel == DetailLevel::LengthOnly) return concludedEvaluation(std::move(eval), false);
    if (detailLevel == DetailLevel::FirstMove) {
        if (eval.bestMove.isEmpty()) return Outcome{TsumeEvaluation{}, false, false};
        return concludedEvaluation(std::move(eval), true);
    }

    if (static_cast<int>(search.line.size()) != search.plies) return Outcome{TsumeEvaluation{}, false, false};
    for (const shogi::Move& move : search.line) {
        eval.pv.append(QString::fromStdString(position.move_to_usi(move)));
        position.do_move(move);
    }
    if (!eval.pv.isEmpty()) eval.bestMove = eval.pv.first();
    return concludedEvaluation(std::move(eval), true);
}

} // namespace

TsumeSolutionSearch::TsumeSolutionSearch(QObject* parent)
    : QObject(parent)
    , m_runner(new DualTsumeSearchRunner(this))
{
    connect(m_runner, &DualTsumeSearchRunner::finished, this, &TsumeSolutionSearch::onRunnerFinished);
}

TsumeSolutionSearch::~TsumeSolutionSearch()
{
    cancel();
}

void TsumeSolutionSearch::cancel()
{
    m_runner->cancel();
}

void TsumeSolutionSearch::start(const shogi::Position& position, int timeLimitMs, DetailLevel detailLevel)
{
    const auto proofPool = TsumeComputeScheduler::shared()->proofPool();
    auto exactTask = [position, detailLevel](int limitMs, const std::atomic_bool& stop) {
        return searchIteratively(position, limitMs, detailLevel, stop);
    };
    auto proofTask = [proofPool, position, detailLevel](int limitMs, const std::atomic_bool& stop) {
        return searchByProofNumbers(proofPool, position, limitMs, detailLevel, stop);
    };
    m_runner->start(std::move(exactTask), std::move(proofTask), timeLimitMs, kExactSearchGraceMs, TsumeEvaluation{});
}

void TsumeSolutionSearch::onRunnerFinished(const DualTsumeSearchRunner::Payload& payload)
{
    emit finished(std::get<TsumeEvaluation>(payload));
}
