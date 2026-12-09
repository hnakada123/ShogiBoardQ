#ifndef FMVATTACKS_H
#define FMVATTACKS_H

/// @file fmvattacks.h
/// @brief 表とビット演算による利き計算

#include "fmvbitboard81.h"
#include "fmvposition.h"
#include "fmvtypes.h"

namespace fmv {

/// 指定マスsqを攻撃しているattacker色の駒のビットボードを返す
Bitboard81 attackersTo(const EnginePosition& pos, Square sq, Turn attacker) noexcept;

/// 指定占有状態occupiedのもとでsqを攻撃しているattacker色の駒を返す（ignoreSqの駒は無視する）
Bitboard81 attackersTo(const EnginePosition& pos, Square sq, Turn attacker,
                       const Bitboard81& occupied, Square ignoreSq = kInvalidSquare) noexcept;

/// 攻撃駒を1枚見つけた時点で終了する、利きの有無の判定
bool isSquareAttacked(const EnginePosition& pos, Square sq, Turn attacker) noexcept;

/// 指定占有状態occupiedのもとでsqがattacker色の駒に攻撃されているか（ignoreSqの駒は無視する）
bool isSquareAttacked(const EnginePosition& pos, Square sq, Turn attacker,
                      const Bitboard81& occupied, Square ignoreSq = kInvalidSquare) noexcept;

/// 駒種・方向・障害物からfrom→toの利きを判定（成りや自玉の安全確認は含まない）
bool pieceAttacksSquare(const EnginePosition& pos, Turn side, PieceKind piece,
                        Square from, Square to) noexcept;

/// 盤上に障害物がないと仮定したときの駒の利き（飛び越し反則の検出や方向判定用）
bool pieceAttacksSquareUnblocked(Turn side, PieceKind piece,
                                 Square from, Square to) noexcept;

/// 玉の隣接8方向のうち盤内のマス集合
Bitboard81 kingStepTargets(Square sq) noexcept;

/// 2マス間のマス（両端を除く。直線・斜線上でなければ空）
Bitboard81 betweenSquares(Square a, Square b) noexcept;

/// side側の玉に対してピンされている味方駒のビットボードを返す
Bitboard81 pinnedPieces(const EnginePosition& pos, Turn side) noexcept;

} // namespace fmv

#endif // FMVATTACKS_H
