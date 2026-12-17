#ifndef PIECESURFACEPAINTER_H
#define PIECESURFACEPAINTER_H

/// @file piecesurfacepainter.h
/// @brief 制作する駒の木地（地の色・縁・木目）の描画

#include <QPen>

class QPainter;
struct PieceSetRecipe;
struct PieceStandardShape;

/**
 * @brief 駒の木地を五角形の座標で描く
 *
 * 文字の駒のプレビュー（`PieceSetGenerator`）と画像の駒（`PieceImageFace`）で共通。
 * 描く前に `begin()` で、五角形の座標から画素への変換を painter に掛ける。
 */
namespace PieceSurfacePainter {

/// 1辺 pixelSize の正方形へ描くための変換（拡大と、駒の種類・先後の変換）を掛ける
void begin(QPainter& painter, const PieceStandardShape& shape, int pixelSize);

/// 地の色（グラデーション）・縁・木目を描く。後手も画面の上から下への光にそろえる
void paint(QPainter& painter, const PieceSetRecipe& recipe, const PieceStandardShape& shape, int pieceIndex,
           bool gote);

/// 縁の線（幅 0 なら線なし）
QPen edgePen(const PieceSetRecipe& recipe);

} // namespace PieceSurfacePainter

#endif // PIECESURFACEPAINTER_H
