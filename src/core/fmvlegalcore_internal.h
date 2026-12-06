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
inline bool isPromotionZone(Turn side, int rank) noexcept
{
    return PieceRules::inPromotionZone(side, rank + 1);
}

/// 行き所のない段か（段は0始まり）。盤上の移動では強制成り、駒打ちでは打てない段
inline bool isDeadSquare(Turn side, PieceKind kind, int rank) noexcept
{
    return PieceRules::isDeadSquare(makePiece(side, kind), rank + 1);
}

/// 指定色の指定筋に歩があるか（筋は0始まり）
inline bool hasPawnOnFile(const EnginePosition& pos, Turn side, int file) noexcept
{
    Bitboard81 pawnBB = pos.pieceOcc[turnIndex(side)][static_cast<std::size_t>(PieceKind::Pawn)];
    while (pawnBB.any()) {
        const Square sq = pawnBB.popFirst();
        if (squareFile(sq) == file) {
            return true;
        }
    }
    return false;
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
