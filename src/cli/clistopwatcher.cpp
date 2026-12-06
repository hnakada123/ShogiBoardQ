/// @file clistopwatcher.cpp
/// @brief 長時間コマンドの停止要求監視の実装

#include "clistopwatcher.h"

#include <QSocketNotifier>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#else
#include <QThread>
#include <iostream>
#include <string>
#endif

namespace {

/// 制御の1行の長さの上限（stop・seed・exclude の行は数KB。改行を送らない親でメモリを使い切らない）
constexpr qsizetype kMaxStdinLineBytes = 1024 * 1024;

#ifdef Q_OS_UNIX
volatile std::sig_atomic_t g_signalWriteFd = -1;

void handleUnixSignal(int)
{
    const int fd = static_cast<int>(g_signalWriteFd);
    if (fd < 0) return;
    const char byte = 1;
    const ssize_t written = ::write(fd, &byte, sizeof(byte));
    Q_UNUSED(written)
}
#else
/// Windows では stdin の非同期監視ができないため、読み取り専用スレッドで行単位に読む
class StdinReaderThread : public QThread
{
    Q_OBJECT
public:
    using QThread::QThread;
signals:
    void lineRead(const QString& line);
    void closed();
protected:
    void run() override
    {
        // 1行は上限まで（改行を送らない親でメモリを使い切らない。超えた行は行の終わりまで読み捨てる）
        std::string line;
        bool discarding = false;
        for (int ch = std::cin.get(); ch != std::char_traits<char>::eof(); ch = std::cin.get()) {
            if (ch == '\n') {
                if (!discarding) emit lineRead(QString::fromStdString(line));
                line.clear();
                discarding = false;
            } else if (!discarding) {
                if (static_cast<qsizetype>(line.size()) >= kMaxStdinLineBytes) {
                    line.clear();
                    discarding = true;
                } else {
                    line.push_back(static_cast<char>(ch));
                }
            }
        }
        if (!discarding && !line.empty()) emit lineRead(QString::fromStdString(line));
        emit closed();
    }
};
#endif

} // namespace

CliStopWatcher::CliStopWatcher(bool watchStdin, QObject* parent)
    : QObject(parent)
{
#ifdef Q_OS_UNIX
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, m_signalFds) == 0) {
        m_signalNotifier = new QSocketNotifier(m_signalFds[1], QSocketNotifier::Read, this);
        connect(m_signalNotifier, &QSocketNotifier::activated, this, &CliStopWatcher::onSignalReadable);
        g_signalWriteFd = static_cast<std::sig_atomic_t>(m_signalFds[0]);
        struct sigaction action {};
        action.sa_handler = handleUnixSignal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESTART;
        ::sigaction(SIGTERM, &action, &m_prevTerm);
        ::sigaction(SIGINT, &action, &m_prevInt);
        m_installedSignals = true;
    }
    if (watchStdin) {
        m_stdinNotifier = new QSocketNotifier(0, QSocketNotifier::Read, this);
        connect(m_stdinNotifier, &QSocketNotifier::activated, this, &CliStopWatcher::onStdinReadable);
    }
#else
    if (watchStdin) {
        // スレッドは終了時に join しない（getline でブロックしたまま）。プロセス終了で消える
        auto* reader = new StdinReaderThread();
        connect(reader, &StdinReaderThread::lineRead, this, &CliStopWatcher::onStdinLine, Qt::QueuedConnection);
        connect(reader, &StdinReaderThread::closed, this, &CliStopWatcher::onStdinClosed, Qt::QueuedConnection);
        reader->start();
    }
#endif
}

CliStopWatcher::~CliStopWatcher()
{
#ifdef Q_OS_UNIX
    if (m_installedSignals) {
        ::sigaction(SIGTERM, &m_prevTerm, nullptr);
        ::sigaction(SIGINT, &m_prevInt, nullptr);
        m_installedSignals = false;
    }
    if (g_signalWriteFd == static_cast<std::sig_atomic_t>(m_signalFds[0])) {
        g_signalWriteFd = -1;
    }
    if (m_signalNotifier) {
        m_signalNotifier->setEnabled(false);
    }
    if (m_signalFds[0] >= 0) {
        ::close(m_signalFds[0]);
        m_signalFds[0] = -1;
    }
    if (m_signalFds[1] >= 0) {
        ::close(m_signalFds[1]);
        m_signalFds[1] = -1;
    }
#endif
}

void CliStopWatcher::onStdinReadable()
{
#ifdef Q_OS_UNIX
    char buffer[256];
    const ssize_t n = ::read(0, buffer, sizeof(buffer));
    if (n <= 0) {
        if (m_stdinNotifier) m_stdinNotifier->setEnabled(false);
        onStdinClosed();
        return;
    }
    m_stdinBuffer.append(buffer, static_cast<qsizetype>(n));
    qsizetype newline = -1;
    while ((newline = m_stdinBuffer.indexOf('\n')) >= 0) {
        const QByteArray raw = m_stdinBuffer.left(newline);
        m_stdinBuffer.remove(0, newline + 1);
        if (m_discardingStdinLine) {
            m_discardingStdinLine = false;  // 長すぎた行の終わり
            continue;
        }
        onStdinLine(QString::fromUtf8(raw).trimmed());
    }
    if (m_stdinBuffer.size() > kMaxStdinLineBytes) {
        m_stdinBuffer.clear();
        m_discardingStdinLine = true;
    }
#endif
}

void CliStopWatcher::onSignalReadable()
{
#ifdef Q_OS_UNIX
    if (m_signalFds[1] >= 0) {
        char byte = 0;
        const ssize_t n = ::read(m_signalFds[1], &byte, sizeof(byte));
        Q_UNUSED(n)
    }
#endif
    requestStop();
}

void CliStopWatcher::onStdinLine(const QString& line)
{
    if (line.compare(QStringLiteral("stop"), Qt::CaseInsensitive) == 0) {
        requestStop();
    } else if (!line.isEmpty()) {
        emit lineReceived(line);
    }
}

void CliStopWatcher::onStdinClosed()
{
    // 親プロセスが終了して stdin が閉じた場合もエンジンを残さず止める
    requestStop();
}

void CliStopWatcher::requestStop()
{
    if (m_emitted) return;
    m_emitted = true;
    emit stopRequested();
}

#ifndef Q_OS_UNIX
#include "clistopwatcher.moc"
#endif
