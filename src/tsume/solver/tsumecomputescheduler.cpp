/// @file tsumecomputescheduler.cpp
/// @brief 詰将棋内蔵探索の統合スレッド予算・常駐プールスケジューラの実装

#include "tsumecomputescheduler.h"

#include "tsumeparallelproofsearch.h"

#include <QCoreApplication>

#include <algorithm>
#include <mutex>

namespace {

std::mutex s_schedulerMutex;
std::shared_ptr<TsumeComputeScheduler> s_sharedScheduler;

void cleanupSharedScheduler()
{
    std::shared_ptr<TsumeComputeScheduler> old;
    {
        std::lock_guard<std::mutex> lock(s_schedulerMutex);
        old = std::move(s_sharedScheduler);
    }
    if (old) old->requestAbort();
}

} // namespace

std::shared_ptr<TsumeComputeScheduler> TsumeComputeScheduler::shared()
{
    std::lock_guard<std::mutex> lock(s_schedulerMutex);
    if (!s_sharedScheduler) {
        s_sharedScheduler = std::make_shared<TsumeComputeScheduler>();
        if (QCoreApplication::instance()) {
            qAddPostRoutine(cleanupSharedScheduler);
        }
    }
    return s_sharedScheduler;
}

TsumeComputeScheduler::TsumeComputeScheduler(int dfpnThreads)
{
    const int ideal = QThread::idealThreadCount();
    const int workers = dfpnThreads > 0 ? dfpnThreads : TsumeParallelProofSearch::defaultThreadCount();
    // 反復深化タスクと df-pn ディスパッチタスクが並列に走っても詰まらない最小限のスレッド数
    m_taskPool.setMaxThreadCount(std::clamp(ideal > 0 ? ideal : 4, 4, 8));
    m_proofPool = std::make_shared<TsumeParallelProofSearch>(workers);
}

TsumeComputeScheduler::~TsumeComputeScheduler()
{
    requestAbort();
    m_taskPool.waitForDone();
}

TsumeProofNumberSearch::Result TsumeComputeScheduler::runProofSearch(
    const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs, bool wantLine,
    const std::atomic_bool& stop, const std::atomic_bool* alsoStop)
{
    return runProofOn(*m_proofPool, position, attacker, maxPlies, timeLimitMs, wantLine, stop, alsoStop);
}

TsumeProofNumberSearch::Result TsumeComputeScheduler::runProofOn(
    TsumeParallelProofSearch& pool, const shogi::Position& position, shogi::Color attacker, int maxPlies,
    int timeLimitMs, bool wantLine, const std::atomic_bool& stop, const std::atomic_bool* alsoStop)
{
    const auto grant = TsumeComputeBudget::acquire(pool.threadCount());
    Q_UNUSED(grant);
    return wantLine
        ? pool.solveLine(position, attacker, maxPlies, timeLimitMs, stop, alsoStop)
        : pool.solve(position, attacker, maxPlies, timeLimitMs, stop, alsoStop);
}

void TsumeComputeScheduler::requestAbort()
{
    if (m_proofPool) m_proofPool->requestAbort();
}
