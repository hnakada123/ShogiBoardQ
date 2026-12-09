#ifndef TSUMECOMPUTESCHEDULER_H
#define TSUMECOMPUTESCHEDULER_H

/// @file tsumecomputescheduler.h
/// @brief 詰将棋内蔵探索（反復深化＋並列 df-pn）の統合スレッド予算・常駐プールスケジューラ

#include "position.h"
#include "tsumeproofnumbersearch.h"

#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <memory>

class TsumeParallelProofSearch;

/**
 * @brief プロセス全体で共有する詰将棋探索の追加スレッド予算（RAII 取得・自動返却）
 *
 * 反復深化探索（Hayanagi）と並列 df-pn 探索が同じ予算カウンタを共有し、
 * 複数ダイアログや並列レースによる CPU オーバーサブスクリプションを防ぐ。
 */
class TsumeComputeBudget
{
public:
    class Grant
    {
    public:
        Grant() = default;
        explicit Grant(int extra) noexcept : m_extra(extra) {}
        ~Grant() { release(); }

        Grant(const Grant&) = delete;
        Grant& operator=(const Grant&) = delete;

        Grant(Grant&& other) noexcept
            : m_extra(other.m_extra)
        {
            other.m_extra = 0;
        }
        Grant& operator=(Grant&& other) noexcept
        {
            if (this != &other) {
                release();
                m_extra = other.m_extra;
                other.m_extra = 0;
            }
            return *this;
        }

        int extraThreads() const noexcept { return m_extra; }
        int totalThreads() const noexcept { return 1 + m_extra; }

        void release() noexcept
        {
            if (m_extra > 0) {
                s_extraThreads.fetch_sub(m_extra, std::memory_order_release);
                m_extra = 0;
            }
        }

    private:
        int m_extra = 0;
    };

    /// 追加スレッド予算の上限（呼び出し元スレッド 1 本を除く）
    static int maxExtraThreads() noexcept
    {
        return std::clamp(QThread::idealThreadCount() / 2, 1, 4) - 1;
    }

    /// 最大 maximum 本（呼び出し元含む）までのスレッド予算を非ブロックで取得する
    static Grant acquire(int maximum = 4) noexcept
    {
        const int limit = maxExtraThreads();
        const int wantExtra = std::max(0, maximum - 1);
        int used = s_extraThreads.load(std::memory_order_acquire);
        int granted = 0;
        do {
            granted = std::clamp(limit - used, 0, wantExtra);
        } while (granted > 0
                 && !s_extraThreads.compare_exchange_weak(used, used + granted,
                                                          std::memory_order_acq_rel,
                                                          std::memory_order_acquire));
        return Grant(granted);
    }

private:
    inline static std::atomic_int s_extraThreads{0};
};

/**
 * @brief 詰将棋探索用の単一常駐スケジューラ（非同期タスクプール＋常駐並列 df-pn プール）
 *
 * 以前の DualTsumeSearchRunner::s_sharedProofPool と TsumeParallelProofSearch の独立プールを統合し、
 * アプリ終了時の qAddPostRoutine クリーンアップも 1 か所に集約する。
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

    /// 非同期探索（反復深化・df-pn ラッパ）を実行する共有 QThreadPool
    QThreadPool* taskPool() { return &m_taskPool; }

    /// 共有の常駐並列 df-pn プール
    std::shared_ptr<TsumeParallelProofSearch> proofPool() const { return m_proofPool; }

    /// 並列 df-pn 探索を実行する（スレッド予算協調＋再利用フォールバック付き）
    TsumeProofNumberSearch::Result runProofSearch(const shogi::Position& position, shogi::Color attacker,
                                                  int maxPlies, int timeLimitMs, bool wantLine,
                                                  const std::atomic_bool& stop,
                                                  const std::atomic_bool* alsoStop = nullptr);

    /// 取得済み proofPool 上でスレッド予算と協調しながら並列 df-pn を実行する（ワーカースレッド安全）
    static TsumeProofNumberSearch::Result runProofOn(TsumeParallelProofSearch& pool,
                                                     const shogi::Position& position, shogi::Color attacker,
                                                     int maxPlies, int timeLimitMs, bool wantLine,
                                                     const std::atomic_bool& stop,
                                                     const std::atomic_bool* alsoStop = nullptr);

    /// 進行中の探索へ中断を要求する（アプリ終了時のクリーンアップ用）
    void requestAbort();

private:
    QThreadPool m_taskPool;
    std::shared_ptr<TsumeParallelProofSearch> m_proofPool;
};

#endif // TSUMECOMPUTESCHEDULER_H
