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

void EngineStatusModel::updateStatus(const EngineSearchStatus& status)
{
    EngineSearchStatus merged = m_statusPending ? m_pendingStatus : m_status;
    m_statusPending = false;
    merged.merge(status);
    setStatus(merged);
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

void EngineStatusModel::appendLogLine(const QString& line)
{
    if (!m_pendingLogLines.isEmpty()) flushPending();
    emit logLineAppended(line);
}

void EngineStatusModel::enqueueLogLine(const QString& line)
{
    if (line.isEmpty()) return;
    m_pendingLogLines.append(line);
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
    if (!m_pendingLogLines.isEmpty()) {
        QStringList batch;
        batch.swap(m_pendingLogLines);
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
