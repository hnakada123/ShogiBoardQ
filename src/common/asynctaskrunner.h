#ifndef ASYNCTASKRUNNER_H
#define ASYNCTASKRUNNER_H

/// @file asynctaskrunner.h
/// @brief 世代番号・協調キャンセル・進捗通知・例外封じ込め付きの単発バックグラウンド実行器

#include "threadtypes.h"

#include <QFutureWatcher>
#include <QObject>
#include <QPromise>
#include <QThreadPool>
#include <QtConcurrentRun>

#include <cstdint>
#include <optional>
#include <utility>

/**
 * @brief ネスト QEventLoop を使わずに重い処理を別スレッドへ逃がす汎用ランナー
 *
 * - 新しい start() / startWithProgress() や cancel() で世代番号を進め、古い完了結果を自動的に捨てる
 * - CancelFlag による協調キャンセルをワーカーへ渡す
 * - ワーカー内の例外を封じ込め、fallback() の戻り値として安全に UI スレッドへ返す
 * - 破棄時はキャンセルフラグを立てて完了通知を切断する（UI スレッドをブロックしない）
 * - connect*() はメンバ関数ポインタ接続のみを使う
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

    /// 進捗範囲通知を受け取るスロットをメンバ関数ポインタで接続する
    template <typename Receiver, typename Slot>
    void connectProgressRange(Receiver* receiver, Slot slot)
    {
        QObject::connect(&m_watcher, &QFutureWatcher<T>::progressRangeChanged, receiver, slot);
    }

    /// 進捗値通知を受け取るスロットをメンバ関数ポインタで接続する
    template <typename Receiver, typename Slot>
    void connectProgressValue(Receiver* receiver, Slot slot)
    {
        QObject::connect(&m_watcher, &QFutureWatcher<T>::progressValueChanged, receiver, slot);
    }

    /// 前の実行を無効化して新しいタスクを開始する。task は (CancelFlag) -> T、fallback は () -> T
    template <typename Task, typename Fallback>
    std::uint64_t start(Task&& task, Fallback&& fallback)
    {
        return start(QThreadPool::globalInstance(), std::forward<Task>(task), std::forward<Fallback>(fallback));
    }

    /// 指定スレッドプール上で新しいタスクを開始する（pool が nullptr なら既定プール）
    template <typename Task, typename Fallback>
    std::uint64_t start(QThreadPool* pool, Task&& task, Fallback&& fallback)
    {
        cancel();
        m_activeGeneration = m_generation;
        CancelFlag cancelFlag = makeCancelFlag();
        m_cancel = cancelFlag;
        auto taskFn = std::forward<Task>(task);
        auto fallbackFn = std::forward<Fallback>(fallback);
        QThreadPool* targetPool = pool ? pool : QThreadPool::globalInstance();
        m_watcher.setFuture(QtConcurrent::run(
            targetPool,
            [fn = std::move(taskFn), fb = std::move(fallbackFn), cancelFlag = std::move(cancelFlag)]() mutable -> T {
                try {
                    return fn(cancelFlag);
                } catch (...) {
                    return fb();
                }
            }));
        return m_generation;
    }

    /// 前の実行を無効化して進捗付きタスクを開始する。task は (QPromise<T>&, CancelFlag) -> void、fallback は () -> T
    template <typename Task, typename Fallback>
    std::uint64_t startWithProgress(Task&& task, Fallback&& fallback)
    {
        cancel();
        m_activeGeneration = m_generation;
        CancelFlag cancelFlag = makeCancelFlag();
        m_cancel = cancelFlag;
        auto taskFn = std::forward<Task>(task);
        auto fallbackFn = std::forward<Fallback>(fallback);
        m_watcher.setFuture(QtConcurrent::run(
            [fn = std::move(taskFn), fb = std::move(fallbackFn),
             cancelFlag = std::move(cancelFlag)](QPromise<T>& promise) mutable {
                try {
                    fn(promise, cancelFlag);
                } catch (...) {
                    promise.addResult(fb());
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
        if (m_watcher.isRunning()) m_watcher.cancel();
    }

    /// 進行中タスクを無効化・キャンセルし、完了するまで待つ（デストラクタ等での安全な終了用）
    void cancelAndWait()
    {
        cancel();
        m_watcher.cancel();
        if (m_watcher.isRunning()) m_watcher.waitForFinished();
    }

    /// 世代は維持したまま協調キャンセルを要求する（完了スロットでキャンセル結果を受け取る用途）
    void requestStop()
    {
        if (m_cancel) m_cancel->store(true, std::memory_order_relaxed);
        m_watcher.cancel();
    }

    /// 協調キャンセルを要求し、ワーカー完了まで待つ（世代は維持する）
    void requestStopAndWait()
    {
        requestStop();
        if (m_watcher.isRunning()) m_watcher.waitForFinished();
    }

    /// 最新世代のタスクが開始済みで、まだ結果取得・キャンセルされていないか（完了シグナル配送待ちを含む）
    bool isPending() const noexcept
    {
        return m_activeGeneration != 0 && m_activeGeneration == m_generation;
    }

    /// 最新世代のタスクが実行中か
    bool isRunning() const
    {
        return isPending() && m_watcher.isRunning();
    }

    /// 最新世代のタスクが完了済みか（キャンセルによる結果なしを含む）
    bool isActiveGenerationFinished() const
    {
        return m_activeGeneration != 0 && m_activeGeneration == m_generation
            && m_watcher.future().isValid() && !m_watcher.isRunning();
    }

    /// 最新世代のタスクが完了済みで結果を取り出せるか
    bool isReady() const
    {
        return isActiveGenerationFinished() && !m_watcher.isCanceled() && m_watcher.future().resultCount() > 0;
    }

    /// 最新世代のタスクが watcher 側キャンセルまたは結果なしで終了したか
    bool wasWatcherCanceled() const
    {
        return m_watcher.isCanceled() || m_watcher.future().resultCount() == 0;
    }

    /// 完了済みの結果を取り出す（古い世代や未完了・結果なしなら nullopt）
    std::optional<T> takeResult()
    {
        if (!isActiveGenerationFinished()) return std::nullopt;
        m_activeGeneration = 0;
        m_cancel.reset();
        if (wasWatcherCanceled()) return std::nullopt;
        return m_watcher.result();
    }

private:
    QFutureWatcher<T> m_watcher;
    CancelFlag m_cancel;
    std::uint64_t m_generation = 0;
    std::uint64_t m_activeGeneration = 0;
};

#endif // ASYNCTASKRUNNER_H
