/// @file tsumedefensesearch.cpp
/// @brief 詰将棋対局の内蔵の判定（Shidare の solve_tsume_defense を非同期実行する Qt ラッパ）

#include "tsumedefensesearch.h"

#include "tsumecomputescheduler.h"

#include <QtConcurrentRun>

namespace {

void discardWatcher(QFutureWatcher<shogi::TsumeResult>*& watcher, QObject* receiver)
{
    if (!watcher) return;
    QFutureWatcher<shogi::TsumeResult>* old = watcher;
    watcher = nullptr;
    QObject::disconnect(old, nullptr, receiver, nullptr);
    if (old->isFinished()) {
        old->deleteLater();
    } else {
        QObject::connect(old, &QFutureWatcherBase::finished, old, &QObject::deleteLater);
    }
}

} // namespace

TsumeDefenseSearch::TsumeDefenseSearch(QObject* parent)
    : QObject(parent)
{
}

TsumeDefenseSearch::~TsumeDefenseSearch()
{
    cancel();
}

void TsumeDefenseSearch::cancel()
{
    if (m_stop) m_stop->store(true, std::memory_order_relaxed);
    m_stop.reset();
    discardWatcher(m_watcher, this);
}

void TsumeDefenseSearch::start(const shogi::Position& position, shogi::Color attacker, int remainingPlies,
                               int timeLimitMs)
{
    cancel();
    m_stop = makeCancelFlag();

    const CancelFlag stop = m_stop;
    const int normalizedLimitMs = timeLimitMs > 0 ? timeLimitMs : 0;
    const auto scheduler = TsumeComputeScheduler::shared();
    const auto proofPool = scheduler->proofPool();

    m_watcher = new QFutureWatcher<shogi::TsumeResult>(this);
    connect(m_watcher, &QFutureWatcherBase::finished, this, &TsumeDefenseSearch::onSearchFinished);
    m_watcher->setFuture(QtConcurrent::run(
        scheduler->taskPool(),
        [position, attacker, remainingPlies, normalizedLimitMs, stop, proofPool]() {
            try {
                return shogi::solve_tsume_defense(position, attacker, remainingPlies, normalizedLimitMs, *stop,
                                                  0, kExactSearchGraceMs, false, proofPool.get());
            } catch (...) {
                shogi::TsumeResult fallback;
                fallback.status = shogi::TsumeStatus::Timeout;
                return fallback;
            }
        }));
}

void TsumeDefenseSearch::onSearchFinished()
{
    QFutureWatcher<shogi::TsumeResult>* watcher = m_watcher;
    if (!watcher || sender() != watcher) return;
    m_watcher = nullptr;
    m_stop.reset();
    const shogi::TsumeResult result = watcher->result();
    watcher->deleteLater();
    emit finished(result);
}
