#ifndef FMVTYPES_H
#define FMVTYPES_H

/// @file fmvtypes.h
/// @brief EngineMoveValidator 内部型定義（header-only）

#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>

#include "shogitypes.h"

namespace fmv {

enum class MoveKind : std::uint8_t { Board = 0, Drop = 1 };

using Square = std::uint8_t;
constexpr Square kInvalidSquare = 0xFF;
constexpr int kBoardSize = 9;
constexpr int kSquareNb = 81;

struct Move {
    Square from = kInvalidSquare;
    Square to = kInvalidSquare;
    PieceKind piece = PieceKind::Pawn;
    MoveKind kind = MoveKind::Board;
    bool promote = false;
};

struct MoveList {
    static constexpr int kMaxMoves = 600;
    static_assert(std::is_trivially_destructible_v<Move>);

    /// スタック確保時の 600 要素ゼロ初期化（約 3KB）を避ける未初期化ストレージ
    struct Storage {
        alignas(Move) std::byte raw[sizeof(Move) * static_cast<std::size_t>(kMaxMoves)];

        const Move& operator[](std::size_t i) const noexcept
        {
            return *std::launder(reinterpret_cast<const Move*>(raw + i * sizeof(Move)));
        }

        Move& operator[](std::size_t i) noexcept
        {
            return *std::launder(reinterpret_cast<Move*>(raw + i * sizeof(Move)));
        }

        void emplace(std::size_t i, const Move& m) noexcept
        {
            ::new (static_cast<void*>(raw + i * sizeof(Move))) Move(m);
        }
    };

    Storage moves;
    int size = 0;

    void clear() noexcept { size = 0; }

    bool push(const Move& m) noexcept
    {
        if (size >= kMaxMoves) {
            return false;
        }
        moves.emplace(static_cast<std::size_t>(size), m);
        ++size;
        return true;
    }
};

constexpr int squareFile(Square sq) noexcept
{
    return static_cast<int>(sq) % kBoardSize;
}

constexpr int squareRank(Square sq) noexcept
{
    return static_cast<int>(sq) / kBoardSize;
}

constexpr Square toSquare(int file, int rank) noexcept
{
    return static_cast<Square>(rank * kBoardSize + file);
}

} // namespace fmv

#endif // FMVTYPES_H
