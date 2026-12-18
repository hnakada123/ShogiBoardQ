#ifndef PEERPROCESS_H
#define PEERPROCESS_H

/// @file peerprocess.h
/// @brief 通信プロセス shogiboardq-peer の起動・停止と非同期の IPC（実装仕様 10.4節・10.5節、protocol/ipc.md）

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QString>

#include <functional>
#include <memory>
#include <variant>

#include "peerconfinement.h"
#include "peeripc.h"

class QTimer;

/**
 * @brief 通信プロセス1つ
 *
 * 配布物の中の決まった場所から絶対パスで、環境変数を引き継がず、権限を制限して起動し（PeerConfinement）、hello の
 * 応答で権限の制限を確かめてから使う。
 * 受けたメッセージは、世代・要求番号・形をすべて確かめ、合わなければ通信プロセスを終わらせて失敗として扱う。
 * 形を確かめた応答と通知だけを、PeerIpc の型にして知らせる（JSON は外へ出さない）。
 * 通信プロセスの「成功」の応答を、署名の成立や相手の身元の根拠にしない（それは対局の司令塔が確かめる）。
 * GUI スレッドで作り、イベントループを止めない（waitFor* を使わない）。
 */
class PeerProcess : public QObject
{
    Q_OBJECT
public:
    enum class State { NotRunning, Starting, Ready, Stopping };
    Q_ENUM(State)

    /// 使えなくなった理由
    enum class Failure {
        None,
        NotFound,           ///< 実行ファイルがない
        UnsupportedOs,      ///< この OS では権限の制限を掛けられない（P2P対局を使えない）
        SandboxFailed,      ///< 権限の制限を掛けられなかった（起動の設定の失敗・終了コード 3）
        HelloMismatch,      ///< hello の版・制限の結果が合わない
        ProtocolViolation,  ///< 上限超過・形の合わないメッセージ
        Crashed,            ///< 異常終了した
    };
    Q_ENUM(Failure)

    using ReplyCallback = std::function<void(const PeerIpc::Reply&)>;
    using ErrorCallback = std::function<void(const QString& errorCode)>;

    explicit PeerProcess(QObject* parent = nullptr);
    ~PeerProcess() override;

    /// 実行ファイルの場所（アプリと同じフォルダ。デバッグビルドだけ SHOGIBOARDQ_PEER_EXECUTABLE で差し替えられる）
    static QString executablePath();

    bool isReady() const { return std::holds_alternative<ReadyPhase>(m_phase); }
    /// 通信プロセスを動かしている（起動中・止めている途中を含む）
    bool isRunning() const { return !std::holds_alternative<NotRunningPhase>(m_phase); }
    /// hello の応答の sandbox（権限の制限の結果。使えるようになる前は、何も掛かっていない値）
    const PeerIpc::Sandbox& sandbox() const;

    /// 起動して hello を送る。使えるようになれば ready、使えなければ failed。reach は通信プロセスに許す宛先の範囲
    /// （同じ LAN へ出るのは、ローカルのネットワークを使うときだけ）。relayOnly が true のとき Linux では AF_NETLINK も遮断する
    void start(PeerConfinement::Reach reach, bool relayOnly = false);
    /// shutdown を頼み、2秒で終わらなければ terminate（Windows では効かないので kill）、さらに2秒で kill する（すべて非同期）
    void stop();
    /// アプリの終了のときだけ使う。送った要求（中断の知らせ・shutdown）を書き終え、通信プロセスが終わるのを msecs まで
    /// 待つ（通信プロセスは親の終了で止まるので、待たないと相手に中断が届かない。ふだんは待たずに非同期で止める）
    void waitForExit(int msecs);

    /// 要求を送る（Ready のときだけ。0 は送れなかった）。応答・失敗を受け取る場合はコールバックを指定する
    quint64 request(const PeerIpc::Request& request, ReplyCallback onReply = {}, ErrorCallback onError = {});

    /// 期待する応答型 ExpectedReply を型安全に取り出してコールバックへ渡す要求ヘルパ
    template <typename ExpectedReply>
    quint64 requestTyped(const PeerIpc::Request& req,
                         std::function<void(const ExpectedReply&)> onReply,
                         ErrorCallback onError = {})
    {
        return request(
            req,
            [cb = std::move(onReply)](const PeerIpc::Reply& reply) {
                if (const auto* typed = std::get_if<ExpectedReply>(&reply); typed && cb) cb(*typed);
            },
            std::move(onError));
    }

    /// 未完了要求に紐付けたコールバックをすべて解除する（停止・世代切替時に古いコールバックを呼ばない）
    void clearCallbacks();

signals:
    void ready();
    void notified(const PeerIpc::Notification& notification);
    /// 使えなくなった（起動の失敗・異常終了・IPC の違反）。detail は診断用（利用者に見せるなら PlainText）
    void failed(PeerProcess::Failure failure, const QString& detail);
    /// 止まった（stop の後、またはどの理由でも、プロセスが終わった後に1回）
    void stopped();

private slots:
    void onReadyReadStdout();
    void onDrainStdout();
    void onReadyReadStderr();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onErrorOccurred(QProcess::ProcessError error);
    void onHelloTimeout();
    void onStopTimeout();

private:
    enum class StopStep { Graceful, Terminated, Killed };
    struct NotRunningPhase {};
    struct StartingPhase {
        PeerConfinement::Reach reach = PeerConfinement::Reach::Internet;
        quint64 helloRequestId = 0;
    };
    struct ReadyPhase {
        PeerIpc::Sandbox sandbox;
    };
    struct StoppingPhase {
        StopStep step = StopStep::Graceful;
        bool failed = false;
    };
    using Phase = std::variant<NotRunningPhase, StartingPhase, ReadyPhase, StoppingPhase>;

    struct PendingRequest {
        PeerIpc::Method method = PeerIpc::Method::Hello;
        ReplyCallback onReply;
        ErrorCallback onError;
    };

    bool isFailed() const;
    void emitStartupFailure(Failure failure, const QString& detail);
    void drainStdout();
    quint64 send(const PeerIpc::Request& request, ReplyCallback onReply = {}, ErrorCallback onError = {});
    void handleMessage(const QByteArray& json);
    void fail(Failure failure, const QString& detail);
    void resetProcess();

    QProcess* m_process = nullptr;
    std::unique_ptr<PeerConfinement> m_confinement;   ///< 起動のときに掛けた権限の制限（プロセスの終わりまで持つ）
    QTimer* m_helloTimer = nullptr;                   ///< 起動時 hello 応答タイムアウト専用
    QTimer* m_stopTimer = nullptr;                    ///< 停止時 terminate→kill 段階タイムアウト専用
    Phase m_phase = NotRunningPhase{};
    quint64 m_generation = 0;
    quint64 m_nextRequestId = 1;
    QHash<quint64, PendingRequest> m_pending;   ///< 応答を待つ要求の番号とメソッド・コールバック
    QByteArray m_buffer;
    qsizetype m_bufferOffset = 0;
    bool m_drainScheduled = false;
    QByteArray m_stderr;                 ///< 標準エラーの先頭（64 KiB まで。保存しない）
};

#endif // PEERPROCESS_H
