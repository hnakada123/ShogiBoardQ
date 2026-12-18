/// @file tsumesolutionsearch.cpp
/// @brief 詰将棋の問題の内蔵の判定（Shidare の solve_tsume を非同期実行する Qt ラッパ）

#include "tsumesolutionsearch.h"

#include "tsumecomputescheduler.h"

namespace {

shogi::TsumeDetailLevel toShogiDetailLevel(TsumeEvaluation::DetailLevel level)
{
    switch (level) {
    case TsumeEvaluation::DetailLevel::LengthOnly:
        return shogi::TsumeDetailLevel::LengthOnly;
    case TsumeEvaluation::DetailLevel::FirstMove:
        return shogi::TsumeDetailLevel::FirstMove;
    case TsumeEvaluation::DetailLevel::FullLine:
        return shogi::TsumeDetailLevel::FullLine;
    }
    return shogi::TsumeDetailLevel::FullLine;
}

TsumeEvaluation toTsumeEvaluation(const shogi::Position& root, const shogi::TsumeSolution& solution,
                                  TsumeEvaluation::DetailLevel detailLevel)
{
    TsumeEvaluation eval;
    switch (solution.status) {
    case shogi::TsumeSolution::Status::Mate:
        eval.status = TsumeEvaluation::Status::Mate;
        eval.plies = solution.plies;
        if (solution.best_move.is_valid()) {
            eval.bestMove = QString::fromStdString(root.move_to_usi(solution.best_move));
        }
        if (detailLevel == TsumeEvaluation::DetailLevel::FullLine) {
            shogi::Position cur = root;
            eval.pv.reserve(static_cast<qsizetype>(solution.line.size()));
            for (const shogi::Move& move : solution.line) {
                eval.pv.append(QString::fromStdString(cur.move_to_usi(move)));
                cur.do_move(move);
            }
            if (!eval.pv.isEmpty()) eval.bestMove = eval.pv.first();
        }
        break;
    case shogi::TsumeSolution::Status::NoMate:
        eval.status = TsumeEvaluation::Status::NoMate;
        break;
    case shogi::TsumeSolution::Status::Unknown:
    case shogi::TsumeSolution::Status::Cancelled:
        eval.status = TsumeEvaluation::Status::Unknown;
        break;
    }
    return eval;
}

} // namespace

TsumeSolutionSearch::TsumeSolutionSearch(QObject* parent)
    : QObject(parent)
{
    m_runner.connectFinished(this, &TsumeSolutionSearch::onSearchFinished);
}

TsumeSolutionSearch::~TsumeSolutionSearch()
{
    cancel();
}

void TsumeSolutionSearch::cancel()
{
    m_runner.cancel();
}

void TsumeSolutionSearch::start(const shogi::Position& position, int timeLimitMs,
                                TsumeEvaluation::DetailLevel detailLevel)
{
    const int normalizedLimitMs = timeLimitMs > 0 ? timeLimitMs : 0;
    const shogi::TsumeDetailLevel shogiDetail = toShogiDetailLevel(detailLevel);
    const auto scheduler = TsumeComputeScheduler::shared();
    const auto proofPool = scheduler->proofPool();

    m_runner.start(
        scheduler->taskPool(),
        [position, normalizedLimitMs, detailLevel, shogiDetail, proofPool](const CancelFlag& stop) {
            const shogi::TsumeSolution solution = shogi::solve_tsume(
                position, normalizedLimitMs, *stop, 0, kExactSearchGraceMs, false, proofPool.get(), shogiDetail);
            return toTsumeEvaluation(position, solution, detailLevel);
        },
        []() { return TsumeEvaluation{}; });
}

void TsumeSolutionSearch::onSearchFinished()
{
    const std::optional<TsumeEvaluation> result = m_runner.takeResult();
    if (!result) return;
    emit finished(*result);
}
