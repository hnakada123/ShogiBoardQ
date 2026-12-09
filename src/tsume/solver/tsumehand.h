#ifndef TSUMEHAND_H
#define TSUMEHAND_H

/// @file tsumehand.h
/// @brief 64bit SWAR による詰将棋の攻め方持ち駒表現（証明駒・反証駒・免疫フィルタ共通）

#include <position.h>
#include <types.h>

#include <cstdint>

/// 持ち駒7種（歩・香・桂・銀・金・角・飛、各1バイト・歩が下位）の高速値型。
/// covers() は SWAR 減算で全7種を一括判定する。
struct TsumeHand {
    static constexpr int kKinds = 7;
    std::uint64_t counts = 0;

    constexpr int count(int kind) const noexcept
    {
        return static_cast<int>((counts >> (8 * kind)) & 0x7F);
    }

    constexpr void set(int kind, int value) noexcept
    {
        counts = (counts & ~(std::uint64_t{0xFF} << (8 * kind)))
               | (static_cast<std::uint64_t>(value & 0x7F) << (8 * kind));
    }

    constexpr void add(int kind) noexcept
    {
        counts += std::uint64_t{1} << (8 * kind);
    }

    /// 1枚減らす（持っていなければそのまま）
    constexpr void remove(int kind) noexcept
    {
        if (count(kind) > 0) {
            counts -= std::uint64_t{1} << (8 * kind);
        }
    }

    /// どの種類も other 以上持っているか（SWAR 3命令判定）
    constexpr bool covers(TsumeHand other) const noexcept
    {
        // 種類ごとに最上位ビットを立ててから引くと、足りない種類のビットだけが落ちる（隣の種類から借りない）
        constexpr std::uint64_t kGuard = 0x0080808080808080ULL;
        return (((counts | kGuard) - other.counts) & kGuard) == kGuard;
    }

    /// 種類ごとに、other の枚数に足りなければ増やす
    constexpr void raise(TsumeHand other) noexcept
    {
        for (int kind = 0; kind < kKinds; ++kind) {
            const int otherCount = other.count(kind);
            if (otherCount > count(kind)) {
                set(kind, otherCount);
            }
        }
    }

    /// shogi::Position から指定手番（既定: 攻方=先手）の持ち駒を読み込む
    static TsumeHand fromPosition(const shogi::Position& pos, shogi::Color side = shogi::Color::Black) noexcept
    {
        TsumeHand hand;
        for (int kind = 0; kind < kKinds; ++kind) {
            const int n = pos.hand_count(side, static_cast<shogi::PieceType>(kind + 1));
            hand.set(kind, n);
        }
        return hand;
    }

    constexpr bool operator==(const TsumeHand& other) const noexcept { return counts == other.counts; }
    constexpr bool operator!=(const TsumeHand& other) const noexcept { return counts != other.counts; }
};

#endif // TSUMEHAND_H
