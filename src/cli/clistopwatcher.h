#ifndef CLISTOPWATCHER_H
#define CLISTOPWATCHER_H

/// @file clistopwatcher.h
/// @brief 長時間コマンドの停止要求（stdin の "stop"、SIGTERM/SIGINT）を監視する

#include <QByteArray>
#include <QObject>

#ifdef Q_OS_UNIX
#include <csignal>
#endif

class QSocketNotifier;

/**
 * @brief 停止要求をシグナルに変換する
 *
 * - stdin 監視（`watchStdin=true`）: 1 行 "stop" または EOF で `stopRequested()`
 * - Unix: SIGTERM / SIGINT を socketpair 経由でイベントループに届ける
 * - Windows: stdin 監視は読み取りスレッドで行う（未検証）
 */
class CliStopWatcher : public QObject
{
    Q_OBJECT

public:
    explicit CliStopWatcher(bool watchStdin, QObject* parent = nullptr);
    ~CliStopWatcher() override;

signals:
    void stopRequested();
    void lineReceived(const QString& line);

private slots:
    void onStdinReadable();
    void onSignalReadable();
    void onStdinLine(const QString& line);
    void onStdinClosed();

private:
    void requestStop();

    QSocketNotifier* m_stdinNotifier = nullptr;
    QSocketNotifier* m_signalNotifier = nullptr;
#ifdef Q_OS_UNIX
    int m_signalFds[2] = {-1, -1};
    bool m_installedSignals = false;
    struct sigaction m_prevTerm {};
    struct sigaction m_prevInt {};
#endif
    QByteArray m_stdinBuffer;
    /// 改行の無いまま上限を超えた行の残りを、行の終わりまで読み捨てている
    bool m_discardingStdinLine = false;
    bool m_emitted = false;
};

#endif // CLISTOPWATCHER_H
