/// @file csaclient.cpp
/// @brief CSAプロトコルクライアントクラス（薄いファサード）の実装

#include "csaclient.h"
#include "logcategories.h"
#include "securememory.h"

#include <QPointer>
#include <QSslSocket>
#include <type_traits>

CsaClient::CsaClient(QObject* parent)
    : QObject(parent)
    , m_transport(new LineSocketTransport(this))
    , m_loginTimer(new QTimer(this))
    , m_logoutTimer(new QTimer(this))
    , m_keepAliveTimer(new QTimer(this))
{
    connect(m_transport, &LineSocketTransport::connected,
            this, &CsaClient::onTransportConnected);
    connect(m_transport, &LineSocketTransport::disconnected,
            this, &CsaClient::onTransportDisconnected);
    connect(m_transport, &LineSocketTransport::transportError,
            this, &CsaClient::onTransportError);
    connect(m_transport, &LineSocketTransport::lineReceived,
            this, &CsaClient::onTransportLineReceived);
    connect(m_transport, &LineSocketTransport::oversizedInput,
            this, &CsaClient::onTransportOversizedInput);
    connect(m_transport, &LineSocketTransport::connectTimedOut,
            this, &CsaClient::onTransportConnectTimedOut);

    m_loginTimer->setSingleShot(true);
    connect(m_loginTimer, &QTimer::timeout,
            this, &CsaClient::onLoginTimeout);

    m_logoutTimer->setSingleShot(true);
    connect(m_logoutTimer, &QTimer::timeout,
            this, &CsaClient::onLogoutTimeout);

    m_keepAliveTimer->setInterval(kKeepAliveIntervalMs);
    connect(m_keepAliveTimer, &QTimer::timeout,
            this, &CsaClient::onKeepAliveTimeout);
}

CsaClient::~CsaClient()
{
    m_transport->abortSilently();
}

void CsaClient::connectToServer(const QString& host, int port, Transport transport)
{
    const bool useTls = (transport == Transport::Tls);
    applyEffects(m_session.requestConnect(host, port, useTls, QSslSocket::supportsSsl()));
}

void CsaClient::disconnectFromServer()
{
    applyEffects(m_session.requestDisconnect(m_transport->isConnected()));
}

CsaClient::ConnectionState CsaClient::connectionState() const
{
    return m_session.state();
}

bool CsaClient::isConnected() const
{
    return m_transport->isConnected();
}

bool CsaClient::isEncrypted() const
{
    return m_transport->isEncrypted();
}

qsizetype CsaClient::receiveBufferSize() const
{
    return m_transport->bufferedBytes();
}

QSslConfiguration CsaClient::sslConfiguration() const
{
    return m_transport->sslConfiguration();
}

void CsaClient::setSslConfiguration(const QSslConfiguration& config)
{
    m_transport->setSslConfiguration(config);
}

void CsaClient::setPeerVerifyName(const QString& name)
{
    m_transport->setPeerVerifyName(name);
}

void CsaClient::setConnectionTimeoutMs(int timeoutMs)
{
    m_transport->setConnectTimeoutMs(timeoutMs);
}

void CsaClient::login(const QString& username, const QString& password)
{
    applyEffects(m_session.requestLogin(username, password, m_transport->isEncrypted()));
}

void CsaClient::agree(const QString& gameId)
{
    applyEffects(m_session.requestAgree(gameId));
}

void CsaClient::reject(const QString& gameId)
{
    applyEffects(m_session.requestReject(gameId));
}

bool CsaClient::sendMove(const QString& move)
{
    const auto result = m_session.requestMove(move);
    const bool wrote = applyEffects(result.effects);
    return result.queued && wrote;
}

void CsaClient::sendRawCommand(const QString& command)
{
    const std::optional<qint64> elapsed = m_lastSendTimer.isValid()
        ? std::optional<qint64>(m_lastSendTimer.elapsed())
        : std::nullopt;
    applyEffects(m_session.requestRawCommand(command, elapsed));
}

void CsaClient::resign()
{
    applyEffects(m_session.requestResign());
}

void CsaClient::declareWin()
{
    applyEffects(m_session.requestDeclareWin());
}

void CsaClient::requestChudan()
{
    applyEffects(m_session.requestChudan());
}

void CsaClient::setKeepAliveEnabled(bool enabled)
{
    m_keepAliveEnabled = enabled;
    if (!enabled) {
        m_keepAliveTimer->stop();
    } else if (m_session.state() == CsaProtocolSession::State::InGame) {
        m_keepAliveTimer->start();
    }
}

void CsaClient::setKeepAliveIntervalMs(int intervalMs)
{
    m_keepAliveTimer->setInterval(qMax(kKeepAliveMinIntervalMs, intervalMs));
}

void CsaClient::setTcpKeepAliveEnabled(bool enabled)
{
    m_transport->setTcpKeepAliveEnabled(enabled);
}

bool CsaClient::isTcpKeepAliveEnabled() const
{
    return m_transport->isTcpKeepAliveEnabled();
}

void CsaClient::onTransportConnected()
{
    qCInfo(lcNetwork) << "Connected to server";
    applyEffects(m_session.onTransportConnected());
}

void CsaClient::onTransportDisconnected()
{
    qCInfo(lcNetwork) << "Disconnected from server";
    m_lastSendTimer.invalidate();
    applyEffects(m_session.onTransportDisconnected());
}

void CsaClient::onTransportError(QAbstractSocket::SocketError error, const QString& message)
{
    m_lastSendTimer.invalidate();
    const bool remoteClosed = (error == QAbstractSocket::RemoteHostClosedError);
    applyEffects(m_session.onTransportError(remoteClosed, message));
}

void CsaClient::onTransportLineReceived(const QString& line)
{
    qCDebug(lcNetwork).noquote() << "Recv:" << line;
    const QPointer<CsaClient> self(this);
    emit rawMessageReceived(line);
    if (!self) return;
    applyEffects(m_session.onLineReceived(line));
}

void CsaClient::onTransportOversizedInput()
{
    m_lastSendTimer.invalidate();
    applyEffects(m_session.onOversizedInput());
}

void CsaClient::onTransportConnectTimedOut()
{
    m_lastSendTimer.invalidate();
    applyEffects(m_session.onConnectTimeout());
}

void CsaClient::onLogoutTimeout()
{
    applyEffects(m_session.onLogoutTimeout());
}

void CsaClient::onLoginTimeout()
{
    applyEffects(m_session.onLoginTimeout());
}

void CsaClient::onKeepAliveTimeout()
{
    applyEffects(m_session.onKeepAliveDue(m_transport->isConnected()));
}

bool CsaClient::executeWriteLine(const QString& line, bool emitErrorOnSocketFailure)
{
    const auto err = m_transport->writeLine(line);
    if (err != LineSocketTransport::WriteError::None) {
        if (emitErrorOnSocketFailure && err == LineSocketTransport::WriteError::SocketWriteFailed) {
            emit errorOccurred(tr("メッセージの送信に失敗しました: %1").arg(m_transport->lastErrorString()));
        } else if (err == LineSocketTransport::WriteError::InvalidLineChars) {
            emit errorOccurred(tr("メッセージの送信に失敗しました: %1").arg(QStringLiteral("CR/LF/NUL")));
        }
        return false;
    }

    m_lastSendTimer.start();
    if (m_keepAliveEnabled && m_session.state() == CsaProtocolSession::State::InGame) {
        m_keepAliveTimer->start();
    }
    return true;
}

void CsaClient::wipeSensitiveEffects(CsaProtocolSession::Effects& effects, std::size_t fromIndex)
{
    for (std::size_t i = fromIndex; i < effects.size(); ++i) {
        if (auto* send = std::get_if<CsaProtocolSession::SendLine>(&effects[i]); send && send->wire != send->display) {
            SecureMemory::wipe(send->wire);
        }
    }
}

bool CsaClient::applyEffects(CsaProtocolSession::Effects effects)
{
    if (effects.empty()) return true;

    const QPointer<CsaClient> self(this);
    std::deque<CsaProtocolSession::Effects> queue;
    queue.push_back(std::move(effects));
    bool allWritesSucceeded = true;

    while (self && !queue.empty()) {
        CsaProtocolSession::Effects batch = std::move(queue.front());
        queue.pop_front();
        bool batchAborted = false;
        for (std::size_t i = 0; i < batch.size(); ++i) {
            if (batchAborted) {
                wipeSensitiveEffects(batch, i);
                break;
            }
            executeEffect(batch[i], queue, allWritesSucceeded, batchAborted);
            if (!self) {
                wipeSensitiveEffects(batch, i + 1);
                for (auto& remaining : queue) wipeSensitiveEffects(remaining);
                return allWritesSucceeded;
            }
        }
    }

    for (auto& remaining : queue) wipeSensitiveEffects(remaining);
    return allWritesSucceeded;
}

void CsaClient::executeEffect(CsaProtocolSession::Effect& effect,
                              std::deque<CsaProtocolSession::Effects>& pendingQueue,
                              bool& allWritesSucceeded, bool& batchAborted)
{
    std::visit([this, &pendingQueue, &allWritesSucceeded, &batchAborted](auto& e) {
        using T = std::decay_t<decltype(e)>;
        if constexpr (std::is_same_v<T, CsaProtocolSession::ConnectTransport>) {
            qCInfo(lcNetwork) << "Connecting to" << e.host << ":" << e.port;
            m_lastSendTimer.invalidate();
            m_transport->connectToHost(e.host, e.port, e.useTls);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::CloseTransport>) {
            m_transport->closeGracefully();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::AbortTransport>) {
            m_lastSendTimer.invalidate();
            m_transport->abortSilently();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::SendLine>) {
            const bool sensitive = (e.wire != e.display);
            const QPointer<CsaClient> self(this);
            const bool ok = executeWriteLine(e.wire, true);
            if (sensitive) SecureMemory::wipe(e.wire);
            if (!self) {
                if (!ok) allWritesSucceeded = false;
                batchAborted = true;
                return;
            }
            if (ok) {
                emit rawMessageSent(e.display);
                qCDebug(lcNetwork).noquote() << "Sent:" << e.display;
            } else {
                allWritesSucceeded = false;
                batchAborted = true;
                auto recovery = m_session.onWriteFailed(e.kind);
                if (!recovery.empty()) pendingQueue.push_front(std::move(recovery));
            }
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::SendKeepAlive>) {
            qCDebug(lcNetwork) << "Sending keep-alive LF";
            if (!executeWriteLine(QString(), true)) allWritesSucceeded = false;
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::ArmLoginTimer>) {
            m_loginTimer->start(kLoginTimeoutMs);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::DisarmLoginTimer>) {
            m_loginTimer->stop();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::ArmLogoutTimer>) {
            m_logoutTimer->start(kLogoutTimeoutMs);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::DisarmLogoutTimer>) {
            m_logoutTimer->stop();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::ArmKeepAlive>) {
            if (m_keepAliveEnabled) m_keepAliveTimer->start();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::DisarmKeepAlive>) {
            m_keepAliveTimer->stop();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::StateChanged>) {
            if (e.state == CsaProtocolSession::State::Disconnected) m_lastSendTimer.invalidate();
            emit connectionStateChanged(e.state);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::LoginSucceeded>) {
            qCInfo(lcNetwork) << "Login successful";
            emit loginSucceeded();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::LoginFailed>) {
            qCWarning(lcNetwork) << "Login failed";
            emit loginFailed(tr("ユーザー名またはパスワードが正しくありません"));
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::LogoutCompleted>) {
            qCInfo(lcNetwork) << "Logout completed";
            emit logoutCompleted();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::GameSummaryReceived>) {
            emit gameSummaryReceived(e.summary);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::GameStarted>) {
            emit gameStarted(e.gameId);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::GameRejected>) {
            emit gameRejected(e.gameId, e.rejector);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::MoveConfirmed>) {
            emit moveConfirmed(e.move, e.consumedTimeMs);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::MoveReceived>) {
            emit moveReceived(e.move, e.consumedTimeMs);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::GameEnded>) {
            emit gameEnded(e.result, e.cause, e.consumedTimeMs);
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::GameInterrupted>) {
            emit gameInterrupted();
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::CommandRejected>) {
            emit commandRejected(formatRejectReason(e));
        } else if constexpr (std::is_same_v<T, CsaProtocolSession::ProtocolError>) {
            emit errorOccurred(formatError(e));
        }
    }, effect);
}

QString CsaClient::formatError(const CsaProtocolSession::ProtocolError& error) const
{
    switch (error.kind) {
    case CsaProtocolSession::ErrorKind::AlreadyConnected:
        return tr("既に接続中です");
    case CsaProtocolSession::ErrorKind::InvalidHost:
        return tr("ホスト名が不正です");
    case CsaProtocolSession::ErrorKind::InvalidPort:
        return tr("ポート番号が不正です: %1").arg(error.port);
    case CsaProtocolSession::ErrorKind::TlsUnavailable:
        return tr("TLSを利用できません。SSLライブラリを確認してください。");
    case CsaProtocolSession::ErrorKind::NotConnectedForLogin:
        return tr("サーバーに接続されていません");
    case CsaProtocolSession::ErrorKind::TlsNotEncrypted:
        return tr("安全な接続が確立されていないためログインを中止しました。");
    case CsaProtocolSession::ErrorKind::NotGameReady:
        return tr("対局条件を受信していません");
    case CsaProtocolSession::ErrorKind::NotInGame:
        return tr("対局中ではありません");
    case CsaProtocolSession::ErrorKind::InvalidLineChars:
        return tr("メッセージの送信に失敗しました: %1").arg(QStringLiteral("CR/LF/NUL"));
    case CsaProtocolSession::ErrorKind::OversizedInput:
        return tr("CSA受信データが上限を超えたため切断しました。");
    case CsaProtocolSession::ErrorKind::ConnectTimeout:
        return tr("接続がタイムアウトしました");
    case CsaProtocolSession::ErrorKind::LoginTimeout:
        return tr("ログイン応答がタイムアウトしました");
    case CsaProtocolSession::ErrorKind::UnexpectedStartBeforeAgree:
        return tr("同意していない対局の開始を受信したため切断しました。");
    case CsaProtocolSession::ErrorKind::UnexpectedMove:
        return tr("予期しない指し手を受信したため切断しました。");
    case CsaProtocolSession::ErrorKind::TransportError:
        return error.detail;
    }
    return error.detail;
}

QString CsaClient::formatRejectReason(const CsaProtocolSession::CommandRejected& rejected) const
{
    switch (rejected.reason) {
    case CsaProtocolSession::RejectReason::NotMyTurn:
        return tr("自分の手番ではないため送信しません: %1").arg(rejected.what);
    case CsaProtocolSession::RejectReason::AwaitingConfirmation:
        return tr("直前の送信に対するサーバーの確認を待っているため送信しません: %1").arg(rejected.what);
    case CsaProtocolSession::RejectReason::KeepAliveGameOnly:
        return tr("キープアライブ（空行）は対局中にのみ送信できます");
    case CsaProtocolSession::RejectReason::KeepAliveTooSoon:
        return tr("キープアライブは直前の送信から30秒以上空ける必要があります");
    }
    return {};
}
