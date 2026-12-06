/// @file automationserver.cpp
/// @brief 自動化 API のローカルソケットサーバーの実装

#include "automationserver.h"
#include "logcategories.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMetaObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>

#ifndef Q_OS_WIN
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

constexpr int kMaxConcurrentClients = 16;
constexpr int kMaxLinesPerTurn = 64;
constexpr qint64 kMaxPendingWriteBytes = 16 * 1024 * 1024;
constexpr qsizetype kCompactThreshold = 64 * 1024;

#ifndef Q_OS_WIN
/// 親ディレクトリから順に 0700 で作成し、既存時は所有者と他者書込禁止を確認する。
bool mkdirPrivateRecursive(const QString& dirPath)
{
    const QString cleaned = QDir::cleanPath(dirPath);
    if (cleaned.isEmpty()) return false;
    const QByteArray native = QFile::encodeName(cleaned);
    struct stat info {};
    if (::lstat(native.constData(), &info) == 0) {
        return S_ISDIR(info.st_mode);
    }
    const QString parent = QFileInfo(cleaned).path();
    if (parent != cleaned && !parent.isEmpty()) {
        if (!mkdirPrivateRecursive(parent)) return false;
    }
    if (::mkdir(native.constData(), 0700) == 0) return true;
    if (errno == EEXIST) {
        return ::lstat(native.constData(), &info) == 0 && S_ISDIR(info.st_mode);
    }
    return false;
}

/// ソケットのフォルダを用意する。無ければ所有者専用（0700）で作り、あれば自分の持ち物でほかの利用者が書けないことを確かめる
/// （既にあるフォルダの権限は変えない。別の利用者が先に作ったフォルダでは、待ち受けを差し替えられる。セキュリティ監査 S10）
bool preparePrivateDirectory(const QString& dirPath, QString* error)
{
    const QByteArray native = QFile::encodeName(dirPath);
    struct stat info {};
    if (::lstat(native.constData(), &info) != 0) {
        if (!mkdirPrivateRecursive(dirPath) || ::lstat(native.constData(), &info) != 0) {
            if (error) *error = QStringLiteral("Cannot create directory %1").arg(dirPath);
            return false;
        }
    }
    if (!S_ISDIR(info.st_mode) || info.st_uid != ::geteuid() || (info.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
        if (error) {
            *error = QStringLiteral("The socket directory %1 must be a directory owned by you that others cannot write to")
                         .arg(dirPath);
        }
        return false;
    }
    return true;
}

bool verifyPeerOwner(QLocalSocket* socket)
{
    const qintptr descriptor = socket->socketDescriptor();
    if (descriptor < 0) return false;
#if defined(Q_OS_LINUX)
    struct ucred cred {};
    socklen_t len = sizeof(cred);
    if (::getsockopt(static_cast<int>(descriptor), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
        return false;
    }
    return cred.uid == ::geteuid();
#elif defined(Q_OS_MACOS) || defined(Q_OS_FREEBSD) || defined(Q_OS_OPENBSD) || defined(Q_OS_NETBSD)
    uid_t euid = 0;
    gid_t egid = 0;
    if (::getpeereid(static_cast<int>(descriptor), &euid, &egid) != 0) {
        return false;
    }
    return euid == ::geteuid();
#else
    return true;
#endif
}

/// 前回の残骸のソケットを消す。ソケットでないもの・待ち受け中のソケットは消さない
bool removeStaleSocket(const QString& path, QString* error)
{
    struct stat info {};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0) return true;
    if (!S_ISSOCK(info.st_mode)) {
        if (error) *error = QStringLiteral("%1 exists and is not a socket").arg(path);
        return false;
    }
    QLocalSocket probe;
    probe.connectToServer(path);
    if (probe.waitForConnected(200)) {
        probe.disconnectFromServer();
        if (error) *error = QStringLiteral("Another ShogiBoardQ is already listening on %1").arg(path);
        return false;
    }
    return QLocalServer::removeServer(path);
}
#endif
}

AutomationServer::AutomationServer(QObject* parent)
    : QObject(parent)
    , m_server(new QLocalServer(this))
{
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &AutomationServer::onNewConnection);
}

AutomationServer::~AutomationServer()
{
    close();
}

bool AutomationServer::listen(const QString& socketPath, QString* error)
{
    close();
    const QString path = socketPath.isEmpty() ? AutomationEndpoint::defaultSocketPath() : socketPath;
    if (path.contains(QChar(u'\0'))) {
        if (error) *error = QStringLiteral("Socket path must not contain NUL bytes");
        return false;
    }
#ifndef Q_OS_WIN
    // 相対パスは Qt が一時ディレクトリの下として扱うので、絶対パスに限る
    if (!QDir::isAbsolutePath(path)) {
        if (error) *error = QStringLiteral("Socket path must be absolute: %1").arg(path);
        return false;
    }
    // Unix ドメインソケットのパス長には上限がある（Qt が bind に使う一時フォルダの分を引いた値。AutomationEndpoint）
    constexpr int kMaxSocketPathBytes = AutomationEndpoint::kMaxSocketPathBytes;
    if (path.toUtf8().size() > kMaxSocketPathBytes) {
        if (error) {
            *error = QStringLiteral("Socket path is too long (%1 bytes, max %2): %3. Pass a shorter --automation-socket")
                         .arg(path.toUtf8().size()).arg(kMaxSocketPathBytes).arg(path);
        }
        return false;
    }
    if (!preparePrivateDirectory(QFileInfo(path).absolutePath(), error) || !removeStaleSocket(path, error)) return false;
#endif
    if (!m_server->listen(path)) {
        if (error) *error = QStringLiteral("Cannot listen on %1: %2").arg(path, m_server->errorString());
        return false;
    }
    m_socketPath = path;
    writeEndpointFile();
    qCInfo(lcApp) << "automation API listening on" << path;
    return true;
}

void AutomationServer::close()
{
    if (!m_server->isListening()) return;
    m_server->close();
    removeEndpointFile();
    if (!m_socketPath.isEmpty()) QLocalServer::removeServer(m_socketPath);
}

bool AutomationServer::isListening() const
{
    return m_server->isListening();
}

void AutomationServer::writeEndpointFile()
{
    QJsonObject info;
    info[QStringLiteral("socket")] = m_socketPath;
    info[QStringLiteral("pid")] = static_cast<double>(QCoreApplication::applicationPid());
    info[QStringLiteral("version")] = QCoreApplication::applicationVersion();
    const QByteArray payload = QJsonDocument(info).toJson(QJsonDocument::Compact);
    const QString targetPath = AutomationEndpoint::endpointFilePath();
#ifndef Q_OS_WIN
    QString dirError;
    if (!preparePrivateDirectory(QFileInfo(targetPath).absolutePath(), &dirError)) {
        qCWarning(lcApp) << "automation: cannot prepare endpoint directory:" << dirError;
        return;
    }
    const QByteArray targetNative = QFile::encodeName(targetPath);
    QByteArray tmpNative;
    int fd = -1;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const QString tmpPath = QStringLiteral("%1.tmp.%2.%3")
                                    .arg(targetPath)
                                    .arg(QCoreApplication::applicationPid())
                                    .arg(QRandomGenerator::global()->generate());
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) {
        qCWarning(lcApp) << "automation: cannot create endpoint temp file for" << targetPath;
        return;
    }
    qsizetype written = 0;
    while (written < payload.size()) {
        const ssize_t n = ::write(fd, payload.constData() + written,
                                  static_cast<size_t>(payload.size() - written));
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(tmpNative.constData());
            qCWarning(lcApp) << "automation: failed writing endpoint file" << targetPath;
            return;
        }
        written += static_cast<qsizetype>(n);
    }
    ::close(fd);
    if (::rename(tmpNative.constData(), targetNative.constData()) != 0) {
        ::unlink(tmpNative.constData());
        qCWarning(lcApp) << "automation: cannot replace endpoint file" << targetPath;
    }
#else
    if (QFileInfo(targetPath).isSymLink()) {
        qCWarning(lcApp) << "automation: refusing to write endpoint symlink" << targetPath;
        return;
    }
    QDir().mkpath(QFileInfo(targetPath).absolutePath());
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qCWarning(lcApp) << "automation: cannot write endpoint file" << targetPath;
        return;
    }
    file.write(payload);
    if (!file.commit()) {
        qCWarning(lcApp) << "automation: cannot commit endpoint file" << targetPath;
        return;
    }
    QFile::setPermissions(targetPath, QFile::ReadOwner | QFile::WriteOwner);
#endif
}

void AutomationServer::removeEndpointFile()
{
    // 後から起動したほかのアプリの情報は消さない
    const QString targetPath = AutomationEndpoint::endpointFilePath();
    QByteArray content;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(targetPath);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > 4096) {
        ::close(fd);
        return;
    }
    content.resize(static_cast<qsizetype>(st.st_size));
    qsizetype total = 0;
    while (total < content.size()) {
        const ssize_t n = ::read(fd, content.data() + total,
                                 static_cast<size_t>(content.size() - total));
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return;
        }
        if (n == 0) break;
        total += static_cast<qsizetype>(n);
    }
    ::close(fd);
    content.truncate(total);
#else
    if (QFileInfo(targetPath).isSymLink()) return;
    QFile file(targetPath);
    if (!file.open(QIODevice::ReadOnly)) return;
    content = file.read(4096);
    file.close();
#endif
    const QJsonObject info = QJsonDocument::fromJson(content).object();
    if (info.value(QStringLiteral("pid")).toInteger() != QCoreApplication::applicationPid()) return;
    QFile::remove(targetPath);
}

void AutomationServer::onNewConnection()
{
    while (QLocalSocket* socket = m_server->nextPendingConnection()) {
#ifndef Q_OS_WIN
        if (!verifyPeerOwner(socket)) {
            qCWarning(lcApp) << "automation: rejected client with non-matching UID";
            socket->disconnectFromServer();
            socket->deleteLater();
            continue;
        }
#endif
        if (m_buffers.size() >= kMaxConcurrentClients) {
            qCWarning(lcApp) << "automation: too many concurrent clients; rejecting connection";
            const QJsonObject error = AutomationDispatcher::makeError(
                QJsonValue::Null, ErrorKind::InvalidState,
                QStringLiteral("Too many concurrent automation clients"));
            socket->write(QJsonDocument(error).toJson(QJsonDocument::Compact) + '\n');
            socket->disconnectFromServer();
            socket->deleteLater();
            continue;
        }
        m_buffers.insert(socket, ClientBuffer{});
        connect(socket, &QLocalSocket::readyRead, this, &AutomationServer::onReadyRead);
        connect(socket, &QLocalSocket::disconnected, this, &AutomationServer::onDisconnected);
        qCDebug(lcApp) << "automation: client connected";
    }
}

void AutomationServer::onReadyRead()
{
    auto* rawSocket = qobject_cast<QLocalSocket*>(sender());
    if (!rawSocket) return;
    processSocket(rawSocket);
}

void AutomationServer::onDrainPending()
{
    m_drainScheduled = false;
    const QList<QLocalSocket*> pending = m_drainQueue.values();
    m_drainQueue.clear();
    for (QLocalSocket* rawSocket : pending) {
        if (m_buffers.contains(rawSocket)) {
            processSocket(rawSocket);
        }
    }
}

void AutomationServer::processSocket(QLocalSocket* rawSocket)
{
    // ハンドラがモーダルダイアログを開くと、入れ子のイベントループ中にクライアントが切断し、
    // onDisconnected() でバッファが消えてソケットも削除され得る。ソケットは QPointer で生存を確認し、
    // バッファは参照を保持せず毎回引き直す。
    const QPointer<QLocalSocket> socket(rawSocket);
    if (!socket) return;
    auto entry = m_buffers.find(rawSocket);
    if (entry == m_buffers.end()) return;

    constexpr qsizetype kReadBudget = AutomationEndpoint::kMaxMessageBytes + 1;
    if (entry->offset > 0 && entry->data.size() >= kReadBudget) {
        entry->data.remove(0, entry->offset);
        entry->offset = 0;
    }
    const qsizetype unreadBefore = entry->data.size() - entry->offset;
    if (unreadBefore < kReadBudget && socket->bytesAvailable() > 0) {
        const qint64 toRead = kReadBudget - unreadBefore;
        entry->data.append(socket->read(toRead));
    }
    if (entry->data.size() - entry->offset > AutomationEndpoint::kMaxMessageBytes) {
        const QJsonObject error = AutomationDispatcher::makeError(
            QJsonValue::Null, ErrorKind::InvalidRequest,
            QStringLiteral("Message exceeds %1 bytes").arg(AutomationEndpoint::kMaxMessageBytes));
        entry->data.clear();
        entry->offset = 0;
        socket->write(QJsonDocument(error).toJson(QJsonDocument::Compact) + '\n');
        socket->disconnectFromServer();
        return;
    }

    // 入れ子のイベントループ中に切断されたとき、ここで deleteLater() すると入れ子のループで削除され、
    // この readyRead を通知している Qt 側のコードが削除済みのソケットに触れてしまう。
    // 再入回数を深さカウンタで管理し、最外層の処理が戻ってから削除する。
    ++m_handlingDepth[rawSocket];
    int processed = 0;
    bool hasMore = false;
    while (socket) {
        entry = m_buffers.find(rawSocket);
        if (entry == m_buffers.end()) break;
        const qsizetype newline = entry->data.indexOf('\n', entry->offset);
        if (newline < 0) break;
        if (processed >= kMaxLinesPerTurn) {
            hasMore = true;
            break;
        }
        const QByteArray line = entry->data.mid(entry->offset, newline - entry->offset);
        entry->offset = newline + 1;
        if (entry->offset >= entry->data.size()) {
            entry->data.clear();
            entry->offset = 0;
        } else if (entry->offset >= kCompactThreshold && entry->offset * 2 >= entry->data.size()) {
            entry->data.remove(0, entry->offset);
            entry->offset = 0;
        }
        ++processed;
        const QByteArray response = m_dispatcher.handleLine(line);
        if (response.isEmpty() || !socket || socket->state() != QLocalSocket::ConnectedState) continue;
        if (socket->bytesToWrite() + response.size() > kMaxPendingWriteBytes) {
            qCWarning(lcApp) << "automation: client write buffer exceeded; disconnecting";
            socket->disconnectFromServer();
            break;
        }
        socket->write(response);
        socket->flush();
    }
    if (socket && m_buffers.contains(rawSocket) && (hasMore || socket->bytesAvailable() > 0)) {
        m_drainQueue.insert(rawSocket);
        if (!m_drainScheduled) {
            m_drainScheduled = true;
            QMetaObject::invokeMethod(this, &AutomationServer::onDrainPending, Qt::QueuedConnection);
        }
    }

    auto depthIt = m_handlingDepth.find(rawSocket);
    if (depthIt != m_handlingDepth.end()) {
        if (--(*depthIt) <= 0) {
            m_handlingDepth.erase(depthIt);
        }
    }
    if (!m_handlingDepth.contains(rawSocket) && m_pendingDeletion.remove(rawSocket) && socket) {
        socket->deleteLater();
    }
}

void AutomationServer::onDisconnected()
{
    auto* socket = qobject_cast<QLocalSocket*>(sender());
    if (!socket) return;
    m_buffers.remove(socket);
    m_drainQueue.remove(socket);
    if (m_handlingDepth.value(socket, 0) > 0) {
        m_pendingDeletion.insert(socket);
    } else {
        socket->deleteLater();
    }
    qCDebug(lcApp) << "automation: client disconnected";
}
