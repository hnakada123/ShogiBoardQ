#ifndef LINESOCKETTRANSPORT_H
#define LINESOCKETTRANSPORT_H

/// @file linesockettransport.h
/// @brief 改行区切りTCP/TLSソケットトランスポート（I/O・フレーミング・再入ガード専任）

#include <QAbstractSocket>
#include <QByteArray>
#include <QObject>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QString>
#include <QTimer>

/**
 * @brief 改行（LF）区切りの行プロトコル向け TCP/TLS トランスポート
 *
 * プロトコル固有の状態を持たず、以下のみを担当する:
 * - 平文 / TLS（TlsV1_2OrLater, VerifyPeer）接続確立とタイムアウト監視
 * - OS レベルの TCP_NODELAY / TCP キープアライブ設定
 * - 送信行の改行・NUL インジェクション拒否と UTF-8 書き出し
 * - 受信行フレーミング（64KiB 上限、制御文字サニタイズ、64 行バッチ分割、モーダル再入ガード）
 */
class LineSocketTransport : public QObject
{
    Q_OBJECT

public:
    enum class WriteError {
        None,
        NotConnected,
        NotEncrypted,
        InvalidLineChars,
        SocketWriteFailed
    };

    static constexpr qsizetype kMaxLineBytes = 64 * 1024;
    static constexpr int kMaxLinesPerTurn = 64;
    static constexpr int kMaxConsecutiveEmptyLines = 1000;
    static constexpr int kDefaultConnectTimeoutMs = 10000;
    static constexpr int kTcpKeepAliveIdleSec = 30;
    static constexpr int kTcpKeepAliveIntervalSec = 10;
    static constexpr int kTcpKeepAliveProbeCount = 5;

    explicit LineSocketTransport(QObject* parent = nullptr);
    ~LineSocketTransport() override;

    void connectToHost(const QString& host, quint16 port, bool useTls);
    void closeGracefully();
    /// シグナル（disconnected / transportError）を発火させずに接続を即座に破棄する
    void abortSilently();

    WriteError writeLine(const QString& line);

    bool isConnected() const;
    bool isEncrypted() const;
    bool isUnconnected() const;
    bool usesTls() const { return m_useTls; }

    void setTcpKeepAliveEnabled(bool enabled) { m_tcpKeepAliveEnabled = enabled; }
    bool isTcpKeepAliveEnabled() const { return m_tcpKeepAliveEnabled; }

    void setConnectTimeoutMs(int timeoutMs);
    int connectTimeoutMs() const { return m_connectTimeoutMs; }

    QSslConfiguration sslConfiguration() const;
    void setSslConfiguration(const QSslConfiguration& config);
    void setPeerVerifyName(const QString& name);

    QString lastErrorString() const;
    qsizetype bufferedBytes() const { return m_receiveBuffer.size(); }

    static bool containsInvalidLineChars(QStringView line);

signals:
    /// 接続確立（TLS 時はハンドシェイク・証明書検証完了後）
    void connected();
    /// ソケットが切断された（abortSilently 時は発火しない）
    void disconnected();
    /// サニタイズ済みの非空 1 行を受信した
    void lineReceived(const QString& line);
    /// 受信行が上限 kMaxLineBytes を超えたため切断した
    void oversizedInput();
    /// 接続タイムアウトで切断した
    void connectTimedOut();
    /// ソケットエラーが発生した（abortSilently 時は発火しない）
    void transportError(QAbstractSocket::SocketError error, const QString& message);

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketError(QAbstractSocket::SocketError error);
    void onReadyRead();
    void onConnectTimeout();

private:
    void applySocketOptions();
    void rejectOversizedInput();

    QSslSocket* m_socket;
    QTimer* m_connectTimer;
    QByteArray m_receiveBuffer;
    bool m_useTls = false;
    bool m_tcpKeepAliveEnabled = true;
    bool m_processingInput = false;
    bool m_suppressSignals = false;
    int m_connectTimeoutMs = kDefaultConnectTimeoutMs;
    int m_consecutiveEmptyLines = 0;
};

#endif // LINESOCKETTRANSPORT_H
