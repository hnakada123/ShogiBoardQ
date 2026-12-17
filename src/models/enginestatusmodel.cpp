/// @file enginestatusmodel.cpp
/// @brief エンジン1台の情報欄と通信ログの行の実装

#include "enginestatusmodel.h"

EngineStatusModel::EngineStatusModel(QObject* parent)
    : QObject(parent)
{
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(kBatchIntervalMs);
    connect(&m_flushTimer, &QTimer::timeout, this, &EngineStatusModel::onFlushTimeout);
}

void EngineStatusModel::setEngineName(const QString& engineName)
{
    if (m_engineName == engineName) return;
    m_engineName = engineName;
    emit engineNameChanged();
}

void EngineStatusModel::enqueueStatusUpdate(const EngineSearchStatus& status)
{
    if (!m_statusPending) {
        m_pendingStatus = m_status;
        m_statusPending = true;
    }
    m_pendingStatus.merge(status);
    scheduleFlush();
}

void EngineStatusModel::setStatus(const EngineSearchStatus& status)
{
    m_statusPending = false;
    if (m_status == status) return;
    m_status = status;
    emit statusChanged();
}

void EngineStatusModel::setPredictedMove(const QString& move)
{
    if (m_predictedMove == move) return;
    m_predictedMove = move;
    emit statusChanged();
}

void EngineStatusModel::enqueueLogLine(const QString& line)
{
    if (line.isEmpty()) return;
    if (m_pendingLogLines.size() >= kMaxPendingLogLines) {
        m_pendingLogLines.pop_front();
    }
    m_pendingLogLines.push_back(line);
    scheduleFlush();
}

void EngineStatusModel::scheduleFlush()
{
    if (!m_flushTimer.isActive()) m_flushTimer.start();
}

void EngineStatusModel::onFlushTimeout()
{
    flushPending();
}

void EngineStatusModel::flushPending()
{
    m_flushTimer.stop();
    if (m_statusPending) {
        m_statusPending = false;
        if (!(m_status == m_pendingStatus)) {
            m_status = m_pendingStatus;
            emit statusChanged();
        }
    }
    if (!m_pendingLogLines.empty()) {
        std::deque<QString> pending;
        pending.swap(m_pendingLogLines);
        QStringList batch;
        batch.reserve(static_cast<qsizetype>(pending.size()));
        for (QString& line : pending) batch.append(std::move(line));
        emit logLinesAppended(batch);
    }
}

void EngineStatusModel::clear()
{
    setEngineName(QString());
    clearStatus();
}

void EngineStatusModel::clearStatus()
{
    m_statusPending = false;
    m_pendingStatus = {};
    if (m_status == EngineSearchStatus{} && m_predictedMove.isEmpty()) return;
    m_status = {};
    m_predictedMove.clear();
    emit statusChanged();
}
