/// @file peerprocess.cpp
/// @brief 通信プロセスの起動・停止と非同期の IPC の実装

#include "peerprocess.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QProcessEnvironment>
#include <QTimer>

#include "executabledirectory.h"
#include "logcategories.h"
#include "peerconfinement.h"
#include "peeripc.h"

namespace {

constexpr qsizetype kMaxStderrBytes = 64 * 1024;
constexpr qsizetype kMaxStdoutBufferBytes = 4 * PeerIpc::kMaxMessageBytes;
constexpr int kMaxMessagesPerTurn = 64;
constexpr qsizetype kCompactThreshold = 64 * 1024;
constexpr int kStopStepMs = 2000;
/// hello の応答が来るまでの上限（権限の制限は起動直後に掛けるので短い）
constexpr int kHelloTimeoutMs = 10000;

/// 世代は起動ごとに増やす（前のプロセスの残りの応答を捨てる）
quint64 nextGeneration()
{
    static quint64 generation = 0;
    return ++generation;
}

/// 権限の制限の結果として必須のもの（protocol/ipc.md 3章）
bool sandboxIsApplied(const PeerIpc::Sandbox& sandbox, PeerConfinement::Reach reach)
{
    if (!sandbox.applied) return false;
    // OS ごとの必須の仕組み（Linux と macOS は通信プロセスが自分で掛け、Windows は起動のときに掛けたものを通信プロセスが確かめる）。
    // 起動の条件で決まるもの（loopback・同じ LAN へ出られないこと）も照らす
    const QStringList required = PeerConfinement::requiredMechanisms(reach);
    if (required.isEmpty()) return false;
    for (const QString& name : required) {
        if (!sandbox.mechanisms.contains(name)) return false;
    }
    return true;
}

/// 権限の制限に失敗したときの診断（標準エラーの最初の行）。印字できる ASCII だけを、短く残す。
/// 知らせの文に添えるので、アプリの文と読み違えるような任意の文を通さない
QString diagnosticLine(const QByteArray& stderrText)
{
    QString line;
    for (const char c : stderrText) {
        if (c == '\n' || line.size() >= 200) break;
        if (c >= 0x20 && c <= 0x7e) line.append(QLatin1Char(c));
    }
    return line.trimmed();
}

} // namespace

PeerProcess::PeerProcess(QObject* parent)
    : QObject(parent)
    , m_helloTimer(new QTimer(this))
    , m_stopTimer(new QTimer(this))
{
    m_helloTimer->setSingleShot(true);
    m_stopTimer->setSingleShot(true);
    connect(m_helloTimer, &QTimer::timeout, this, &PeerProcess::onHelloTimeout);
    connect(m_stopTimer, &QTimer::timeout, this, &PeerProcess::onStopTimeout);
}

PeerProcess::~PeerProcess()
{
    if (m_process) {
        // 親が終わると通信プロセスも終わる（標準入力の終端・PR_SET_PDEATHSIG・kqueue の見張り・ジョブ）。知らせを受けずに止める
        m_process->disconnect(this);
        m_process->kill();
    }
}

const PeerIpc::Sandbox& PeerProcess::sandbox() const
{
    if (const auto* ready = std::get_if<ReadyPhase>(&m_phase)) return ready->sandbox;
    static const PeerIpc::Sandbox empty;
    return empty;
}

bool PeerProcess::isFailed() const
{
    const auto* stopping = std::get_if<StoppingPhase>(&m_phase);
    return stopping && stopping->failed;
}

void PeerProcess::emitStartupFailure(Failure failure, const QString& detail)
{
    qCWarning(lcGame) << "P2P peer process failed:" << failure;
    m_phase = NotRunningPhase{};
    const QPointer<PeerProcess> self(this);
    emit failed(failure, detail);
    if (self) emit stopped();
}

QString PeerProcess::executablePath()
{
#ifdef SBQ_ENABLE_P2P_PEER_OVERRIDE
    // 開発用の差し替えは明示的な CMake オプション（ENABLE_P2P_PEER_OVERRIDE=ON・非 Release）でのみ有効（L6）
    const QString overridePath = qEnvironmentVariable("SHOGIBOARDQ_PEER_EXECUTABLE");
    if (!overridePath.isEmpty()) return QFileInfo(overridePath).absoluteFilePath();
#endif
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("shogiboardq-peer.exe");
#else
    const QString name = QStringLiteral("shogiboardq-peer");
#endif
    // パッケージの /usr/bin/ShogiBoardQ のようなリンクから起動しても、本体の横の通信プロセスを使う
    return QDir(ExecutableDirectory::path()).filePath(name);
}

void PeerProcess::start(PeerConfinement::Reach reach, bool relayOnly)
{
    if (!std::holds_alternative<NotRunningPhase>(m_phase)) return;
    if (!PeerConfinement::isSupported()) {
        // 権限の制限を確かめた OS だけで使う
        emitStartupFailure(Failure::UnsupportedOs, QString());
        return;
    }
    const QString path = executablePath();
    if (!QFileInfo(path).isExecutable()) {
        emitStartupFailure(Failure::NotFound, path);
        return;
    }
    m_buffer.clear();
    m_bufferOffset = 0;
    m_drainScheduled = false;
    m_stderr.clear();
    m_pending.clear();
    m_generation = nextGeneration();
    m_nextRequestId = 1;

    m_process = new QProcess(this);
    m_process->setProgram(path);
    m_process->setArguments({});
    // 環境変数と標準入出力以外のハンドル・記述子を引き継がず、OS ごとの権限の制限を掛けて起動する
    QString confinementError;
    m_confinement = PeerConfinement::apply(m_process, path, reach, &confinementError, relayOnly);
    if (!m_confinement) {
        // 制限なしでは起動しない
        resetProcess();
        emitStartupFailure(Failure::SandboxFailed, confinementError);
        return;
    }
    connect(m_process, &QProcess::readyReadStandardOutput, this, &PeerProcess::onReadyReadStdout);
    connect(m_process, &QProcess::readyReadStandardError, this, &PeerProcess::onReadyReadStderr);
    connect(m_process, &QProcess::finished, this, &PeerProcess::onFinished);
    connect(m_process, &QProcess::errorOccurred, this, &PeerProcess::onErrorOccurred);
    m_phase = StartingPhase{reach, 0};
    m_process->start(QIODevice::ReadWrite);

    if (auto* starting = std::get_if<StartingPhase>(&m_phase)) {
        starting->helloRequestId = send(PeerIpc::Requests::hello(QStringLiteral(APP_VERSION)));
        m_helloTimer->start(kHelloTimeoutMs);
    }
}

void PeerProcess::stop()
{
    if (!m_process || std::holds_alternative<StoppingPhase>(m_phase)) return;
    m_helloTimer->stop();
    if (std::holds_alternative<ReadyPhase>(m_phase)) send(PeerIpc::Requests::shutdown());
    m_phase = StoppingPhase{StopStep::Graceful, false};
    m_process->closeWriteChannel();
    m_stopTimer->start(kStopStepMs);
}

void PeerProcess::waitForExit(int msecs)
{
    if (!m_process || m_process->state() == QProcess::NotRunning) return;
    QProcess* process = m_process;
    QElapsedTimer timer;
    timer.start();
    while (process->bytesToWrite() > 0 && timer.elapsed() < msecs) {
        if (!process->waitForBytesWritten(static_cast<int>(msecs - timer.elapsed()))) break;
    }
    // 終わると onFinished で m_process を外す（QProcess は deleteLater なので、ここで使い終えるまで残る）
    const qint64 left = msecs - timer.elapsed();
    if (left > 0 && process->state() != QProcess::NotRunning) process->waitForFinished(static_cast<int>(left));
}

void PeerProcess::onHelloTimeout()
{
    if (!m_process || !std::holds_alternative<StartingPhase>(m_phase)) return;
    fail(Failure::HelloMismatch, QStringLiteral("no hello response"));
}

void PeerProcess::onStopTimeout()
{
    auto* stopping = std::get_if<StoppingPhase>(&m_phase);
    if (!m_process || !stopping) return;
    if (stopping->step == StopStep::Graceful) {
#ifdef Q_OS_WIN
        // Windows の terminate はウィンドウへの WM_CLOSE で、ウィンドウを持たない通信プロセスには効かない。待たずに止める
        stopping->step = StopStep::Killed;
        m_process->kill();
#else
        stopping->step = StopStep::Terminated;
        m_process->terminate();
        m_stopTimer->start(kStopStepMs);
#endif
    } else if (stopping->step == StopStep::Terminated) {
        stopping->step = StopStep::Killed;
        m_process->kill();
    }
}

quint64 PeerProcess::request(const PeerIpc::Request& request, ReplyCallback onReply, ErrorCallback onError)
{
    if (!std::holds_alternative<ReadyPhase>(m_phase)) return 0;
    return send(request, std::move(onReply), std::move(onError));
}

void PeerProcess::clearCallbacks()
{
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
        it.value().onReply = {};
        it.value().onError = {};
    }
}

quint64 PeerProcess::send(const PeerIpc::Request& request, ReplyCallback onReply, ErrorCallback onError)
{
    if (!m_process) return 0;
    const quint64 id = m_nextRequestId++;
    const QByteArray bytes = PeerIpc::encodeRequest(m_generation, id, request);
    // 上限を超える要求は送らない
    if (bytes.isEmpty()) return 0;
    m_pending.insert(id, PendingRequest{request.method, std::move(onReply), std::move(onError)});
    m_process->write(bytes);
    return id;
}

void PeerProcess::onReadyReadStdout()
{
    if (!m_process || isFailed()) return;
    if (m_bufferOffset > 0) {
        if (m_bufferOffset >= m_buffer.size()) {
            m_buffer.clear();
        } else {
            m_buffer.remove(0, m_bufferOffset);
        }
        m_bufferOffset = 0;
    }
    const qsizetype room = kMaxStdoutBufferBytes - m_buffer.size();
    if (room > 0) {
        m_process->setReadChannel(QProcess::StandardOutput);
        const QByteArray chunk = m_process->read(room);
        if (!chunk.isEmpty()) m_buffer.append(chunk);
    }
    drainStdout();
}

void PeerProcess::onDrainStdout()
{
    m_drainScheduled = false;
    onReadyReadStdout();
}

void PeerProcess::drainStdout()
{
    if (!m_process || isFailed()) return;
    // 知らせの受け手がイベントループを回すと、その間にこのオブジェクトが消えることがある（受け手は待たない知らせを
    // 使うが、念のため）。消えた後と、違反で失敗した後は、残りを読まない
    const QPointer<PeerProcess> self(this);
    int processed = 0;
    bool morePending = false;
    while (m_process && !isFailed()) {
        if (processed >= kMaxMessagesPerTurn) {
            morePending = (m_buffer.size() - m_bufferOffset) >= 4;
            break;
        }
        QByteArray json;
        const PeerIpc::Framing framing = PeerIpc::takeMessage(m_buffer, m_bufferOffset, &json);
        if (framing == PeerIpc::Framing::Incomplete) {
            if (m_buffer.size() - m_bufferOffset >= kMaxStdoutBufferBytes) {
                fail(Failure::ProtocolViolation, QStringLiteral("stdout buffer limit exceeded"));
                return;
            }
            break;
        }
        if (framing == PeerIpc::Framing::Violation) {
            fail(Failure::ProtocolViolation, QStringLiteral("message length out of range"));
            return;
        }
        ++processed;
        handleMessage(json);
        if (!self) return;
    }
    if (!self) return;
    if (m_bufferOffset >= m_buffer.size()) {
        m_buffer.clear();
        m_bufferOffset = 0;
    } else if (m_bufferOffset >= kCompactThreshold && m_bufferOffset * 2 >= m_buffer.size()) {
        m_buffer.remove(0, m_bufferOffset);
        m_bufferOffset = 0;
    }
    if (m_process && !isFailed()) {
        m_process->setReadChannel(QProcess::StandardOutput);
        if (m_process->bytesAvailable() > 0) morePending = true;
    }
    if (morePending && m_process && !isFailed() && !m_drainScheduled) {
        m_drainScheduled = true;
        QMetaObject::invokeMethod(this, &PeerProcess::onDrainStdout, Qt::QueuedConnection);
    }
}

void PeerProcess::handleMessage(const QByteArray& json)
{
    if (isFailed()) return;
    QString error;
    const std::optional<PeerIpc::Incoming> in = PeerIpc::parse(json, &error);
    if (!in) {
        fail(Failure::ProtocolViolation, error);
        return;
    }
    // 古いプロセスの残りは捨てる
    if (in->generation != m_generation) return;

    if (in->kind == PeerIpc::Incoming::Kind::Notification) {
        if (!std::holds_alternative<ReadyPhase>(m_phase) && !std::holds_alternative<StoppingPhase>(m_phase)) {
            fail(Failure::ProtocolViolation, QStringLiteral("notification before hello"));
            return;
        }
        const std::optional<PeerIpc::Notification> notification = PeerIpc::readNotification(in->notification, in->body);
        if (!notification) {
            fail(Failure::ProtocolViolation, QStringLiteral("malformed notification %1").arg(in->notification));
            return;
        }
        emit notified(*notification);
        return;
    }

    // 送っていない・応答済みの要求への応答はすべてプロトコル違反として扱う（L4）
    if (in->requestId == 0 || in->requestId >= m_nextRequestId) {
        fail(Failure::ProtocolViolation, QStringLiteral("response to unknown request"));
        return;
    }
    const auto it = m_pending.find(in->requestId);
    if (it == m_pending.end()) {
        fail(Failure::ProtocolViolation, QStringLiteral("duplicate response for request %1").arg(in->requestId));
        return;
    }
    PendingRequest pending = std::move(it.value());
    m_pending.erase(it);

    if (in->kind == PeerIpc::Incoming::Kind::Error) {
        if (const auto* starting = std::get_if<StartingPhase>(&m_phase);
            starting && in->requestId == starting->helloRequestId) {
            fail(Failure::HelloMismatch, in->errorCode);
            return;
        }
        qCInfo(lcGame) << "P2P request failed:" << PeerIpc::methodName(pending.method) << in->errorCode;
        if (pending.onError) pending.onError(in->errorCode);
        return;
    }
    const std::optional<PeerIpc::Reply> reply = PeerIpc::readReply(pending.method, in->body);
    if (!reply) {
        fail(Failure::ProtocolViolation,
             QStringLiteral("malformed result of %1").arg(PeerIpc::methodName(pending.method)));
        return;
    }
    if (const auto* hello = std::get_if<PeerIpc::Hello>(&*reply)) {
        m_helloTimer->stop();
        const auto* starting = std::get_if<StartingPhase>(&m_phase);
        if (!starting) {
            fail(Failure::ProtocolViolation, QStringLiteral("unexpected hello response"));
            return;
        }
        if (!sandboxIsApplied(hello->sandbox, starting->reach)) {
            fail(Failure::SandboxFailed, QStringLiteral("sandbox not applied"));
            return;
        }
        m_phase = ReadyPhase{hello->sandbox};
        qCInfo(lcGame) << "P2P peer process ready, generation" << m_generation;
        emit ready();
        return;
    }
    if (pending.onReply) pending.onReply(*reply);
}

void PeerProcess::onReadyReadStderr()
{
    if (!m_process) return;
    // readAllStandardError() の無制限確保を避け、上限到達後は skip() で破棄する（H9）
    m_process->setReadChannel(QProcess::StandardError);
    const qsizetype room = kMaxStderrBytes - m_stderr.size();
    if (room > 0) {
        m_stderr.append(m_process->read(room));
    }
    while (m_process->bytesAvailable() > 0) {
        if (m_process->skip(64 * 1024) <= 0) break;
    }
    m_process->setReadChannel(QProcess::StandardOutput);
}

void PeerProcess::onFinished(int exitCode, QProcess::ExitStatus status)
{
    m_helloTimer->stop();
    m_stopTimer->stop();
    const QPointer<PeerProcess> self(this);
    if (!std::holds_alternative<StoppingPhase>(m_phase)) {
        // 権限の制限の失敗（終了コード 3）とみなすのは、hello に答える前だけ（制限は外部の入力を読む前に掛ける）
        if (status == QProcess::NormalExit && exitCode == 3 && std::holds_alternative<StartingPhase>(m_phase)) {
            fail(Failure::SandboxFailed, diagnosticLine(m_stderr));
        } else {
            fail(Failure::Crashed, QStringLiteral("exit code %1").arg(exitCode));
        }
        if (!self) return;
    }
    resetProcess();
    m_phase = NotRunningPhase{};
    emit stopped();
}

void PeerProcess::onErrorOccurred(QProcess::ProcessError error)
{
    if (error == QProcess::FailedToStart) {
        m_helloTimer->stop();
        m_stopTimer->stop();
        const QPointer<PeerProcess> self(this);
#ifdef Q_OS_WIN
        // 実行ファイルがあるのに起動できないのは、権限の制限（AppContainer・ジョブ）を付けてプロセスを作れなかったとき
        if (QFileInfo(executablePath()).isExecutable()) {
            fail(Failure::SandboxFailed, QStringLiteral("the confined process could not be created"));
        } else {
            fail(Failure::NotFound, executablePath());
        }
#else
        fail(Failure::NotFound, executablePath());
#endif
        if (!self) return;
        resetProcess();
        m_phase = NotRunningPhase{};
        emit stopped();
    }
}

void PeerProcess::fail(Failure failure, const QString& detail)
{
    if (isFailed()) return;
    m_helloTimer->stop();
    m_stopTimer->stop();
    qCWarning(lcGame) << "P2P peer process failed:" << failure;
    m_pending.clear();
    m_phase = StoppingPhase{StopStep::Killed, true};
    if (m_process && m_process->state() != QProcess::NotRunning) {
        // 違反・失敗したプロセスは使わない。終わるのを待たない
        m_process->kill();
    }
    emit failed(failure, detail);
}

void PeerProcess::resetProcess()
{
    if (!m_process) return;
    m_process->disconnect(this);
    m_process->deleteLater();
    m_process = nullptr;
    m_buffer.clear();
    m_bufferOffset = 0;
    m_drainScheduled = false;
    // プロセスが終わった後に手放す（Windows では、ジョブを閉じると動いている通信プロセスが終わる）
    m_confinement.reset();
}
