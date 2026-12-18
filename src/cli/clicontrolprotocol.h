#ifndef CLICONTROLPROTOCOL_H
#define CLICONTROLPROTOCOL_H

/// @file clicontrolprotocol.h
/// @brief 長時間 CLI コマンド共通の stdin 制御行（stop / exclude / seed / donor / epitope）ディスパッチャ

#include <QObject>
#include <QString>

#include <functional>

class CliStopWatcher;

/**
 * @brief CliStopWatcher の停止通知・制御行をコールバックへ振り分ける共通プロトコル受信役
 */
class CliControlProtocol : public QObject
{
    Q_OBJECT

public:
    struct Handlers {
        std::function<void()> onStop;
        std::function<void(const QString&)> onExclude;
        std::function<void(const QString&)> onSeed;
        std::function<void(const QString&)> onDonor;
        std::function<void(const QString&)> onEpitope;
    };

    explicit CliControlProtocol(Handlers handlers, QObject* parent = nullptr);

    /// watcher の stopRequested / lineReceived をメンバ関数ポインタ接続で購読する
    void bind(CliStopWatcher& watcher);

private slots:
    void onStopRequested();
    void onControlLine(const QString& line);

private:
    Handlers m_handlers;
};

#endif // CLICONTROLPROTOCOL_H
