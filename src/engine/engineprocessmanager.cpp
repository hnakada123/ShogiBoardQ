/// @file engineprocessmanager.cpp
/// @brief 将棋エンジンプロセス管理クラスの実装

#include "engineprocessmanager.h"
#include "logcategories.h"

#include <QTimer>
#include <QPointer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>

#include <algorithm>

EngineProcessManager::EngineProcessManager(QObject* parent)
    : QObject(parent)
{
    m_readMoreTimer.setSingleShot(true);
    connect(&m_readMoreTimer, &QTimer::timeout, this, &EngineProcessManager::onReadyReadStdout);
}

EngineProcessManager::~EngineProcessManager()
{
    stopProcessAsyncInternal(false);
}

bool EngineProcessManager::isRunning() const
{
    return m_process && m_process->state() == QProcess::Running;
}

bool EngineProcessManager::sendCommand(const QString& command)
{
    if (!m_process || m_process->state() != QProcess::Running) {
        qCWarning(lcEngine) << logPrefix() << "プロセス未準備、コマンド無視:" << command;
        return false;
    }
    // USI のコマンドは1行。改行や NUL を含む文字列（設定の値・コンソールへの貼り付け）は、
    // 別のコマンドとして読まれたり切り詰められたりするため送らない（セキュリティ監査の多層防御）
    if (command.contains(QLatin1Char('\n')) || command.contains(QLatin1Char('\r'))
        || command.contains(QChar(u'\0'))) {
        qCWarning(lcEngine) << logPrefix() << "改行またはNULを含むコマンドは送らない:" << command;
        return false;
    }

    if (m_process->write((command + "\n").toUtf8()) == -1) {
        qCWarning(lcEngine) << logPrefix() << "コマンド送信失敗:" << command;
        return false;
    }

    emit commandSent(command);
    qCDebug(lcEngine).nospace() << logPrefix() << " 送信: " << command;
    return true;
}

void EngineProcessManager::setLogIdentity(const QString& engineTag,
                                          const QString& sideTag,
                                          const QString& engineName)
{
    m_logEngineTag = engineTag;
    m_logSideTag = sideTag;
    m_logEngineName = engineName;
}

QString EngineProcessManager::logPrefix() const
{
    QString head = QStringLiteral("[") + (m_logEngineTag.isEmpty() ? QStringLiteral("E?") : m_logEngineTag);
    if (!m_logSideTag.isEmpty()) head += QLatin1Char('/') + m_logSideTag;
    head += QLatin1Char(']');
    if (!m_logEngineName.isEmpty()) head += QLatin1Char(' ') + m_logEngineName;
    return head;
}

void EngineProcessManager::onReadyReadStdout()
{
    if (!m_process) return;
    QPointer<EngineProcessManager> guard(this);
    int processedLines = 0;
    while (m_process && processedLines < kMaxLinesPerChunk) {
        if (!m_process->canReadLine()) {
            // 改行の無いまま上限を超えたら、行の終わりまで読み捨てる
            if (m_process->bytesAvailable() > kMaxLineBytes) {
                if (!m_discardingLongLine) {
                    qCWarning(lcEngine).nospace() << logPrefix() << " 受信: 1行が長すぎるので読み捨てます";
                }
                m_process->skip(m_process->bytesAvailable());
                m_discardingLongLine = true;
            }
            break;
        }
        const QByteArray raw = m_process->readLine(kMaxLineBytes + 2);
        ++processedLines;
        const bool complete = raw.endsWith('\n');
        if (m_discardingLongLine || (!complete && raw.size() > kMaxLineBytes)) {
            if (!m_discardingLongLine) {
                qCWarning(lcEngine).nospace() << logPrefix() << " 受信: 1行が長すぎるので読み捨てます";
            }
            m_discardingLongLine = !complete;
            continue;
        }
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty()) continue;
        qCDebug(lcEngine).nospace() << logPrefix() << " 受信: " << line;
        emit dataReceived(line);
        if (!guard) return;
    }
    scheduleMoreReading();
}

void EngineProcessManager::onReadyReadStderr()
{
    if (!m_process) return;
    constexpr qint64 kMaxStderrLineBytes = 16 * 1024;
    constexpr qint64 kMaxStderrBytesPerTurn = 64 * 1024;
    QStringList lines;
    m_process->setReadChannel(QProcess::StandardError);
    qint64 bytesRead = 0;
    int lineCount = 0;
    while (m_process->bytesAvailable() > 0 && lineCount < kMaxLinesPerChunk && bytesRead < kMaxStderrBytesPerTurn) {
        if (!m_process->canReadLine()) {
            const qint64 avail = m_process->bytesAvailable();
            const QByteArray chunk = m_process->read(std::min<qint64>(avail, kMaxStderrLineBytes));
            bytesRead += chunk.size();
            if (avail > kMaxStderrLineBytes) {
                m_process->skip(avail - chunk.size());
            }
            const QString line = QString::fromUtf8(chunk).trimmed();
            if (!line.isEmpty()) lines.append(line);
            ++lineCount;
            break;
        }
        const QByteArray raw = m_process->readLine(kMaxStderrLineBytes + 2);
        bytesRead += raw.size();
        ++lineCount;
        const bool complete = raw.endsWith('\n');
        if (!complete && raw.size() > kMaxStderrLineBytes) {
            if (m_process->bytesAvailable() > 0) m_process->skip(m_process->bytesAvailable());
            break;
        }
        const QString line = QString::fromUtf8(raw).trimmed();
        if (!line.isEmpty()) lines.append(line);
    }
    if (m_process->bytesAvailable() > 0) {
        m_process->skip(m_process->bytesAvailable());
    }
    m_process->setReadChannel(QProcess::StandardOutput);

    QPointer<EngineProcessManager> guard(this);
    for (const QString& line : std::as_const(lines)) {
        qCDebug(lcEngine).nospace() << logPrefix() << " stderr: " << line;
        emit stderrReceived(line);
        if (!guard || !m_process) return;
    }
}

void EngineProcessManager::onProcessError(QProcess::ProcessError error)
{
    QString errorMessage;

    switch (error) {
    case QProcess::FailedToStart:
        errorMessage = tr("The process failed to start.");
        qCCritical(lcEngine) << logPrefix() << errorMessage << "engine=" << QFileInfo(m_currentEnginePath).fileName();
        break;
    case QProcess::Crashed:
        errorMessage = tr("The process crashed.");
        qCCritical(lcEngine) << logPrefix() << errorMessage;
        break;
    case QProcess::Timedout:
        errorMessage = tr("The process timed out.");
        qCWarning(lcEngine) << logPrefix() << errorMessage;
        break;
    case QProcess::WriteError:
        errorMessage = tr("An error occurred while writing data.");
        qCWarning(lcEngine) << logPrefix() << errorMessage;
        break;
    case QProcess::ReadError:
        errorMessage = tr("An error occurred while reading data.");
        qCWarning(lcEngine) << logPrefix() << errorMessage;
        break;
    case QProcess::UnknownError:
    default:
        errorMessage = tr("An unknown error occurred.");
        qCWarning(lcEngine) << logPrefix() << errorMessage;
        break;
    }

    emit processError(error, errorMessage);
}

void EngineProcessManager::onProcessFinished(int exitCode, QProcess::ExitStatus status)
{
    Q_UNUSED(exitCode)
    Q_UNUSED(status)
    // 手放したプロセスは切り離してあるので、ここに来るのは手放す前に終わったとき。
    // 最終行の受信スロットが stopProcessAsync() を呼んで正常終了させた場合は processExited を出さない
    QPointer<EngineProcessManager> guard(this);
    const QProcess* finishedProc = m_process.get();
    if (finishedProc) {
        constexpr int kMaxFinishedLines = 4096;
        constexpr qint64 kMaxFinishedBytes = 2 * 1024 * 1024;
        int drainedLines = 0;
        qint64 drainedBytes = 0;
        while (m_process && m_process.get() == finishedProc && m_process->bytesAvailable() > 0
               && drainedLines < kMaxFinishedLines && drainedBytes < kMaxFinishedBytes) {
            const QByteArray raw = m_process->readLine(kMaxLineBytes + 2);
            if (raw.isEmpty()) break;
            drainedBytes += raw.size();
            ++drainedLines;
            const bool complete = raw.endsWith('\n');
            if (m_discardingLongLine || (!complete && raw.size() > kMaxLineBytes)) {
                m_discardingLongLine = !complete;
                continue;
            }
            const QString trimmed = QString::fromUtf8(raw).trimmed();
            if (trimmed.isEmpty()) continue;
            emit dataReceived(trimmed);
            if (!guard || m_process.get() != finishedProc) return;
        }
        if (m_process && m_process.get() == finishedProc && m_process->bytesAvailable() > 0) {
            m_process->skip(m_process->bytesAvailable());
        }
    }
    if (guard && m_process.get() == finishedProc) emit processExited();
}

void EngineProcessManager::scheduleMoreReading()
{
    if (m_process && m_process->canReadLine() && !m_readMoreTimer.isActive()) {
        m_readMoreTimer.start(0);
    }
}

// ============================================================
// エンジンプロセスの非同期起動・終了
// ============================================================

namespace {
constexpr char kRetiringObjectName[] = "retiringEngineProcess";

// 呼出元の破棄後もquit→terminate→killをイベント駆動で完了させる。
class RetiringEngineProcess : public QObject
{
public:
    explicit RetiringEngineProcess(QProcess* process)
        : QObject(QCoreApplication::instance()), m_process(process)
    {
        setObjectName(QLatin1String(kRetiringObjectName));
        m_process->setParent(this);
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &RetiringEngineProcess::advance);
        connect(m_process, &QProcess::finished, this, &QObject::deleteLater);
        connect(m_process, &QProcess::readyReadStandardOutput, this, &RetiringEngineProcess::drain);
        connect(m_process, &QProcess::readyReadStandardError, this, &RetiringEngineProcess::drain);
        if (m_process->state() == QProcess::NotRunning) deleteLater();
        else m_timer.start(3000);
    }
private:
    void drain()
    {
        m_process->setReadChannel(QProcess::StandardOutput);
        if (m_process->bytesAvailable() > 0) m_process->skip(m_process->bytesAvailable());
        m_process->setReadChannel(QProcess::StandardError);
        if (m_process->bytesAvailable() > 0) m_process->skip(m_process->bytesAvailable());
        m_process->setReadChannel(QProcess::StandardOutput);
    }
    void advance()
    {
        if (m_process->state() == QProcess::NotRunning) { deleteLater(); return; }
        if (m_terminated) m_process->kill();
        else { m_terminated = true; m_process->terminate(); }
        m_timer.start(1000);
    }
    QProcess* m_process;
    QTimer m_timer;
    bool m_terminated = false;
};
}

bool EngineProcessManager::startProcessAsync(const QString& engineFile)
{
    if (engineFile.isEmpty() || !QFileInfo(engineFile).isFile() || !QFileInfo(engineFile).isExecutable()) {
        emit processError(QProcess::FailedToStart,
                          tr("Failed to start engine: %1").arg(QFileInfo(engineFile).fileName()));
        return false;
    }
    stopProcessAsync();
    m_currentEnginePath = engineFile;
    m_process = std::make_unique<QProcess>();
    m_process->setWorkingDirectory(QFileInfo(engineFile).absolutePath());
    connect(m_process.get(), &QProcess::started, this, &EngineProcessManager::processStarted);
    connect(m_process.get(), &QProcess::readyReadStandardOutput, this, &EngineProcessManager::onReadyReadStdout);
    connect(m_process.get(), &QProcess::readyReadStandardError, this, &EngineProcessManager::onReadyReadStderr);
    connect(m_process.get(), &QProcess::errorOccurred, this, &EngineProcessManager::onProcessError);
    connect(m_process.get(), &QProcess::finished, this, &EngineProcessManager::onProcessFinished);
    m_process->start(engineFile, {}, QIODevice::ReadWrite);
    return true;
}

void EngineProcessManager::waitForRetiredProcesses(int msecs)
{
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) return;
    QElapsedTimer elapsed;
    elapsed.start();
    const auto retiring = app->findChildren<QObject*>(QLatin1String(kRetiringObjectName), Qt::FindDirectChildrenOnly);
    for (QObject* holder : retiring) {
        QProcess* process = holder->findChild<QProcess*>(QString(), Qt::FindDirectChildrenOnly);
        if (!process || process->state() == QProcess::NotRunning) continue;
        const int left = static_cast<int>(std::max<qint64>(0, msecs - elapsed.elapsed()));
        if (process->bytesToWrite() > 0) process->waitForBytesWritten(left);
        process->waitForFinished(static_cast<int>(std::max<qint64>(0, msecs - elapsed.elapsed())));
    }
}

void EngineProcessManager::stopProcessAsync()
{
    stopProcessAsyncInternal(true);
}

void EngineProcessManager::stopProcessAsyncInternal(bool emitCommandSent)
{
    m_readMoreTimer.stop();
    m_discardingLongLine = false;
    if (!m_process) return;
    auto* process = m_process.release();
    disconnect(process, nullptr, this, nullptr);
    const bool quitSent = process->state() == QProcess::Running && process->write("quit\n") != -1;
    new RetiringEngineProcess(process);
    m_currentEnginePath.clear();
    if (quitSent) {
        qCDebug(lcEngine).nospace() << logPrefix() << " 送信: quit";
        if (emitCommandSent) emit commandSent(QStringLiteral("quit"));
    }
}
