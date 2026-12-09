#ifndef BOARDINPUTROUTE_H
#define BOARDINPUTROUTE_H

/// @file boardinputroute.h
/// @brief 盤で指した手の行き先（動作状態ごとに、受け付けるか・どう処理するかを決める）

#include "boardlocation.h"
#include "usimove.h"

/**
 * @brief 盤の操作（BoardInteractionController）が、つまむ・指すたびに問い合わせる行き先
 *
 * 主画面では動作状態（局面編集・変化の記録・対局・通信対局）ごとに行き先が決まり、
 * 詰将棋を解くダイアログでは解答の受け付け、定跡手のダイアログでは指した手の知らせが行き先になる。
 * すべての位置は型安全な BoardLocation / BoardSquare で受け渡す。
 */
class BoardInputRoute
{
public:
    virtual ~BoardInputRoute() = default;

    /// 盤の駒をつまめるか（人間が指せる手番か。局面編集中は常に true）
    virtual bool acceptsInput() const = 0;
    /// 局面編集中か（両方の駒・駒台・駒箱を動かせる。合法な移動先は出さず、右クリックで成り・不成を替える）
    virtual bool isEditing() const { return false; }
    /// つまんだ駒の行き先が決まった。結果は BoardInteractionController::onMoveApplied で返す
    virtual void submit(const BoardLocation& from, const BoardLocation& to) = 0;
    /// 局面編集中に盤上の square を右クリックした。駒の成・不成・先後を巡らせる
    /// （局面編集をしない行き先は何もしない）
    virtual void cycle(BoardSquare square) { Q_UNUSED(square) }
};

#endif // BOARDINPUTROUTE_H
