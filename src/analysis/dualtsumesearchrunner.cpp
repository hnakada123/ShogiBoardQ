/// @file dualtsumesearchrunner.cpp
/// @brief 反復深化と証明数探索の並列レース共通ランナーの実装

#include "dualtsumesearchrunner.h"

#include <QCoreApplication>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

namespace {

using Clock = std::chrono::steady_clock;

/// 探索が例外（表を確保できない・スレッドを作れないなど）で終わったら、結論の無い結果にする。
/// QFuture に例外を入れると、結果を受け取る GUI のスロットで投げ直されてアプリが終わる
template <typename Run>
DualTsumeSearchRunner::Outcome runGuarded(Run&& run, const DualTsumeSearchRunner::Payload& fallback)
{
    try {
        return run();
    } catch (...) {
        return DualTsumeSearchRunner::Outcome{fallback, false, false};
    }
}

/// 止めた探索の監視器を安全に破棄する（既に完了済みでもリークさせない）
void discardWatcher(QFutureWatcher<DualTsumeSearchRunner::Outcome>*& watcher, QObject* receiver)
{
    if (!watcher) return;
    QFutureWatcher<DualTsumeSearchRunner::Outcome>* old = watcher;
    watcher = nullptr;
    QObject::disconnect(old, nullptr, receiver, nullptr);
    if (old->isFinished()) {
        old->deleteLater();
    } else {
        QObject::connect(old, &QFutureWatcherBase::finished, old, &QObject::deleteLater);
    }
}

std::unique_ptr<QThreadPool> s_sharedProofPool;

void cleanupSharedProofPool()
{
    if (!s_sharedProofPool) return;
    s_sharedProofPool->waitForDone();
    s_sharedProofPool.reset();
}

} // namespace

QThreadPool* DualTsumeSearchRunner::sharedProofPool()
{
    if (!s_sharedProofPool) {
        s_sharedProofPool = std::make_unique<QThreadPool>();
        const int ideal = QThread::idealThreadCount();
        s_sharedProofPool->setMaxThreadCount(std::clamp(ideal > 0 ? ideal / 2 : 2, 2, 4));
        if (QCoreApplication::instance()) {
            qAddPostRoutine(cleanupSharedProofPool);
        }
    }
    return s_sharedProofPool.get();
}

DualTsumeSearchRunner::DualTsumeSearchRunner(QObject* parent)
    : QObject(parent)
{
    m_graceTimer.setSingleShot(true);
    connect(&m_graceTimer, &QTimer::timeout, this, &DualTsumeSearchRunner::graceExpired);
}

DualTsumeSearchRunner::~DualTsumeSearchRunner()
{
    cancel();
}

void DualTsumeSearchRunner::cancel()
{
    m_graceTimer.stop();
    if (m_stop) m_stop->store(true, std::memory_order_relaxed);
    m_stop.reset();
    discardWatcher(m_exactWatcher, this);
    discardWatcher(m_proofWatcher, this);
    m_exactResult.reset();
    m_proofResult.reset();
    m_graceDone = false;
}

void DualTsumeSearchRunner::start(Task exactTask, Task proofTask, int timeLimitMs, int graceMs,
                                  Payload fallbackOnNeither)
{
    cancel();
    m_stop = makeCancelFlag();
    m_graceMs = std::max(0, graceMs);
    m_graceDone = false;
    m_fallbackOnNeither = std::move(fallbackOnNeither);
    m_elapsed.start();

    const CancelFlag stop = m_stop;
    const int normalizedLimitMs = timeLimitMs > 0 ? timeLimitMs : 0;
    const Payload expiredFallback = m_fallbackOnNeither;

    m_exactWatcher = new QFutureWatcher<Outcome>(this);
    connect(m_exactWatcher, &QFutureWatcherBase::finished, this, &DualTsumeSearchRunner::exactSearchFinished);
    m_exactWatcher->setFuture(
        QtConcurrent::run([task = std::move(exactTask), normalizedLimitMs, stop, expiredFallback]() {
            return runGuarded([&task, normalizedLimitMs, &stop]() { return task(normalizedLimitMs, *stop); },
                              expiredFallback);
        }));

    // 証明数探索の期限は反復深化と同時刻（timeLimitMs <= 0 のときは無制限を表す nullopt）
    const std::optional<Clock::time_point> deadline = normalizedLimitMs > 0
        ? std::optional<Clock::time_point>(Clock::now() + std::chrono::milliseconds(normalizedLimitMs))
        : std::nullopt;
    m_proofWatcher = new QFutureWatcher<Outcome>(this);
    connect(m_proofWatcher, &QFutureWatcherBase::finished, this, &DualTsumeSearchRunner::proofSearchFinished);
    m_proofWatcher->setFuture(QtConcurrent::run(
        sharedProofPool(),
        [task = std::move(proofTask), normalizedLimitMs, deadline, stop, expiredFallback]() {
            int limit = 0;
            if (deadline) {
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*deadline - Clock::now()).count();
                if (left <= 0) return Outcome{expiredFallback, false, false};
                limit = static_cast<int>(std::min<std::chrono::milliseconds::rep>(left, normalizedLimitMs));
            }
            return runGuarded([&task, limit, &stop]() { return task(limit, *stop); }, expiredFallback);
        }));
}

void DualTsumeSearchRunner::exactSearchFinished()
{
    QFutureWatcher<Outcome>* watcher = m_exactWatcher;
    if (!watcher || sender() != watcher) return;
    m_exactWatcher = nullptr;
    m_exactResult = watcher->result();
    watcher->deleteLater();
    decide();
}

void DualTsumeSearchRunner::proofSearchFinished()
{
    QFutureWatcher<Outcome>* watcher = m_proofWatcher;
    if (!watcher || sender() != watcher) return;
    m_proofWatcher = nullptr;
    m_proofResult = watcher->result();
    watcher->deleteLater();
    decide();
}

void DualTsumeSearchRunner::graceExpired()
{
    m_graceDone = true;
    decide();
}

void DualTsumeSearchRunner::decide()
{
    if (m_exactResult && m_exactResult->concluded) {
        finish(m_exactResult->value);
        return;
    }
    if (m_proofResult && m_proofResult->concluded) {
        if (!m_exactResult && m_proofResult->waitForExactGrace && !m_graceDone) {
            const qint64 wait = static_cast<qint64>(m_graceMs) - m_elapsed.elapsed();
            if (wait > 0) {
                if (!m_graceTimer.isActive()) m_graceTimer.start(static_cast<int>(wait));
                return;
            }
        }
        finish(m_proofResult->value);
        return;
    }
    if (m_exactResult && m_proofResult) {
        // どちらも結論を出せずに終わった（反復深化側が詳細を持つ場合はそれを返す）
        finish(m_exactResult->value);
    }
}

void DualTsumeSearchRunner::finish(Payload payload)
{
    cancel();
    emit finished(payload);
}
