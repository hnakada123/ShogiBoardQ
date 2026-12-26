#ifndef TSUMEEDITRANDOM_H
#define TSUMEEDITRANDOM_H

/// @file tsumeeditrandom.h
/// @brief 詰将棋の候補局面を作るときの乱数の選び方（逆算と盤面編集で共通）
///
/// std::uniform_int_distribution・std::shuffle などの選び方は標準ライブラリ（libstdc++・libc++・MSVC）ごとに違い、
/// 同じ種でも OS ごとに別の探索になる。種を決めた生成を同じにするため、乱数 std::mt19937_64（列は規格で決まっている）
/// から値を選ぶ方法はここで決める。列は libstdc++（GCC 15）と同じ。

#include <types.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <random>
#include <vector>

namespace TsumeEditRandom {

/// a * b（128ビット）の上位64ビット
inline std::uint64_t multiplyHigh(std::uint64_t a, std::uint64_t b)
{
    constexpr std::uint64_t kLow32 = 0xFFFFFFFFU;
    const std::uint64_t cross1 = (a >> 32) * (b & kLow32);
    const std::uint64_t cross2 = (a & kLow32) * (b >> 32);
    const std::uint64_t middle = (((a & kLow32) * (b & kLow32)) >> 32) + (cross1 & kLow32) + (cross2 & kLow32);
    return (a >> 32) * (b >> 32) + (cross1 >> 32) + (cross2 >> 32) + (middle >> 32);
}

/// 0〜bound-1 の整数（どの値も同じ確率。Lemire の方法）。bound は 1 以上
inline std::uint64_t randBelow(std::mt19937_64& rng, std::uint64_t bound)
{
    std::uint64_t x = rng();
    // x * bound の下位64ビットが端数。端数の偏る分は引き直す
    if (x * bound < bound) {
        const std::uint64_t threshold = (0 - bound) % bound;
        while (x * bound < threshold) x = rng();
    }
    return multiplyHigh(x, bound);
}

/// lo〜hi（両端を含む）の整数。lo >= hi なら lo
inline int randInt(std::mt19937_64& rng, int lo, int hi)
{
    if (lo >= hi) return lo;
    const auto span = static_cast<std::uint64_t>(static_cast<std::int64_t>(hi) - lo) + 1;
    return static_cast<int>(lo + static_cast<std::int64_t>(randBelow(rng, span)));
}

/// 0 以上 1 未満の実数
inline double randUnit(std::mt19937_64& rng)
{
    return static_cast<double>(rng() >> 11) * 0x1p-53;
}

/// percent % の確率で true
inline bool randChance(std::mt19937_64& rng, int percent)
{
    return randInt(rng, 0, 99) < percent;
}

/// [first, last) を並べ替える（1つの乱数から2つずつ入れ替え先を選ぶ）
template <typename Iterator>
void shuffleRange(Iterator first, Iterator last, std::mt19937_64& rng)
{
    using Offset = typename std::iterator_traits<Iterator>::difference_type;
    const auto count = static_cast<std::uint64_t>(std::distance(first, last));
    const auto swapAt = [first](std::uint64_t a, std::uint64_t b) {
        std::iter_swap(first + static_cast<Offset>(a), first + static_cast<Offset>(b));
    };
    std::uint64_t i = 1;
    if (count > 0 && count % 2 == 0) {
        swapAt(i, randBelow(rng, 2));
        ++i;
    }
    for (; i < count; i += 2) {
        const std::uint64_t second = i + 2;
        const std::uint64_t both = randBelow(rng, (i + 1) * second);
        swapAt(i, both / second);
        swapAt(i + 1, both % second);
    }
}

template <typename T>
void shuffleList(std::vector<T>& items, std::mt19937_64& rng)
{
    shuffleRange(items.begin(), items.end(), rng);
}

/// ランダムに駒種（歩〜飛）を選ぶ（詰将棋で使いやすい駒にやや重み付け）
inline shogi::PieceType randomUsefulPiece(std::mt19937_64& rng)
{
    using shogi::PieceType;
    static constexpr PieceType kWeighted[] = {
        PieceType::Gold, PieceType::Gold, PieceType::Gold,
        PieceType::Silver, PieceType::Silver, PieceType::Silver,
        PieceType::Rook, PieceType::Rook,
        PieceType::Bishop, PieceType::Bishop,
        PieceType::Knight, PieceType::Knight,
        PieceType::Lance, PieceType::Lance,
        PieceType::Pawn, PieceType::Pawn
    };
    return kWeighted[static_cast<std::size_t>(randInt(rng, 0, static_cast<int>(std::size(kWeighted)) - 1))];
}

} // namespace TsumeEditRandom

#endif // TSUMEEDITRANDOM_H
