/// @file tsumecomputescheduler.cpp
/// @brief 詰将棋内蔵探索（Shidare）の非同期タスクプール・常駐並列 df-pn プール管理の実装

#include "tsumecomputescheduler.h"

#include <tsume_parallel_dfpn.h>
#include <tsume_solver.h>

#include <QCoreApplication>
#include <QThread>

#include <algorithm>
#include <mutex>

namespace {

std::mutex s_schedulerMutex;
/// 共有の1つ（使うときは s_schedulerMutex を持つ）。最初に使うときに作る
std::shared_ptr<TsumeComputeScheduler>& sharedScheduler()
{
    static std::shared_ptr<TsumeComputeScheduler> scheduler;
    return scheduler;
}

void cleanupSharedScheduler()
{
    std::shared_ptr<TsumeComputeScheduler> old;
    {
        std::lock_guard<std::mutex> lock(s_schedulerMutex);
        old = std::move(sharedScheduler());
    }
    if (old) old->requestAbort();
    shogi::abort_shared_tsume_dfpn_pool();
}

} // namespace

std::shared_ptr<TsumeComputeScheduler> TsumeComputeScheduler::shared()
{
    std::lock_guard<std::mutex> lock(s_schedulerMutex);
    std::shared_ptr<TsumeComputeScheduler>& scheduler = sharedScheduler();
    if (!scheduler) {
        scheduler = std::make_shared<TsumeComputeScheduler>();
        if (QCoreApplication::instance()) {
            qAddPostRoutine(cleanupSharedScheduler);
        }
    }
    return scheduler;
}

TsumeComputeScheduler::TsumeComputeScheduler(int dfpnThreads)
{
    const int ideal = QThread::idealThreadCount();
    m_taskPool.setMaxThreadCount(std::clamp(ideal > 0 ? ideal : 4, 4, 8));
    m_proofPool = dfpnThreads > 0
        ? std::make_shared<shogi::TsumeParallelDfpnSearch>(dfpnThreads)
        : shogi::shared_tsume_dfpn_pool();
}

TsumeComputeScheduler::~TsumeComputeScheduler()
{
    requestAbort();
    m_taskPool.waitForDone();
}

void TsumeComputeScheduler::requestAbort()
{
    if (m_proofPool) m_proofPool->request_abort();
}
