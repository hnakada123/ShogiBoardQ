/// @file tsumeparallelproofsearch.cpp
/// @brief 空間ピグー混雑課金＋獲得免疫結論共有＋ポートフォリオによる常駐並列 df-pn 探索の実装

#include "tsumeparallelproofsearch.h"

#include <QCoreApplication>
#include <QThread>

#include <algorithm>
#include <array>
#include <chrono>

namespace {

constexpr int kBusyWaitMs = 15;
constexpr std::uint32_t kDefaultMinShareWork = 16;
constexpr std::uint64_t kDefaultSyncIntervalMask = 511;
constexpr int kDefaultPigouDepthLimit = 12;
constexpr std::uint32_t kDefaultPigouMult = 2;
constexpr std::uint32_t kDefaultPigouAdd = 4;

std::mutex s_sharedPoolMutex;
std::shared_ptr<TsumeParallelProofSearch> s_sharedPool;

void cleanupSharedParallelPool()
{
    std::shared_ptr<TsumeParallelProofSearch> old;
    {
        std::lock_guard<std::mutex> lock(s_sharedPoolMutex);
        old = std::move(s_sharedPool);
    }
    if (old) old->requestAbort();
}

bool isDecisive(const TsumeProofNumberSearch::Result& res, bool wantLine)
{
    using Status = TsumeProofNumberSearch::Status;
    if (res.status == Status::NoMate || res.status == Status::TooLong) return true;
    if (res.status == Status::Mate && res.exact) {
        return !wantLine || static_cast<int>(res.line.size()) == res.plies;
    }
    return false;
}

} // namespace

int TsumeParallelProofSearch::defaultThreadCount()
{
    const int ideal = QThread::idealThreadCount();
    return std::clamp(ideal > 0 ? ideal / 2 : 2, 1, 4);
}

std::shared_ptr<TsumeParallelProofSearch> TsumeParallelProofSearch::acquireSharedPool()
{
    std::lock_guard<std::mutex> lock(s_sharedPoolMutex);
    if (!s_sharedPool) {
        s_sharedPool = std::make_shared<TsumeParallelProofSearch>(defaultThreadCount());
        if (QCoreApplication::instance()) {
            qAddPostRoutine(cleanupSharedParallelPool);
        }
    }
    return s_sharedPool;
}

TsumeParallelProofSearch::TsumeParallelProofSearch(int threads)
    : m_threadCount(std::clamp(threads, 1, 8))
    , m_solvers(static_cast<std::size_t>(m_threadCount))
    , m_results(static_cast<std::size_t>(m_threadCount))
{
    if (m_threadCount <= 1) return;
    configureWorkers();
    m_threads.reserve(static_cast<std::size_t>(m_threadCount));
    for (int t = 0; t < m_threadCount; ++t) {
        m_threads.emplace_back(&TsumeParallelProofSearch::workerLoop, this, t);
    }
}

TsumeParallelProofSearch::~TsumeParallelProofSearch()
{
    if (m_threads.empty()) return;
    m_localStop.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_syncMutex);
        m_shutdown = true;
        ++m_epoch;
    }
    m_cvStart.notify_all();
    for (std::thread& th : m_threads) {
        if (th.joinable()) th.join();
    }
}

void TsumeParallelProofSearch::requestAbort()
{
    m_abortedPermanently.store(true, std::memory_order_release);
    m_localStop.store(true, std::memory_order_release);
}

void TsumeParallelProofSearch::configureWorkers()
{
    static constexpr std::array<std::uint64_t, 8> kSeeds = {
        0ULL,
        0x9E3779B97F4A7C15ULL, 0xBF58476D1CE4E5B9ULL, 0x94D049BB133111EBULL,
        0xD6E8FEB86659FD93ULL, 0xA5A3564E27F8862DULL, 0x3C6EF372FE94F82AULL, 0x510E527FADE682D1ULL,
    };
    using AtkVariant = TsumeProofNumberSearch::AttackPnVariant;
    static constexpr std::array<int, 8> kMargins = {2, 3, 4, 1, 2, 0, 3, 4};
    static constexpr std::array<AtkVariant, 8> kAtkVariants = {
        AtkVariant::Standard, AtkVariant::Standard, AtkVariant::NearKing, AtkVariant::Tactical,
        AtkVariant::NearKing, AtkVariant::Standard, AtkVariant::Tactical, AtkVariant::Uniform,
    };
    static constexpr std::array<bool, 8> kSettlePriors = {true, true, false, true, true, false, true, false};
    static constexpr std::array<std::uint32_t, 8> kUnguarded = {2, 3, 2, 3, 0, 2, 3, 4};

    for (int t = 0; t < m_threadCount; ++t) {
        const std::size_t idx = static_cast<std::size_t>(t);
        TsumeProofNumberSearch::SearchOptions opts;
        opts.parallel.workerId = static_cast<std::uint16_t>(t);
        opts.parallel.lemmaHub = &m_hub;
        opts.parallel.minShareWork = kDefaultMinShareWork;
        opts.parallel.syncIntervalMask = kDefaultSyncIntervalMask;
        opts.parallel.sharedBestPlies = &m_sharedBestPlies;
        opts.parallel.congestion = &m_congestion;
        opts.parallel.pigouDepthLimit = kDefaultPigouDepthLimit;
        opts.parallel.pigouMult = kDefaultPigouMult;
        opts.parallel.pigouAdd = kDefaultPigouAdd;
        opts.marginDiv = kMargins[idx];
        opts.attackPnVariant = kAtkVariants[idx];
        opts.useSettlePrevPnPrior = kSettlePriors[idx];
        opts.unguardedDropPenalty = kUnguarded[idx];
        opts.tieBreakSeed = kSeeds[idx];
        m_solvers[idx].setSearchOptions(opts);
    }
}

TsumeParallelProofSearch::Result TsumeParallelProofSearch::solve(
    const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
    const std::atomic_bool& stop, const std::atomic_bool* alsoStop)
{
    return runSearch(position, attacker, maxPlies, timeLimitMs, stop, alsoStop, false);
}

TsumeParallelProofSearch::Result TsumeParallelProofSearch::solveLine(
    const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
    const std::atomic_bool& stop, const std::atomic_bool* alsoStop)
{
    return runSearch(position, attacker, maxPlies, timeLimitMs, stop, alsoStop, true);
}

TsumeParallelProofSearch::Result TsumeParallelProofSearch::runSingleFallback(
    const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
    const std::atomic_bool& stop, const std::atomic_bool* alsoStop, bool wantLine) const
{
    TsumeProofNumberSearch single;
    return wantLine ? single.solveLine(position, attacker, maxPlies, timeLimitMs, stop, alsoStop)
                    : single.solve(position, attacker, maxPlies, timeLimitMs, stop, alsoStop);
}

TsumeParallelProofSearch::Result TsumeParallelProofSearch::runSearch(
    const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
    const std::atomic_bool& stop, const std::atomic_bool* alsoStop, bool wantLine)
{
    if (m_threadCount <= 1) {
        return runSingleFallback(position, attacker, maxPlies, timeLimitMs, stop, alsoStop, wantLine);
    }
    std::unique_lock<std::timed_mutex> busyLock(m_busyMutex, std::chrono::milliseconds(kBusyWaitMs));
    if (!busyLock.owns_lock()) {
        // 別の重い探索が共有プールを使用中なら、競合待機やコア過負荷を避けて単スレッドへフォールバックする
        return runSingleFallback(position, attacker, maxPlies, timeLimitMs, stop, alsoStop, wantLine);
    }
    if (m_abortedPermanently.load(std::memory_order_acquire)
        || stop.load(std::memory_order_relaxed)
        || (alsoStop != nullptr && alsoStop->load(std::memory_order_relaxed))) {
        Result cancelled;
        cancelled.status = Status::Cancelled;
        return cancelled;
    }

    m_hub.clear();
    m_congestion.clear();
    m_sharedBestPlies.store(TsumeProof::kUnlimited, std::memory_order_relaxed);
    m_localStop.store(false, std::memory_order_release);
    if (m_abortedPermanently.load(std::memory_order_acquire)) {
        m_localStop.store(true, std::memory_order_release);
        Result cancelled;
        cancelled.status = Status::Cancelled;
        return cancelled;
    }
    m_winner.store(-1, std::memory_order_relaxed);
    m_jobPos = position;
    m_jobAttacker = attacker;
    m_jobMaxPlies = maxPlies;
    m_jobTimeLimitMs = timeLimitMs;
    m_jobWantLine = wantLine;
    m_jobStop = &stop;

    {
        std::lock_guard<std::mutex> lock(m_syncMutex);
        m_activeWorkers = m_threadCount;
        ++m_epoch;
    }
    m_cvStart.notify_all();

    {
        std::unique_lock<std::mutex> lock(m_syncMutex);
        if (alsoStop == nullptr) {
            m_cvDone.wait(lock, [this]() { return m_activeWorkers == 0; });
        } else {
            while (m_activeWorkers > 0) {
                if (alsoStop->load(std::memory_order_relaxed)) {
                    m_localStop.store(true, std::memory_order_release);
                }
                m_cvDone.wait_for(lock, std::chrono::milliseconds(2),
                                  [this]() { return m_activeWorkers == 0; });
            }
        }
    }

    const bool externallyStopped = stop.load(std::memory_order_relaxed)
        || (alsoStop != nullptr && alsoStop->load(std::memory_order_relaxed));
    return collectResult(wantLine, externallyStopped);
}

TsumeParallelProofSearch::Result TsumeParallelProofSearch::collectResult(
    bool wantLine, bool externallyStopped) const
{
    int chosen = m_winner.load(std::memory_order_acquire);
    if (chosen < 0) {
        chosen = 0;
        for (int t = 0; t < m_threadCount; ++t) {
            const Result& r = m_results[static_cast<std::size_t>(t)];
            if (isDecisive(r, wantLine)) {
                chosen = t;
                break;
            }
            if (r.status == Status::Mate
                && (m_results[static_cast<std::size_t>(chosen)].status != Status::Mate
                    || r.plies < m_results[static_cast<std::size_t>(chosen)].plies)) {
                chosen = t;
            }
        }
    }
    Result out = m_results[static_cast<std::size_t>(chosen)];
    if (externallyStopped && !isDecisive(out, wantLine)) {
        out.status = Status::Cancelled;
    }
    std::uint64_t totalNodes = 0;
    std::uint64_t totalDiscarded = 0;
    for (const Result& r : m_results) {
        totalNodes += r.nodes;
        totalDiscarded += r.discardedVerdicts;
    }
    out.nodes = totalNodes;
    out.discardedVerdicts = totalDiscarded;
    return out;
}

void TsumeParallelProofSearch::workerLoop(int workerIndex)
{
    const std::size_t idx = static_cast<std::size_t>(workerIndex);
    std::uint64_t seenEpoch = 0;
    while (true) {
        {
            std::unique_lock<std::mutex> lock(m_syncMutex);
            m_cvStart.wait(lock, [this, seenEpoch]() { return m_epoch != seenEpoch; });
            seenEpoch = m_epoch;
            if (m_shutdown) return;
        }
        const Result res = m_jobWantLine
            ? m_solvers[idx].solveLine(m_jobPos, m_jobAttacker, m_jobMaxPlies, m_jobTimeLimitMs,
                                       m_localStop, m_jobStop)
            : m_solvers[idx].solve(m_jobPos, m_jobAttacker, m_jobMaxPlies, m_jobTimeLimitMs,
                                   m_localStop, m_jobStop);
        m_results[idx] = res;
        if (isDecisive(res, m_jobWantLine)) {
            int expected = -1;
            if (m_winner.compare_exchange_strong(expected, workerIndex, std::memory_order_acq_rel)) {
                m_localStop.store(true, std::memory_order_release);
            }
        }
        {
            std::lock_guard<std::mutex> lock(m_syncMutex);
            if (--m_activeWorkers == 0) m_cvDone.notify_one();
        }
    }
}
