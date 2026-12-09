#ifndef TSUMEPARALLELPROOFSEARCH_H
#define TSUMEPARALLELPROOFSEARCH_H

/// @file tsumeparallelproofsearch.h
/// @brief 空間ピグー混雑課金＋獲得免疫結論共有＋ポートフォリオによる常駐並列 df-pn 探索

#include "position.h"
#include "tsumeproofnumbersearch.h"
#include "tsumeproofshared.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

/**
 * @brief 常駐ワーカースレッドプールによる並列証明数探索（df-pn）
 *
 * 各ワーカーが確保済み ProofTable バッファを再利用し、以下の 3 機構を組み合わせて並列高速化する:
 *  1) 空間ピグー混雑課金（CongestionTable）: 浅層で他ワーカー探索中の枝へ課税し自動で別枝へ散開
 *  2) 獲得免疫結論共有（SharedLemmaHub）: 経路非依存の確定 Proof / Refutation を低頻度バッチ同期
 *  3) ポートフォリオ多様化＋暫定最短手数共有（sharedBestPlies）: Worker 0 は標準設定で下限性能を保証
 *
 * 3 本の停止フラグを StopGroup で全ワーカーへ直接伝播することで 2ms ポーリングを撤廃し、
 * 競合時も再利用可能な単一ソルバスロットから貸し出すことで巨大表の都度確保を排除する。
 */
class TsumeParallelProofSearch
{
public:
    using Result = TsumeProofNumberSearch::Result;
    using Status = TsumeProofNumberSearch::Status;
    static constexpr int kNoPlyLimit = TsumeProofNumberSearch::kNoPlyLimit;

    /// 既定スレッド数（論理スレッドの半分を [1, 4] に収める）
    static int defaultThreadCount();

    /// アプリ全体で共有する常駐並列プールを取得する（TsumeComputeScheduler 経由で単一管理）
    static std::shared_ptr<TsumeParallelProofSearch> acquireSharedPool();

    explicit TsumeParallelProofSearch(int threads = defaultThreadCount());
    ~TsumeParallelProofSearch();
    TsumeParallelProofSearch(const TsumeParallelProofSearch&) = delete;
    TsumeParallelProofSearch& operator=(const TsumeParallelProofSearch&) = delete;

    int threadCount() const { return m_threadCount; }

    /// 進行中の探索へ中断を要求する（アプリ終了時のクリーンアップ用）
    void requestAbort();

    /// position から attacker が maxPlies 手以内に詰ませられるかを並列 df-pn で調べる
    Result solve(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                 const std::atomic_bool& stop, const std::atomic_bool* alsoStop = nullptr);

    /// solve() と同じに調べ、最短手数の詰みには手順 Result::line も求める
    Result solveLine(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                     const std::atomic_bool& stop, const std::atomic_bool* alsoStop = nullptr);

private:
    Result runSearch(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                     const std::atomic_bool& stop, const std::atomic_bool* alsoStop, bool wantLine);
    Result runPooledSingle(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                           const std::atomic_bool& stop, const std::atomic_bool* alsoStop, bool wantLine);
    Result collectResult(bool wantLine, bool externallyStopped) const;
    void configureWorkers();
    void workerLoop(int workerIndex);

    int m_threadCount = 1;
    std::mutex m_busyMutex;

    TsumeProof::SharedLemmaHub m_hub;
    TsumeProof::CongestionTable m_congestion;
    std::atomic<int> m_sharedBestPlies{TsumeProof::kUnlimited};
    std::atomic_bool m_abortedPermanently{false};
    std::atomic_bool m_localStop{false};
    std::atomic<int> m_winner{-1};

    std::vector<TsumeProofNumberSearch> m_solvers;
    std::vector<Result> m_results;
    std::vector<std::thread> m_threads;

    // 競合時・単スレッド時の再利用ソルバプール（都度の巨大表確保を回避）
    std::mutex m_fallbackMutex;
    std::vector<std::unique_ptr<TsumeProofNumberSearch>> m_fallbackIdle;

    // 現在のジョブ引数（m_busyMutex 保持中のみ更新）
    shogi::Position m_jobPos;
    shogi::Color m_jobAttacker = shogi::Color::Black;
    int m_jobMaxPlies = kNoPlyLimit;
    int m_jobTimeLimitMs = 0;
    bool m_jobWantLine = false;
    const std::atomic_bool* m_jobStop = nullptr;
    const std::atomic_bool* m_jobAlsoStop = nullptr;

    std::mutex m_syncMutex;
    std::condition_variable m_cvStart;
    std::condition_variable m_cvDone;
    std::uint64_t m_epoch = 0;
    int m_activeWorkers = 0;
    bool m_shutdown = false;
};

#endif // TSUMEPARALLELPROOFSEARCH_H
