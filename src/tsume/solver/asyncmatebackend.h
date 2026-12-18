#ifndef ASYNCMATEBACKEND_H
#define ASYNCMATEBACKEND_H

/// @file asyncmatebackend.h
/// @brief 詰将棋探索の非同期バックエンド抽象（IAsyncMateBackend / MateEngineClientBackend / AsyncMateQueryDriver）

#include "matebackend.h"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>

class TsumeMateEngineClient;

/**
 * @brief 詰み問い合わせの非同期バックエンド抽象（外部 USI エンジン・内蔵非同期クライアント等）
 */
class IAsyncMateBackend : public QObject
{
    Q_OBJECT

public:
    explicit IAsyncMateBackend(QObject* parent = nullptr) : QObject(parent) {}
    ~IAsyncMateBackend() override = default;

    /// 問い合わせを送信する。受理できなければ false を返す
    virtual bool ask(const MateQuery& query) = 0;
    /// 進行中の問い合わせを中断する
    virtual void abortQuery() = 0;

signals:
    void answered(const MateAnswer& answer, qint64 elapsedMs);
    void unsupported();
    void timedOut();
    void errorOccurred(const QString& message);
};

/**
 * @brief TsumeMateEngineClient（外部 USI / 内蔵 df-pn 両対応）を IAsyncMateBackend へ適合させるアダプタ
 */
class MateEngineClientBackend final : public IAsyncMateBackend
{
    Q_OBJECT

public:
    explicit MateEngineClientBackend(TsumeMateEngineClient* client, bool forceStrictInfinite = false,
                                     QObject* parent = nullptr);

    bool ask(const MateQuery& query) override;
    void abortQuery() override;

private slots:
    void onClientAnswered(const MateAnswer& answer, qint64 elapsedMs);
    void onClientUnsupported();
    void onClientTimedOut();
    void onClientError(const QString& message, bool duringStartup);

private:
    TsumeMateEngineClient* m_client = nullptr; ///< 非所有
    bool m_forceStrictInfinite = false;
};

/**
 * @brief 任意の MateQuerySource を IAsyncMateBackend で非同期駆動する共通ドライバ
 */
class AsyncMateQueryDriver : public QObject
{
    Q_OBJECT

public:
    enum class TimeoutPolicy {
        ReportUnknown,    ///< タイムアウトを Unknown 応答として source へ渡し継続する
        Abort,            ///< タイムアウトで駆動を中止し timedOut() を発行する
        PauseForRecovery, ///< タイムアウトを Unknown 応答として source へ渡した上で一時停止し timedOut() を発行する
    };

    explicit AsyncMateQueryDriver(IAsyncMateBackend* backend, QObject* parent = nullptr,
                                  TimeoutPolicy timeoutPolicy = TimeoutPolicy::ReportUnknown);

    /// source の駆動を開始する（非所有。finished / unsupported / timedOut / cancel() まで生存させること）
    void run(MateQuerySource* source);
    /// 次の問い合わせ発行を一時停止する（タイムアウト復旧待機用）
    void pause();
    /// 一時停止を解除し、実行中なら次のステップを再開する
    void resume();
    /// 駆動を停止する
    void cancel();
    bool isRunning() const { return m_source != nullptr; }
    bool isPaused() const { return m_paused; }

signals:
    void queryStarted(const MateQuery& query);
    void finished();
    void unsupported();
    void timedOut();

private slots:
    void step();
    void onAnswered(const MateAnswer& answer, qint64 elapsedMs);
    void onUnsupported();
    void onTimedOut();
    void onError(const QString& message);

private:
    IAsyncMateBackend* m_backend = nullptr; ///< 非所有
    MateQuerySource* m_source = nullptr;    ///< 非所有
    TimeoutPolicy m_timeoutPolicy = TimeoutPolicy::ReportUnknown;
    QTimer m_stepTimer;
    QElapsedTimer m_queryTimer;
    bool m_awaiting = false;
    bool m_paused = false;
};

#endif // ASYNCMATEBACKEND_H
