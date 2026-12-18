#ifndef CLIEVENTSTREAM_H
#define CLIEVENTSTREAM_H

/// @file clieventstream.h
/// @brief 非同期 CLI コマンド共通の JSON Lines イベント送出・進捗間引きヘルパ

#include "cliasyncjobloop.h"
#include "clioutput.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <utility>

/**
 * @brief JSON Lines の progress イベントを一定間隔で間引くスロットル
 */
class CliProgressThrottle
{
public:
    explicit CliProgressThrottle(qint64 intervalMs = 1000, bool emitInitial = true)
        : m_intervalMs(intervalMs)
        , m_lastMs(emitInitial ? -intervalMs : 0)
    {
    }

    template <typename BuildFields>
    bool emitIfDue(qint64 elapsedMs, BuildFields&& buildFields)
    {
        if (elapsedMs - m_lastMs < m_intervalMs) return false;
        m_lastMs = elapsedMs;
        CliOutput::printEvent(QStringLiteral("progress"), std::forward<BuildFields>(buildFields)());
        return true;
    }

private:
    qint64 m_intervalMs = 1000;
    qint64 m_lastMs = 0;
};

/**
 * @brief CliAsyncJobLoop と連携して JSON Lines イベントと終了コードを一貫管理するストリーム
 */
class CliEventStream
{
public:
    explicit CliEventStream(CliAsyncJobLoop& job)
        : m_job(job)
    {
    }

    void emitEvent(const QString& event, const QJsonObject& fields) const
    {
        CliOutput::printEvent(event, fields);
    }

    void emitEpitope(const QString& token) const
    {
        if (token.isEmpty()) return;
        QJsonObject obj;
        obj[QStringLiteral("token")] = token;
        CliOutput::printEvent(QStringLiteral("epitope"), obj);
    }

    void emitResultAndQuit(const QJsonObject& fields)
    {
        CliOutput::printEvent(QStringLiteral("result"), fields);
        m_job.quit();
    }

    void emitFinishedAndQuit(QJsonObject fields, bool stopped = false)
    {
        if (!m_job.failed()) {
            fields[QStringLiteral("stopped")] = stopped || m_job.stopped();
            CliOutput::printEvent(QStringLiteral("finished"), fields);
        }
        m_job.quit();
    }

    void failEvent(ErrorKind kind, const QString& message)
    {
        m_job.failEvent(kind, message);
    }

    void failEventAndQuit(ErrorKind kind, const QString& message)
    {
        m_job.failEventAndQuit(kind, message);
    }

    template <typename Appender>
    bool appendRecord(Appender* appender, const QString& sfen, const QStringList& pv, bool verified)
    {
        if (!appender || !appender->isOpen()) return true;
        QString ioErr;
        if (!appender->append(sfen, pv, verified, &ioErr)) {
            m_job.failEvent(ErrorKind::FileError, QStringLiteral("Failed to write output file: %1").arg(ioErr));
            return false;
        }
        return true;
    }

private:
    CliAsyncJobLoop& m_job;
};

#endif // CLIEVENTSTREAM_H
