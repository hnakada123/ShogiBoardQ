#ifndef CSACLIENT_H
#define CSACLIENT_H

/// @file csaclient.h
/// @brief CSAプロトコルクライアントクラス（LineSocketTransport + CsaProtocolSession の薄いファサード）

#include <QAbstractSocket>
#include <QElapsedTimer>
#include <QObject>
#include <QSslConfiguration>
#include <QString>
#include <QTimer>

#include "csagamesummary.h"
#include "csaprotocolsession.h"
#include "linesockettransport.h"

/**
 * @brief CSAプロトコルクライアントクラス
 *
 * I/O・フレーミングは LineSocketTransport、プロトコル状態機械は純粋 Sans-I/O の
 * CsaProtocolSession に委譲し、本クラスはタイマー・翻訳エラー文言・Qt シグナル発行のみを担う。
 */
class CsaClient : public QObject
{
    Q_OBJECT

public:
    enum class ConnectionState {
        Disconnected,       ///< 未接続
        Connecting,         ///< 接続中
        Connected,          ///< 接続済み（ログイン前）
        LoggedIn,           ///< ログイン済み（対局待ち）
        WaitingForGame,     ///< 対局待ち（Game_Summary受信待ち）
        GameReady,          ///< 対局条件受信済み（AGREE待ち）
        InGame,             ///< 対局中
        GameOver            ///< 対局終了（ログインしたまま次の対局条件を待つ）
    };
    Q_ENUM(ConnectionState)

    enum class GameResult {
        Win,                ///< 勝利
        Lose,               ///< 敗北
        Draw,               ///< 引き分け
        Censored,           ///< 打ち切り
        Chudan,             ///< 中断
        Unknown             ///< 不明
    };
    Q_ENUM(GameResult)

    enum class GameEndCause {
        Resign,             ///< 投了
        TimeUp,             ///< 時間切れ
        IllegalMove,        ///< 反則
        Sennichite,         ///< 千日手
        OuteSennichite,     ///< 連続王手の千日手
        Jishogi,            ///< 入玉宣言
        MaxMoves,           ///< 手数制限
        Chudan,             ///< 中断
        IllegalAction,      ///< 不正行為
        Unknown             ///< 不明
    };
    Q_ENUM(GameEndCause)

    /// 通常のCSA（平文）を既定とし、TLSも選択可能。
    enum class Transport { Tls, Plain };

    static constexpr qsizetype kMaxLineBytes = LineSocketTransport::kMaxLineBytes;
    static constexpr int kConnectionTimeoutMs = LineSocketTransport::kDefaultConnectTimeoutMs;
    static constexpr int kLogoutTimeoutMs = 3000;
    static constexpr int kKeepAliveIntervalMs = 40000;
    static constexpr int kKeepAliveMinIntervalMs = CsaProtocolSession::kKeepAliveMinIntervalMs;

    explicit CsaClient(QObject* parent = nullptr);
    ~CsaClient() override;

    // --- 接続管理 ---
    void connectToServer(const QString& host, int port, Transport transport = Transport::Plain);
    void disconnectFromServer();

    ConnectionState connectionState() const;
    bool isConnected() const;
    bool isEncrypted() const;
    qsizetype receiveBufferSize() const;

    QSslConfiguration sslConfiguration() const;
    void setSslConfiguration(const QSslConfiguration& config);
    void setPeerVerifyName(const QString& name);
    void setConnectionTimeoutMs(int timeoutMs);

    // --- ログイン/ログアウト ---
    void login(const QString& username, const QString& password);
    void logout();

    // --- 対局制御 ---
    void agree(const QString& gameId = QString());
    void reject(const QString& gameId = QString());
    bool sendMove(const QString& move);
    bool awaitingMoveConfirmation() const { return m_session.awaitingMoveConfirmation(); }
    void sendRawCommand(const QString& command);
    void resign();
    void declareWin();
    void requestChudan();

    const CsaGameSummary& gameSummary() const { return m_session.gameSummary(); }
    bool isMyTurn() const { return m_session.isMyTurn(); }

    // --- 接続の維持 ---
    void setKeepAliveEnabled(bool enabled);
    bool isKeepAliveEnabled() const { return m_keepAliveEnabled; }
    bool isKeepAliveActive() const { return m_keepAliveTimer->isActive(); }

    void setKeepAliveIntervalMs(int intervalMs);
    int keepAliveIntervalMs() const { return m_keepAliveTimer->interval(); }

    void setTcpKeepAliveEnabled(bool enabled);
    bool isTcpKeepAliveEnabled() const;

    static bool isWaitingState(ConnectionState state);

signals:
    void connectionStateChanged(CsaClient::ConnectionState state);
    void errorOccurred(const QString& message);
    void commandRejected(const QString& reason);
    void loginSucceeded();
    void loginFailed(const QString& reason);
    void logoutCompleted();
    void gameSummaryReceived(const CsaGameSummary& summary);
    void gameStarted(const QString& gameId);
    void gameRejected(const QString& gameId, const QString& rejector);
    void moveReceived(const QString& move, int consumedTimeMs);
    void moveConfirmed(const QString& move, int consumedTimeMs);
    void gameEnded(CsaClient::GameResult result, CsaClient::GameEndCause cause, int consumedTimeMs);
    void gameInterrupted();
    void rawMessageReceived(const QString& message);
    void rawMessageSent(const QString& message);

private slots:
    void onTransportConnected();
    void onTransportDisconnected();
    void onTransportError(QAbstractSocket::SocketError error, const QString& message);
    void onTransportLineReceived(const QString& line);
    void onTransportOversizedInput();
    void onTransportConnectTimedOut();
    void onLogoutTimeout();
    void onKeepAliveTimeout();

private:
    bool applyEffects(const CsaProtocolSession::Effects& effects);
    bool executeWriteLine(const QString& line, bool emitErrorOnSocketFailure);
    QString formatError(const CsaProtocolSession::ProtocolError& error) const;
    QString formatRejectReason(const CsaProtocolSession::CommandRejected& rejected) const;

    LineSocketTransport* m_transport;
    CsaProtocolSession m_session;
    QTimer* m_logoutTimer;
    QTimer* m_keepAliveTimer;
    QElapsedTimer m_lastSendTimer;
    bool m_keepAliveEnabled = true;
};

#endif // CSACLIENT_H
