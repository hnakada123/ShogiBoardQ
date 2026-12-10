#ifndef TSUMECOMPUTESCHEDULER_H
#define TSUMECOMPUTESCHEDULER_H

/// @file tsumecomputescheduler.h
/// @brief 詰将棋内蔵探索（Shidare）の非同期タスクプール・常駐並列 df-pn プール管理

#include <QThreadPool>

#include <memory>

namespace shogi {
class TsumeParallelDfpnSearch;
}

/**
 * @brief 詰将棋探索用の単一常駐スケジューラ（Qt 非同期タスクプール＋Shidare 常駐並列 df-pn プール）
 *
 * 探索のスレッド予算・並列 df-pn・反復深化との協調は Shidare（shidare_tsume）が担い、
 * 本クラスは Qt 側の QThreadPool とアプリ終了時の qAddPostRoutine クリーンアップを提供する。
 */
class TsumeComputeScheduler
{
public:
    /// アプリ全体で共有する常駐スケジューラを取得する
    static std::shared_ptr<TsumeComputeScheduler> shared();

    explicit TsumeComputeScheduler(int dfpnThreads = 0);
    ~TsumeComputeScheduler();
    TsumeComputeScheduler(const TsumeComputeScheduler&) = delete;
    TsumeComputeScheduler& operator=(const TsumeComputeScheduler&) = delete;

    /// 非同期探索（Shidare 呼び出しラッパ）を実行する共有 QThreadPool
    QThreadPool* taskPool() { return &m_taskPool; }

    /// 共有の常駐並列 df-pn プール（Shidare 側インスタンス）
    std::shared_ptr<shogi::TsumeParallelDfpnSearch> proofPool() const { return m_proofPool; }

    /// 進行中の探索へ中断を要求する（アプリ終了時のクリーンアップ用）
    void requestAbort();

private:
    QThreadPool m_taskPool;
    std::shared_ptr<shogi::TsumeParallelDfpnSearch> m_proofPool;
};

#endif // TSUMECOMPUTESCHEDULER_H
