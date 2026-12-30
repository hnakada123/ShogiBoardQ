#ifndef ENGINEMOVEDELAY_H
#define ENGINEMOVEDELAY_H

/// @file enginemovedelay.h
/// @brief 対局のエンジンが、手番になってから指すまでに置く間

/**
 * @brief 手番になってから指すまでの最短の時間（1手ごとに範囲の中から選ぶ）
 *
 * 弱い設定のエンジンはすぐに答えを出すので、間を置かないと人間が相手の手を見落としやすい。
 * 0〜0 なら間を置かず、答えが出たら指す。
 */
struct EngineMoveDelay {
    int minMs = 0;
    int maxMs = 0;

    bool isEnabled() const { return maxMs > 0; }
};

#endif // ENGINEMOVEDELAY_H
