#ifndef KIFMOVEGRAMMAR_H
#define KIFMOVEGRAMMAR_H

/// @file kifmovegrammar.h
/// @brief KIF・KI2 の指し手の文字列の文法（"▲７六歩(77)"・"△同　銀成"・"▲５二金右"・"▲５五角打"）

#include <QString>
#include <QStringView>
#include <optional>

#include "shogitypes.h"
#include "usimove.h"

/**
 * @brief KIF・KI2 の指し手の文字列の純粋構文解析
 *
 * KIF の手は「KI2 の手＋移動元の (xy)」なので、同じ文法で読む。
 * 局面の上での解決（移動元の決定）は Ki2MoveNotation::resolveMove() が行う。
 */
namespace KifMoveGrammar {

/// 指し手の文字列を要素に分けたもの。どの駒が動いたかは局面で決まるので、書いてあることだけを持つ
struct MoveText {
    BoardSquare to;               ///< 移動先（「同」だけのときは無効）
    bool sameAsPrevious = false;  ///< 「同」
    Piece piece = Piece::None;    ///< 動かす駒・打つ駒（先手の駒。成駒は成駒で表す）
    QString modifiers;            ///< 右・左・直・上・引・寄（「行」は「上」として読む）
    std::optional<bool> promote;  ///< 「成」なら true、「不成」「生」なら false、書いていなければ nullopt
    bool drop = false;            ///< 「打」
    std::optional<BoardSquare> from;  ///< 移動元（KIF の "(77)"。書いていなければ nullopt）
};

/// 指し手の文字列を読む（先頭の手番の印は飛ばす）。移動先と駒が読めなければ nullopt
[[nodiscard]] std::optional<MoveText> parseMoveText(QStringView text);

} // namespace KifMoveGrammar

#endif // KIFMOVEGRAMMAR_H
