#ifndef PIECESTANDARDSHAPE_H
#define PIECESTANDARDSHAPE_H

/// @file piecestandardshape.h
/// @brief 標準の駒の輪郭（五角形と、駒の種類ごとの大きさ・向きの変換）

#include <QPolygonF>
#include <QString>
#include <QStringList>
#include <QTransform>

/**
 * @brief 標準の駒（`:/pieces/Sente_|Gote_<駒ID>45.svg`）から読んだ駒の輪郭
 *
 * 五角形は駒の種類によらず同じ座標で、駒の種類ごとの大きさと後手の180°回転は変換で表す。
 * 駒面（木地・文字・画像）は五角形の座標で描き、変換を掛けて 45×45 の駒の枠に置く。
 * 駒の制作（文字の駒 `PieceSetGenerator`・画像の駒 `PieceImageFace`）で共通。
 */
struct PieceStandardShape {
    QString pointsText;          ///< SVG の points 属性（書き出しでそのまま使う）
    QPolygonF polygon;           ///< 五角形（変換を掛ける前の座標）
    QStringList transformAttrs;  ///< SVG の transform 属性（外側から順）
    QTransform transform;        ///< 五角形の座標から 45×45 の駒の枠への変換

    /// 駒の番号（`PieceSetRecipe::pieceId` の並び）と先後の輪郭。読めなければ nullptr。1度読んだら覚える
    static const PieceStandardShape* forPiece(int pieceIndex, bool gote);
};

#endif // PIECESTANDARDSHAPE_H
