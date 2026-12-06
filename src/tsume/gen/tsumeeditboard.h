#ifndef TSUMEEDITBOARD_H
#define TSUMEEDITBOARD_H

/// @file tsumeeditboard.h
/// @brief 片玉詰将棋（先手攻め・後手玉）の編集・逆算用プリミティブ（gen 専任）

#include "tsumeedittypes.h"

#include <position.h>
#include <types.h>

#include <vector>

namespace TsumeEditBoard {

/// 盤上と攻方（先手）持駒から盤面規則（40駒保存則・二歩・行き所のない駒・Limits）を検証し、
/// addRemainingToDefenderHand に従って玉方（後手）持駒と手番を確定させる。
bool finalizeSingleKingPosition(shogi::Position& pos, shogi::Color sideToMove,
                                const Limits& limits,
                                bool enforceLimits = true, bool requireAttackPiece = true);

/// 後手玉に王手している攻方（先手）駒のマス一覧（O(1) ビットボード演算）
std::vector<int> findBlackCheckers(const shogi::Position& pos, int whiteKingSq);

/// pieceSq に置くと kingSq の後手玉に王手をかけられる攻方駒種一覧（成香・成桂含む）
std::vector<shogi::PieceType> checkingPieceTypesFor(int pieceSq, int kingSq,
                                                    const shogi::Position& pos);

} // namespace TsumeEditBoard

#endif // TSUMEEDITBOARD_H
