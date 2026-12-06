#ifndef POSITIONEDITRULES_H
#define POSITIONEDITRULES_H

/// @file positioneditrules.h
/// @brief 局面編集の規則（盤・駒台・駒箱の間の移動、右クリックの成・不成・先後の巡回、盤を空にする）

#include <QPoint>
#include <optional>

#include "boardlocation.h"
#include "shogiposition.h"
#include "shogitypes.h"

class ShogiBoard;

/**
 * @brief 局面編集の操作を、局面（Position）を変える関数として持つ
 *
 * 位置は型安全な BoardLocation（盤上・先手駒台・後手駒台・駒箱）で表す（表示座標 QPoint の
 * オーバーロードは BoardCoordinates 経由で委譲する）。指し手の合法性は見ず、置けない形（玉を持ち駒にする・
 * 二歩・味方の駒の上・駒台に無い駒・玉を取る）だけを断る。行き所のない段に置いた歩・香・桂は成駒にする
 * （PieceRules::isDeadSquare）。編集中の駒配置は手番を変えない。
 */
namespace PositionEditRules {

/// from の駒を to へ動かした局面。駒箱の駒は pieceBoxSide の駒として置く。動かせなければ nullopt
std::optional<Position> moved(const Position& position, const BoardLocation& from, const BoardLocation& to,
                              Turn pieceBoxSide = Turn::Black);
std::optional<Position> moved(const Position& position, const QPoint& from, const QPoint& to,
                              Turn pieceBoxSide = Turn::Black);

// --- 盤への反映 ---

/// moved の局面を盤に反映する。動かせなければ盤を変えず false
bool apply(ShogiBoard& board, const BoardLocation& from, const BoardLocation& to, Turn pieceBoxSide = Turn::Black);
bool apply(ShogiBoard& board, const QPoint& from, const QPoint& to, Turn pieceBoxSide = Turn::Black);
/// 盤上のマスの駒を、先手の生駒 → 成駒 → 後手の生駒 → 成駒の順に巡らせる（行き所のない段・二歩になる形は飛ばす）。
/// 駒が無い・盤外・巡らせられなければ盤を変えず false
bool cyclePiece(ShogiBoard& board, BoardSquare square);
/// 盤上・両駒台を空にする（全部の駒が動くので、局面を丸ごと置き換えて知らせる）
void clear(ShogiBoard& board);

} // namespace PositionEditRules

#endif // POSITIONEDITRULES_H
