#ifndef FMVLEGALCORE_INTERNAL_H
#define FMVLEGALCORE_INTERNAL_H

/// @file fmvlegalcore_internal.h
/// @brief 合法手判定 内部ヘルパー（分割ファイル間で共有）

#include "fmvposition.h"
#include "fmvtypes.h"
#include "piecerules.h"

namespace fmv {
namespace detail {

/// 成り段か（段は0始まり）
constexpr bool isPromotionZone(Turn side, int rank) noexcept
{
    return PieceRules::inPromotionZone(side, rank + 1);
}

/// 行き所のない段か（段は0始まり）。盤上の移動では強制成り、駒打ちでは打てない段
constexpr bool isDeadSquare(Turn side, PieceKind kind, int rank) noexcept
{
    return PieceRules::isDeadSquare(makePiece(side, kind), rank + 1);
}

/// 筋マスク（0..8 筋それぞれの 9 マスを 1 にしたビットボード）
constexpr std::array<Bitboard81, kBoardSize> makeFileMasks() noexcept
{
    std::array<Bitboard81, kBoardSize> masks{};
    for (int f = 0; f < kBoardSize; ++f) {
        Bitboard81 bb;
        for (int r = 0; r < kBoardSize; ++r) {
            bb.set(toSquare(f, r));
        }
        masks[static_cast<std::size_t>(f)] = bb;
    }
    return masks;
}

inline constexpr std::array<Bitboard81, kBoardSize> kFileMasks = makeFileMasks();

/// 指定色・駒種で打ち込み可能な段マスク（行き所のない段を除外）
constexpr Bitboard81 makeDropRankMask(Turn side, PieceKind kind) noexcept
{
    Bitboard81 bb;
    for (int r = 0; r < kBoardSize; ++r) {
        if (isDeadSquare(side, kind, r)) continue;
        for (int f = 0; f < kBoardSize; ++f) {
            bb.set(toSquare(f, r));
        }
    }
    return bb;
}

/// 指定色の指定筋に歩があるか（筋は0始まり）
inline bool hasPawnOnFile(const EnginePosition& pos, Turn side, int file) noexcept
{
    return (pos.pieceOcc[turnIndex(side)][static_cast<std::size_t>(PieceKind::Pawn)]
            & kFileMasks[static_cast<std::size_t>(file)]).any();
}

/// 歩打ちで直接王手になるか
inline bool givesDirectPawnCheck(const EnginePosition& pos, Turn side, const Move& m) noexcept
{
    if (m.kind != MoveKind::Drop || m.piece != PieceKind::Pawn) {
        return false;
    }

    const Square opKing = pos.kingSq[turnIndex(opponent(side))];
    if (opKing == kInvalidSquare) {
        return false;
    }

    const int forward = (side == Turn::Black) ? -1 : 1;
    const int pawnFile = squareFile(m.to);
    const int pawnRank = squareRank(m.to);
    const int expectedKingRank = pawnRank + forward;

    return squareFile(opKing) == pawnFile && squareRank(opKing) == expectedKingRank;
}

} // namespace detail
} // namespace fmv

#endif // FMVLEGALCORE_INTERNAL_H
