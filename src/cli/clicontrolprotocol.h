#ifndef CLICONTROLPROTOCOL_H
#define CLICONTROLPROTOCOL_H

/// @file clicontrolprotocol.h
/// @brief 長時間 CLI コマンド共通の stdin 制御行（stop および登録プレフィックス）ディスパッチャ

#include <QList>
#include <QObject>
#include <QString>

#include <functional>

class CliStopWatcher;

/**
 * @brief CliStopWatcher の停止通知・制御行を汎用プレフィックス登録に基づきコールバックへ振り分ける受信役
 */
class CliControlProtocol : public QObject
{
    Q_OBJECT

public:
    using StopHandler = std::function<void()>;
    using PrefixHandler = std::function<void(const QString&)>;

    explicit CliControlProtocol(StopHandler onStop = {}, QObject* parent = nullptr);

    /// 停止通知コールバックを設定する
    void setStopHandler(StopHandler onStop);

    /// "<command> <payload>" 形式の制御行ハンドラを登録する（同じ command は上書き）
    void registerPrefix(QString command, PrefixHandler handler);

    /// watcher の stopRequested / lineReceived をメンバ関数ポインタ接続で購読する
    void bind(CliStopWatcher& watcher);

private slots:
    void onStopRequested();
    void onControlLine(const QString& line);

private:
    struct PrefixEntry {
        QString prefix;
        PrefixHandler handler;
    };

    StopHandler m_onStop;
    QList<PrefixEntry> m_prefixes;
};

#endif // CLICONTROLPROTOCOL_H
