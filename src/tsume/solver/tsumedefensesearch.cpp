/// @file tsumedefensesearch.cpp
/// @brief 詰将棋対局の内蔵の判定（Shidare の solve_tsume_defense を非同期実行する Qt ラッパ）

#include "tsumedefensesearch.h"

#include "tsumecomputescheduler.h"

TsumeDefenseSearch::TsumeDefenseSearch(QObject* parent)
    : QObject(parent)
{
    m_runner.connectFinished(this, &TsumeDefenseSearch::onSearchFinished);
}

TsumeDefenseSearch::~TsumeDefenseSearch()
{
    cancel();
}

void TsumeDefenseSearch::cancel()
{
    m_runner.cancel();
}

void TsumeDefenseSearch::start(const shogi::Position& position, shogi::Color attacker, int remainingPlies,
                               int timeLimitMs)
{
    const int normalizedLimitMs = timeLimitMs > 0 ? timeLimitMs : 0;
    const auto scheduler = TsumeComputeScheduler::shared();
    const auto proofPool = scheduler->proofPool();

    m_runner.start(
        scheduler->taskPool(),
        [position, attacker, remainingPlies, normalizedLimitMs, proofPool](const CancelFlag& stop) {
            return shogi::solve_tsume_defense(position, attacker, remainingPlies, normalizedLimitMs, *stop,
                                              0, kExactSearchGraceMs, false, proofPool.get());
        },
        []() {
            shogi::TsumeResult fallback;
            fallback.status = shogi::TsumeStatus::Timeout;
            return fallback;
        });
}

void TsumeDefenseSearch::onSearchFinished()
{
    const std::optional<shogi::TsumeResult> result = m_runner.takeResult();
    if (!result) return;
    emit finished(*result);
}
