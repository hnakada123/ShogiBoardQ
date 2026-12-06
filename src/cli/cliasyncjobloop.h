#ifndef CLIASYNCJOBLOOP_H
#define CLIASYNCJOBLOOP_H

/// @file cliasyncjobloop.h
/// @brief 非同期 CLI コマンド共通のイベントループ・停止監視・エラー終了コード管理

#include "clioutput.h"
#include "clistopwatcher.h"

#include <QEventLoop>
#include <QString>

/**
 * @brief 非同期エンジン・生成コマンドで共通利用するイベントループ＋標準入力停止監視ラッパ
 */
class CliAsyncJobLoop
{
public:
    explicit CliAsyncJobLoop(bool stdinControl)
        : m_watcher(stdinControl)
    {
    }

    QEventLoop& loop() { return m_loop; }
    CliStopWatcher& watcher() { return m_watcher; }

    bool failed() const { return m_failed; }
    bool stopped() const { return m_stopped; }
    int exitCode() const { return m_exitCode; }

    void markStopped() { m_stopped = true; }

    void failEvent(ErrorKind kind, const QString& message)
    {
        if (m_failed) return;
        m_failed = true;
        m_exitCode = CliOutput::failEvent(kind, message);
    }

    void failEventAndQuit(ErrorKind kind, const QString& message)
    {
        failEvent(kind, message);
        m_loop.quit();
    }

    void failJson(ErrorKind kind, const QString& message)
    {
        if (m_failed) return;
        m_failed = true;
        m_exitCode = CliOutput::fail(kind, message);
        m_loop.quit();
    }

    void quit() { m_loop.quit(); }

private:
    QEventLoop m_loop;
    CliStopWatcher m_watcher;
    bool m_failed = false;
    bool m_stopped = false;
    int m_exitCode = 0;
};

#endif // CLIASYNCJOBLOOP_H
