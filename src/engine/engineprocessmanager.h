#ifndef ENGINEPROCESSMANAGER_H
#define ENGINEPROCESSMANAGER_H

/// @file engineprocessmanager.h
/// @brief 将棋エンジンプロセス管理クラスの定義

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <memory>

/**
 * @brief 将棋エンジンのプロセスの起動・終了と、1行ずつの送受信
 *
 * USI の解釈はしない（UsiProtocolMachine / UsiEngineSession）。stopProcessAsync は稼働中プロセスへ quit を送り
 * （commandSent で通知）、プロセスを手放して応答がなければ terminate・kill まで進める。手放した後のプロセスの出力は受け取らない。
 */
class EngineProcessManager : public QObject
{
    Q_OBJECT

public:
    explicit EngineProcessManager(QObject* parent = nullptr);
    ~EngineProcessManager() override;

    /// 非同期に起動する。戻り値は要求の受付、完了は processStarted で知らせる
    [[nodiscard]] bool startProcessAsync(const QString& engineFile);
    /// 稼働中プロセスへ quit を送り（commandSent で通知）、プロセスを手放す（応答がなければ terminate・kill まで進める）
    void stopProcessAsync();
    /// 手放したプロセスが quit を受け取って終わるのを、合わせて msecs まで待つ（イベントループを回さずに
    /// 終わる CLI が、終了の前に呼ぶ。待たないと quit を書き出す前にプロセスを強制終了する）
    static void waitForRetiredProcesses(int msecs);
    bool isRunning() const;
    QString currentEnginePath() const { return m_currentEnginePath; }

    /// 1行送り、成功すれば commandSent で知らせて true（未起動・改行含む・書込失敗は false）
    bool sendCommand(const QString& command);

    /// ログに出す識別（"E1"・"black"・エンジン名）
    void setLogIdentity(const QString& engineTag, const QString& sideTag, const QString& engineName = QString());
    /// ログの行頭（"[E1/black] エンジン名"）
    QString logPrefix() const;

signals:
    void processStarted();
    /// 手放す前にプロセスが終わった（異常終了）
    void processExited();
    /// 標準出力の1行
    void dataReceived(const QString& line);
    /// 標準エラーの1行
    void stderrReceived(const QString& line);
    void commandSent(const QString& command);
    void processError(QProcess::ProcessError error, const QString& errorMessage);

private slots:
    void onReadyReadStdout();
    void onReadyReadStderr();
    void onProcessError(QProcess::ProcessError error);
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);

private:
    /// 未読の行が残っていれば、イベントループを回してから続きを読む
    void scheduleMoreReading();
    void stopProcessAsyncInternal(bool emitCommandSent);

    std::unique_ptr<QProcess> m_process;
    QTimer m_readMoreTimer;
    QString m_currentEnginePath;
    QString m_logEngineTag;
    QString m_logSideTag;
    QString m_logEngineName;
    static constexpr int kMaxLinesPerChunk = 64; ///< 1回の読み取りで処理する最大行数
    /// 1行の長さの上限（長手数の詰み手順・MultiPV の info でも数十KB。改行を出さないエンジンでメモリを使い切らない）
    static constexpr qint64 kMaxLineBytes = 1024 * 1024;
    bool m_discardingLongLine = false; ///< 上限を超えた行の残りを、行の終わりまで読み捨てている
};

#endif // ENGINEPROCESSMANAGER_H
