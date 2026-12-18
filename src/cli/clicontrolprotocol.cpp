/// @file clicontrolprotocol.cpp
/// @brief 長時間 CLI コマンド共通の stdin 制御行ディスパッチャの実装

#include "clicontrolprotocol.h"

#include "clistopwatcher.h"

#include <utility>

CliControlProtocol::CliControlProtocol(Handlers handlers, QObject* parent)
    : QObject(parent)
    , m_handlers(std::move(handlers))
{
}

void CliControlProtocol::bind(CliStopWatcher& watcher)
{
    connect(&watcher, &CliStopWatcher::stopRequested, this, &CliControlProtocol::onStopRequested);
    connect(&watcher, &CliStopWatcher::lineReceived, this, &CliControlProtocol::onControlLine);
}

void CliControlProtocol::onStopRequested()
{
    if (m_handlers.onStop) m_handlers.onStop();
}

void CliControlProtocol::onControlLine(const QString& line)
{
    if (m_handlers.onExclude && line.startsWith(QLatin1String("exclude "))) {
        m_handlers.onExclude(line.mid(8).trimmed());
    } else if (m_handlers.onSeed && line.startsWith(QLatin1String("seed "))) {
        m_handlers.onSeed(line.mid(5).trimmed());
    } else if (m_handlers.onDonor && line.startsWith(QLatin1String("donor "))) {
        m_handlers.onDonor(line.mid(6).trimmed());
    } else if (m_handlers.onEpitope && line.startsWith(QLatin1String("epitope "))) {
        m_handlers.onEpitope(line.mid(8).trimmed());
    }
}
