#ifndef TSUMETHREADBUDGET_H
#define TSUMETHREADBUDGET_H

/// @file tsumethreadbudget.h
/// @brief 内蔵探索の追加スレッド予算 RAII ガード（Shidare の shogi::TsumeThreadBudget へのエイリアス）

#include <tsume_solver.h>

/// 内蔵探索の追加スレッドを共有する。呼出元のワーカーも 1 本に数える。
/// 複数のダイアログや並列 df-pn との同時探索でも CPU コアを過負荷にしない。
using TsumeThreadBudget = shogi::TsumeThreadBudget;

#endif // TSUMETHREADBUDGET_H
