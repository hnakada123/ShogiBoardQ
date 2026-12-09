/// @file p2pclockmonitor.cpp
/// @brief P2P対局の単調時計・締切タイマー・スリープ/OS時計飛び監視の実装

#include "p2pclockmonitor.h"

#include <QDateTime>
#include <QTimer>

#include <limits>

P2pClockMonitor::P2pClockMonitor(QObject* parent)
    : QObject(parent)
    , m_deadlineTimer(new QTimer(this))
    , m_clockWatchTimer(new QTimer(this))
{
    m_elapsed.start();
    m_deadlineTimer->setSingleShot(true);
    connect(m_deadlineTimer, &QTimer::timeout, this, &P2pClockMonitor::deadlineReached);
    m_clockWatchTimer->setInterval(kClockWatchIntervalMs);
    connect(m_clockWatchTimer, &QTimer::timeout, this, &P2pClockMonitor::onClockWatchTick);
}

void P2pClockMonitor::armDeadline(std::optional<qint64> nextAt)
{
    if (!nextAt) {
        m_deadlineTimer->stop();
        return;
    }
    const qint64 delayMs = qMax<qint64>(0, *nextAt - now());
    m_deadlineTimer->start(static_cast<int>(qMin<qint64>(delayMs, std::numeric_limits<int>::max())));
}

void P2pClockMonitor::startDiscontinuityWatch()
{
    m_clockWatchTimer->start();
}

void P2pClockMonitor::stop()
{
    m_deadlineTimer->stop();
    m_clockWatchTimer->stop();
}

void P2pClockMonitor::resetWatchBaseline()
{
    m_lastTickMono = -1;
    m_lastTickWallMs = 0;
}

bool P2pClockMonitor::checkDiscontinuity()
{
    // 単調増加時計はスリープの間に進まない（Linux の CLOCK_MONOTONIC）。OS の時刻だけが大きく進んだらスリープ
    const qint64 mono = now();
    const qint64 wall = QDateTime::currentMSecsSinceEpoch();
    const bool jumped = m_lastTickMono >= 0
        && qAbs((wall - m_lastTickWallMs) - (mono - m_lastTickMono)) > kAllowedDriftMs;
    m_lastTickMono = mono;
    m_lastTickWallMs = wall;
    return jumped;
}

void P2pClockMonitor::onClockWatchTick()
{
    if (checkDiscontinuity()) emit clockDiscontinuityDetected();
}
