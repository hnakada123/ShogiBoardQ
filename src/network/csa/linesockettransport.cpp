/// @file linesockettransport.cpp
/// @brief 改行区切りTCP/TLSソケットトランスポートの実装

#include <QtGlobal>
#if defined(Q_OS_WIN)
#include <winsock2.h>
#include <mstcpip.h>
#else
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif

#include "csatypes.h"
#include "linesockettransport.h"
#include "logcategories.h"
#include "securememory.h"

#include <QMetaObject>
#include <QScopedValueRollback>

LineSocketTransport::LineSocketTransport(QObject* parent)
    : QObject(parent)
    , m_connectTimer(new QTimer(this))
{
    m_connectTimer->setSingleShot(true);
    connect(m_connectTimer, &QTimer::timeout,
            this, &LineSocketTransport::onConnectTimeout);
}

LineSocketTransport::~LineSocketTransport()
{
    abortSilently();
}

QSslSocket* LineSocketTransport::ensureSocket()
{
    if (m_socket) return m_socket;
    m_socket = new QSslSocket(this);
    m_socket->setReadBufferSize(kMaxLineBytes + 1);
    m_socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
    m_socket->setProtocol(QSsl::TlsV1_2OrLater);

    connect(m_socket, &QSslSocket::encrypted,
            this, &LineSocketTransport::onSocketConnected);
    connect(m_socket, &QTcpSocket::connected,
            this, &LineSocketTransport::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected,
            this, &LineSocketTransport::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::errorOccurred,
            this, &LineSocketTransport::onSocketError);
    // 受信行の配送は readyRead の外で行い、コールバック内から安全に切断できるようにする
    connect(m_socket, &QTcpSocket::readyRead,
            this, &LineSocketTransport::onReadyRead, Qt::QueuedConnection);
    return m_socket;
}

void LineSocketTransport::clearReceiveBuffer()
{
    m_receiveBuffer.clear();
    m_receiveOffset = 0;
}

bool LineSocketTransport::containsInvalidLineChars(QStringView line)
{
    return Csa::containsInvalidLineChars(line);
}

void LineSocketTransport::connectToHost(const QString& host, quint16 port, bool useTls)
{
    QSslSocket* socket = ensureSocket();
    if (socket->state() != QAbstractSocket::UnconnectedState) {
        abortSilently();
    } else {
        m_connectTimer->stop();
        clearReceiveBuffer();
        m_consecutiveEmptyLines = 0;
    }
    m_useTls = useTls;

    m_connectTimer->start(m_connectTimeoutMs);
    if (m_useTls) {
        socket->connectToHostEncrypted(host, port);
    } else {
        socket->connectToHost(host, port);
    }
}

void LineSocketTransport::closeGracefully()
{
    m_connectTimer->stop();
    if (m_socket && m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->disconnectFromHost();
    }
}

void LineSocketTransport::abortSilently()
{
    m_connectTimer->stop();
    clearReceiveBuffer();
    m_consecutiveEmptyLines = 0;
    if (!m_socket || m_socket->state() == QAbstractSocket::UnconnectedState) {
        return;
    }
    const QScopedValueRollback<bool> suppress(m_suppressSignals, true);
    m_socket->abort();
}

LineSocketTransport::WriteError LineSocketTransport::writeLine(const QString& line)
{
    if (containsInvalidLineChars(line)) {
        return WriteError::InvalidLineChars;
    }
    if (!isConnected()) {
        return WriteError::NotConnected;
    }
    if (m_useTls && !m_socket->isEncrypted()) {
        return WriteError::NotEncrypted;
    }

    QByteArray payload = line.toUtf8();
    payload.append('\n');
    const qint64 written = m_socket->write(payload);
    // LOGIN パスワード等がヒープに残らないよう送信直後に消去する
    SecureMemory::wipe(payload);
    if (written == -1) {
        qCWarning(lcNetwork) << "LineSocketTransport write failed:" << m_socket->errorString();
        return WriteError::SocketWriteFailed;
    }
    if (!m_socket->flush()) {
        qCWarning(lcNetwork) << "LineSocketTransport flush failed:" << m_socket->errorString();
    }
    return WriteError::None;
}

bool LineSocketTransport::isConnected() const
{
    return m_socket && m_socket->state() == QAbstractSocket::ConnectedState;
}

bool LineSocketTransport::isEncrypted() const
{
    return m_socket && m_socket->isEncrypted();
}

void LineSocketTransport::setConnectTimeoutMs(int timeoutMs)
{
    m_connectTimeoutMs = qMax(1, timeoutMs);
}

QSslConfiguration LineSocketTransport::sslConfiguration() const
{
    if (m_socket) return m_socket->sslConfiguration();
    QSslConfiguration config = QSslConfiguration::defaultConfiguration();
    config.setPeerVerifyMode(QSslSocket::VerifyPeer);
    config.setProtocol(QSsl::TlsV1_2OrLater);
    return config;
}

void LineSocketTransport::setSslConfiguration(const QSslConfiguration& config)
{
    ensureSocket()->setSslConfiguration(config);
}

void LineSocketTransport::setPeerVerifyName(const QString& name)
{
    ensureSocket()->setPeerVerifyName(name);
}

QString LineSocketTransport::lastErrorString() const
{
    return m_socket ? m_socket->errorString() : QString();
}

void LineSocketTransport::onSocketConnected()
{
    // TLS 時は証明書検証・ハンドシェイク完了（encrypted）まで接続完了としない
    if (m_useTls && !m_socket->isEncrypted()) {
        return;
    }
    m_connectTimer->stop();
    applySocketOptions();
    emit connected();
}

void LineSocketTransport::onSocketDisconnected()
{
    if (m_suppressSignals) {
        return;
    }
    // abortSilently 直後に再接続した場合、古い切断通知を無視する
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        return;
    }
    m_connectTimer->stop();
    clearReceiveBuffer();
    m_consecutiveEmptyLines = 0;
    emit disconnected();
}

void LineSocketTransport::onSocketError(QAbstractSocket::SocketError error)
{
    if (m_suppressSignals) {
        return;
    }
    m_connectTimer->stop();
    clearReceiveBuffer();
    m_consecutiveEmptyLines = 0;
    emit transportError(error, m_socket->errorString());
}

void LineSocketTransport::onReadyRead()
{
    // 行処理の中でモーダルなイベントループが開いた場合の再入を防ぐ（セキュリティ監査 V1）
    if (m_processingInput || !m_socket) {
        return;
    }
    const QScopedValueRollback<bool> processing(m_processingInput, true);

    const auto compactIfNeeded = [this]() {
        if (m_receiveOffset == 0) return;
        if (m_receiveOffset >= m_receiveBuffer.size()) {
            m_receiveBuffer.resize(0);
            m_receiveOffset = 0;
        } else if (m_receiveOffset >= 4096) {
            m_receiveBuffer.remove(0, m_receiveOffset);
            m_receiveOffset = 0;
        }
    };

    int linesThisTurn = 0;
    for (;;) {
        qsizetype newlineIndex = -1;
        while ((newlineIndex = m_receiveBuffer.indexOf('\n', m_receiveOffset)) >= 0) {
            const qsizetype lineLen = newlineIndex - m_receiveOffset;
            if (lineLen > kMaxLineBytes) {
                rejectOversizedInput();
                return;
            }
            QByteArray bytes = m_receiveBuffer.mid(m_receiveOffset, lineLen);
            m_receiveOffset = newlineIndex + 1;
            if (bytes.endsWith('\r')) {
                bytes.chop(1);
            }
            // 行の途中の CR や制御文字は空白にする（セキュリティ監査 S9）
            for (char& byte : bytes) {
                const auto u = static_cast<unsigned char>(byte);
                if ((u < 0x20 && byte != '\t') || u == 0x7F) {
                    byte = ' ';
                }
            }
            if (bytes.isEmpty()) {
                // 空行（キープアライブ）の連続連打でイベントループを占有させない
                if (++m_consecutiveEmptyLines > kMaxConsecutiveEmptyLines) {
                    rejectOversizedInput();
                    return;
                }
                if (++linesThisTurn >= kMaxLinesPerTurn) {
                    compactIfNeeded();
                    QMetaObject::invokeMethod(this, &LineSocketTransport::onReadyRead, Qt::QueuedConnection);
                    return;
                }
                continue;
            }
            m_consecutiveEmptyLines = 0;
            // UTF-8 デコード後に C1 制御文字・Unicode BiDi 制御文字・行/段落区切りをサニタイズする（L8）
            QString decoded = QString::fromUtf8(bytes);
            for (QChar& ch : decoded) {
                const ushort u = ch.unicode();
                if ((u >= 0x0080 && u <= 0x009F)
                    || u == 0x061C || u == 0x200E || u == 0x200F
                    || (u >= 0x2028 && u <= 0x202E)
                    || (u >= 0x2066 && u <= 0x2069)) {
                    ch = QLatin1Char(' ');
                }
            }
            emit lineReceived(decoded);
            if (!isConnected()) {
                return;
            }
            if (++linesThisTurn >= kMaxLinesPerTurn) {
                compactIfNeeded();
                QMetaObject::invokeMethod(this, &LineSocketTransport::onReadyRead, Qt::QueuedConnection);
                return;
            }
        }
        compactIfNeeded();
        const qsizetype pendingBytes = m_receiveBuffer.size() - m_receiveOffset;
        if (pendingBytes > kMaxLineBytes) {
            rejectOversizedInput();
            return;
        }
        if (m_socket->bytesAvailable() <= 0) {
            return;
        }
        m_receiveBuffer += m_socket->read(kMaxLineBytes + 1 - pendingBytes);
    }
}

void LineSocketTransport::onConnectTimeout()
{
    qCWarning(lcNetwork) << "LineSocketTransport connection timeout";
    abortSilently();
    emit connectTimedOut();
}

void LineSocketTransport::rejectOversizedInput()
{
    abortSilently();
    emit oversizedInput();
}

void LineSocketTransport::applySocketOptions()
{
    // 小さな行をまとめて遅らせない（Nagle 無効化）
    m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);

    if (!m_tcpKeepAliveEnabled) {
        return;
    }
    m_socket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);

    const qintptr descriptor = m_socket->socketDescriptor();
    if (descriptor < 0) {
        qCWarning(lcNetwork) << "TCP keep-alive: no socket descriptor";
        return;
    }
#if defined(Q_OS_WIN)
    tcp_keepalive values{};
    values.onoff = 1;
    values.keepalivetime = static_cast<ULONG>(kTcpKeepAliveIdleSec) * 1000UL;
    values.keepaliveinterval = static_cast<ULONG>(kTcpKeepAliveIntervalSec) * 1000UL;
    DWORD returned = 0;
    if (WSAIoctl(static_cast<SOCKET>(descriptor), SIO_KEEPALIVE_VALS, &values, sizeof(values),
                 nullptr, 0, &returned, nullptr, nullptr) != 0) {
        qCWarning(lcNetwork) << "TCP keep-alive: WSAIoctl failed:" << WSAGetLastError();
    }
#else
    const int fd = static_cast<int>(descriptor);
    const int idle = kTcpKeepAliveIdleSec;
    const int interval = kTcpKeepAliveIntervalSec;
    const int count = kTcpKeepAliveProbeCount;
#if defined(Q_OS_MACOS)
    const int idleOption = TCP_KEEPALIVE;
#else
    const int idleOption = TCP_KEEPIDLE;
#endif
    if (setsockopt(fd, IPPROTO_TCP, idleOption, &idle, sizeof(idle)) != 0
        || setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval)) != 0
        || setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count)) != 0) {
        qCWarning(lcNetwork) << "TCP keep-alive: setsockopt failed";
    }
#endif
    qCDebug(lcNetwork) << "TCP keep-alive enabled: idle" << kTcpKeepAliveIdleSec
                       << "s interval" << kTcpKeepAliveIntervalSec << "s";
}
