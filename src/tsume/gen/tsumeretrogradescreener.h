#ifndef TSUMERETROGRADESCREENER_H
#define TSUMERETROGRADESCREENER_H

/// @file tsumeretrogradescreener.h
/// @brief 逆算成長フェーズ用の事前選別ポリシー（gen 専任、TsumeLocalSolver の純粋探索プリミティブを使用）

#include "mateoracle.h"

#include <QString>

#include <atomic>
#include <random>

class TsumeLocalSolver;

namespace TsumeRetrogradeScreener {

/// 逆算成長フェーズ用の事前ふるい分け結果
enum class Outcome {
    Reject,         ///< 使わない
    Solved,         ///< 内蔵探索で詰み手順まで求めた
    DeferToEngine,  ///< 外部エンジンに判定させる
};

/// 逆算成長フェーズ用の事前選別（確定不詰・早詰・泥沼を弾き、短〜中手数は PV まで直接抽出）
Outcome screen(TsumeLocalSolver& solver,
               const QString& sfen, int targetMoves, int minDesiredPlies, int maxPliesReached,
               bool fromRepair, int stepTimeoutMs, std::mt19937_64& rng,
               const std::atomic_bool& stop, MateAnswer* solvedOut);

} // namespace TsumeRetrogradeScreener

#endif // TSUMERETROGRADESCREENER_H
