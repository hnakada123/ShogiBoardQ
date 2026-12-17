#ifndef PIECEGRAINGENERATOR_H
#define PIECEGRAINGENERATOR_H

/// @file piecegraingenerator.h
/// @brief 駒面の木目パターン（糸柾・虎斑・絹・流れ・杢）のジオメトリ生成と輪郭クリッピング

#include "piecesetrecipe.h"

#include <QColor>
#include <QList>
#include <QPainterPath>
#include <QPolygonF>
#include <QString>

/**
 * @brief scripts/generate_piece_variants.py の木目生成ロジックの C++ 実装
 *
 * ライブプレビュー時は生の QPainterPath を QPainter クリップ下で高速描画し、
 * SVG 書き出し時は Qt SVG 互換のため五角形輪郭との交差クリッピング＋簡略化を行う。
 */
namespace PieceGrainGenerator {

struct GrainStroke {
    QPainterPath path;
    QColor color;
    qreal opacity = 0.0;
    qreal strokeWidth = 0.0; ///< > 0 ならストローク描画、0 なら塗り潰し描画
};

struct ClippedGrainPath {
    QString svgPathData;
    QColor color;
    qreal opacity = 0.0;
};

/// シード文字列（例: "Sente_fu45.svg"）から決定論的に木目ストローク群を生成する
QList<GrainStroke> buildStrokes(const QString& seedKey, PieceSetRecipe::GrainPattern pattern,
                                const QColor& grainColor, double density);

/// 木目ストローク群を駒の五角形輪郭で厳密に切り抜き、SVG <path d="..."> 形式へ変換する
QList<ClippedGrainPath> clipToPolygon(const QList<GrainStroke>& strokes, const QPolygonF& polygon);

} // namespace PieceGrainGenerator

#endif // PIECEGRAINGENERATOR_H
