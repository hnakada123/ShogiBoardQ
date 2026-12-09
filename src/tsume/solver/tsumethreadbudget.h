#ifndef TSUMETHREADBUDGET_H
#define TSUMETHREADBUDGET_H

/// @file tsumethreadbudget.h
/// @brief 内蔵探索の追加スレッド予算 RAII ガード（TsumeComputeBudget へ委譲）

#include "tsumecomputescheduler.h"

/// 内蔵探索の追加スレッドを共有する。呼出元のワーカーも 1 本に数える。
/// 複数のダイアログや並列 df-pn との同時探索でも CPU コアを過負荷にしない。
class TsumeThreadBudget
{
public:
    explicit TsumeThreadBudget(int maximum = 4) noexcept
        : m_grant(TsumeComputeBudget::acquire(maximum))
    {
    }

    ~TsumeThreadBudget() = default;
    TsumeThreadBudget(const TsumeThreadBudget&) = delete;
    TsumeThreadBudget& operator=(const TsumeThreadBudget&) = delete;

    int threads() const noexcept { return m_grant.totalThreads(); }

private:
    TsumeComputeBudget::Grant m_grant;
};

#endif // TSUMETHREADBUDGET_H
