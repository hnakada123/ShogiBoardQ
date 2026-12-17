#ifndef PIECEIMAGEFACE_H
#define PIECEIMAGEFACE_H

/// @file pieceimageface.h
/// @brief 画像の駒（画像を五角形で切り抜いた駒）1枚の描画

#include "piecesetrecipe.h"

#include <QImage>
#include <QList>
#include <QPainterPath>
#include <QPointF>

/**
 * @brief 画像の駒1枚を描く
 *
 * 木地（地の色・木目）の上に画像を五角形で切り抜いて描き、縁と、小さく重ねる駒の文字を上に描く。
 * 後手は駒ごと180°回転する（画像も逆さ）。`uprightForGote` のときは画像だけ正立させる:
 * 「駒の形いっぱいに敷く」は画面で先手と同じ絵に見えるよう五角形の中心で、「木地の駒の上に載せる」は
 * 駒の中での位置（文字を避けた位置）を保つよう画像の中心で回し戻す。文字は駒の向きのまま。
 *
 * 駒の制作のプレビューと保存（`PieceSetGenerator`）、配置の欄（`PieceImagePlacementView`）で共通。
 */
namespace PieceImageFace {

/// 画像の駒1枚を1辺 pixelSize の正方形に描く。labelGlyphs は重ねる文字（`PieceLettering::unitPaths`。
/// 文字を重ねない駒では使わない）。画像の駒でない・輪郭を読めないときは空の画像
QImage render(const PieceSetRecipe& recipe, int pieceIndex, bool gote, int pixelSize,
              const QList<QPainterPath>& labelGlyphs);

/// 1辺 pixelSize の正方形に描いた先手の駒の上での画素の移動量を、位置の割合（offsetX/YPercent の差）にする
QPointF offsetPercentForPixels(int pieceIndex, const QPointF& pixelDelta, int pixelSize);

} // namespace PieceImageFace

#endif // PIECEIMAGEFACE_H
