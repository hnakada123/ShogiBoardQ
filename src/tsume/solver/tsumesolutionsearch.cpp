/// @file tsumesolutionsearch.cpp
/// @brief 詰将棋の問題の内蔵の判定（Shidare の solve_tsume を非同期実行する Qt ラッパ）

#include "tsumesolutionsearch.h"

#include "tsumecomputescheduler.h"

#include <QtConcurrentRun>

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

void discardWatcher(QFutureWatcher<TsumeEvaluation>*& watcher, QObject* receiver)
{
    if (!watcher) return;
    QFutureWatcher<TsumeEvaluation>* old = watcher;
    watcher = nullptr;
    QObject::disconnect(old, nullptr, receiver, nullptr);
    if (old->isFinished()) {
        old->deleteLater();
    } else {
        QObject::connect(old, &QFutureWatcherBase::finished, old, &QObject::deleteLater);
    }
}

} // namespace

TsumeSolutionSearch::TsumeSolutionSearch(QObject* parent)
    : QObject(parent)
{
}

TsumeSolutionSearch::~TsumeSolutionSearch()
{
    cancel();
}

void TsumeSolutionSearch::cancel()
{
    if (m_stop) m_stop->store(true, std::memory_order_relaxed);
    m_stop.reset();
    discardWatcher(m_watcher, this);
}

void TsumeSolutionSearch::start(const shogi::Position& position, int timeLimitMs,
                                TsumeEvaluation::DetailLevel detailLevel)
{
    cancel();
    m_stop = makeCancelFlag();

    const CancelFlag stop = m_stop;
    const int normalizedLimitMs = timeLimitMs > 0 ? timeLimitMs : 0;
    const shogi::TsumeDetailLevel shogiDetail = toShogiDetailLevel(detailLevel);
    const auto scheduler = TsumeComputeScheduler::shared();
    const auto proofPool = scheduler->proofPool();

    m_watcher = new QFutureWatcher<TsumeEvaluation>(this);
    connect(m_watcher, &QFutureWatcherBase::finished, this, &TsumeSolutionSearch::onSearchFinished);
    m_watcher->setFuture(QtConcurrent::run(
        scheduler->taskPool(),
        [position, normalizedLimitMs, detailLevel, shogiDetail, stop, proofPool]() {
            try {
                const shogi::TsumeSolution solution = shogi::solve_tsume(
                    position, normalizedLimitMs, *stop, 0, kExactSearchGraceMs, false, proofPool.get(),
                    shogiDetail);
                return toTsumeEvaluation(position, solution, detailLevel);
            } catch (...) {
                return TsumeEvaluation{};
            }
        }));
}

void TsumeSolutionSearch::onSearchFinished()
{
    QFutureWatcher<TsumeEvaluation>* watcher = m_watcher;
    if (!watcher || sender() != watcher) return;
    m_watcher = nullptr;
    m_stop.reset();
    const TsumeEvaluation result = watcher->result();
    watcher->deleteLater();
    emit finished(result);
}
