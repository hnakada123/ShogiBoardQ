/// @file tsumereplybatchevaluator.cpp
/// @brief 玉方の合法応手リストを TsumePositionAnalyzer で逐次評価する共通バッチ実行器の実装

#include "tsumereplybatchevaluator.h"

#include <QPointer>

#include <algorithm>
#include <limits>

TsumeReplyBatchEvaluator::TsumeReplyBatchEvaluator(QObject* parent)
    : TsumeReplyBatchEvaluator(nullptr, parent)
{
}

TsumeReplyBatchEvaluator::TsumeReplyBatchEvaluator(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_ownedService(sharedService ? nullptr : new TsumeAnalysisService(this))
    , m_service(sharedService ? sharedService : m_ownedService)
{
    m_nextTimer.setSingleShot(true);
    connect(&m_nextTimer, &QTimer::timeout, this, &TsumeReplyBatchEvaluator::dispatchNext);
}

TsumeReplyBatchEvaluator::~TsumeReplyBatchEvaluator()
{
    stop();
}

void TsumeReplyBatchEvaluator::configure(const QString& enginePath, TsumeEvaluationCache* cache)
{
    stop();
    if (m_ownedService) m_ownedService->configure(enginePath, cache);
}

void TsumeReplyBatchEvaluator::setPriority(TsumeAnalysisService::Priority priority)
{
    m_priority = priority;
}

void TsumeReplyBatchEvaluator::start(const QList<Item>& items, int budgetMs, BudgetMode mode, bool requireLine)
{
    stop();
    ++m_generation;
    m_items = items;
    m_index = 0;
    m_budgetMs = budgetMs;
    m_currentQueryMs = 0;
    m_mode = mode;
    m_requireLine = requireLine;
    if (m_items.isEmpty()) {
        emit finished(false);
        return;
    }
    m_running = true;
    m_elapsed.start();
    dispatchNext();
}

void TsumeReplyBatchEvaluator::stop()
{
    ++m_generation;
    m_nextTimer.stop();
    m_running = false;
    m_currentQueryMs = 0;
    m_handle.cancel();
    if (m_ownedService) m_ownedService->cancelAll();
}

void TsumeReplyBatchEvaluator::dispatchNext()
{
    if (!m_running) return;
    if (m_index >= m_items.size()) {
        m_running = false;
        m_currentQueryMs = 0;
        emit finished(false);
        return;
    }
    int limitMs = m_budgetMs;
    if (m_mode == BudgetMode::TotalTurn) {
        const qint64 remaining = static_cast<qint64>(m_budgetMs) - m_elapsed.elapsed();
        if (remaining <= 0) {
            m_running = false;
            m_currentQueryMs = 0;
            emit finished(true);
            return;
        }
        limitMs = static_cast<int>(std::min<qint64>(remaining, std::numeric_limits<int>::max()));
    }
    m_currentQueryMs = limitMs;
    const auto detailLevel = m_requireLine
        ? TsumeEvaluation::DetailLevel::FullLine
        : TsumeEvaluation::DetailLevel::LengthOnly;
    if (m_service) {
        m_handle = m_service->submitHandled(
            m_items.at(m_index).sfen, limitMs, detailLevel, m_priority,
            [this](const TsumeEvaluation& result) {
                m_handle.detach();
                onEvaluationFinished(result);
            });
    }
}

void TsumeReplyBatchEvaluator::onEvaluationFinished(const TsumeEvaluation& result)
{
    if (!m_running || m_index >= m_items.size()) return;
    const QPointer<TsumeReplyBatchEvaluator> guard(this);
    const quint64 generation = m_generation;
    const int idx = m_index++;
    const Item item = m_items.at(idx);
    const int triedMs = m_currentQueryMs;
    m_currentQueryMs = 0;
    emit itemEvaluated(idx, item, result, triedMs);
    if (!guard || m_generation != generation || !m_running) return;
    if (m_index >= m_items.size()) {
        m_running = false;
        emit finished(false);
        return;
    }
    m_nextTimer.start(0);
}
