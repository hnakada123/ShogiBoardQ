/// @file clicontrolprotocol.cpp
/// @brief 長時間 CLI コマンド共通の stdin 制御行ディスパッチャの実装

#include "clicontrolprotocol.h"

#include "clistopwatcher.h"

#include <utility>

CliControlProtocol::CliControlProtocol(StopHandler onStop, QObject* parent)
    : QObject(parent)
    , m_onStop(std::move(onStop))
{
}

void CliControlProtocol::setStopHandler(StopHandler onStop)
{
    m_onStop = std::move(onStop);
}

void CliControlProtocol::registerPrefix(QString command, PrefixHandler handler)
{
    const QString trimmed = command.trimmed();
    if (trimmed.isEmpty() || !handler) return;
    const QString prefix = trimmed + QLatin1Char(' ');
    for (PrefixEntry& entry : m_prefixes) {
        if (entry.prefix == prefix) {
            entry.handler = std::move(handler);
            return;
        }
    }
    m_prefixes.append({prefix, std::move(handler)});
}

void CliControlProtocol::bind(CliStopWatcher& watcher)
{
    connect(&watcher, &CliStopWatcher::stopRequested, this, &CliControlProtocol::onStopRequested);
    connect(&watcher, &CliStopWatcher::lineReceived, this, &CliControlProtocol::onControlLine);
}

void CliControlProtocol::onStopRequested()
{
    if (m_onStop) m_onStop();
}

void CliControlProtocol::onControlLine(const QString& line)
{
    for (const PrefixEntry& entry : std::as_const(m_prefixes)) {
        if (entry.handler && line.startsWith(entry.prefix)) {
            entry.handler(line.mid(entry.prefix.size()).trimmed());
            return;
        }
    }
}
