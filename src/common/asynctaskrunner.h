#ifndef ASYNCTASKRUNNER_H
#define ASYNCTASKRUNNER_H

/// @file asynctaskrunner.h
/// @brief 世代番号・協調キャンセル・例外封じ込め付きの単発バックグラウンド実行器

#include "threadtypes.h"

#include <QFutureWatcher>
#include <QObject>
#include <QtConcurrentRun>

#include <cstdint>
#include <optional>
#include <utility>

/**
 * @brief ネスト QEventLoop を使わずに重い処理を別スレッドへ逃がす汎用ランナー
 *
 * - 新しい start() や cancel() で世代番号を進め、古い完了結果を自動的に捨てる
 * - CancelFlag による協調キャンセルをワーカーへ渡す
 * - ワーカー内の例外を封じ込め、fallback() の戻り値として安全に UI スレッドへ返す
 * - 破棄時はキャンセルフラグを立てて完了通知を切断する（UI スレッドをブロックしない）
 * - connectFinished() はメンバ関数ポインタ接続のみを使う
 */
template <typename T>
class AsyncTaskRunner
{
public:
    AsyncTaskRunner() = default;

    ~AsyncTaskRunner()
    {
        cancel();
        m_watcher.disconnect();
    }

    AsyncTaskRunner(const AsyncTaskRunner&) = delete;
    AsyncTaskRunner& operator=(const AsyncTaskRunner&) = delete;

    /// バックグラウンド完了通知を受け取るスロットをメンバ関数ポインタで接続する
    template <typename Receiver, typename Slot>
    void connectFinished(Receiver* receiver, Slot slot)
    {
        QObject::connect(&m_watcher, &QFutureWatcher<T>::finished, receiver, slot);
    }

    /// 前の実行を無効化して新しいタスクを開始する。task は (CancelFlag) -> T、fallback は () -> T
    template <typename Task, typename Fallback>
    std::uint64_t start(Task&& task, Fallback&& fallback)
    {
        cancel();
        m_activeGeneration = m_generation;
        CancelFlag cancelFlag = makeCancelFlag();
        m_cancel = cancelFlag;
        auto taskFn = std::forward<Task>(task);
        auto fallbackFn = std::forward<Fallback>(fallback);
        m_watcher.setFuture(QtConcurrent::run(
            [fn = std::move(taskFn), fb = std::move(fallbackFn), cancelFlag = std::move(cancelFlag)]() mutable -> T {
                try {
                    return fn(cancelFlag);
                } catch (...) {
                    return fb();
                }
            }));
        return m_generation;
    }

    /// 進行中・未取得のタスクを無効化し、協調キャンセルフラグを立てる
    void cancel()
    {
        ++m_generation;
        m_activeGeneration = 0;
        if (m_cancel) m_cancel->store(true, std::memory_order_relaxed);
        m_cancel.reset();
    }

    /// 最新世代のタスクが実行中か
    bool isRunning() const
    {
        return m_activeGeneration != 0 && m_activeGeneration == m_generation && m_watcher.isRunning();
    }

    /// 最新世代のタスクが完了済みで結果を取り出せるか
    bool isReady() const
    {
        return m_activeGeneration != 0 && m_activeGeneration == m_generation
            && m_watcher.future().isValid() && !m_watcher.isRunning();
    }

    /// 完了済みの結果を取り出す（古い世代や未完了なら nullopt）
    std::optional<T> takeResult()
    {
        if (!isReady()) return std::nullopt;
        m_activeGeneration = 0;
        m_cancel.reset();
        return m_watcher.result();
    }

private:
    QFutureWatcher<T> m_watcher;
    CancelFlag m_cancel;
    std::uint64_t m_generation = 0;
    std::uint64_t m_activeGeneration = 0;
};

#endif // ASYNCTASKRUNNER_H
