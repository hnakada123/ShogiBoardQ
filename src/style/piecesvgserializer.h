#ifndef PIECESVGSERIALIZER_H
#define PIECESVGSERIALIZER_H

/// @file piecesvgserializer.h
/// @brief 駒面のパス化 SVG シリアライズと単一駒のライブプレビュー描画

#include <QByteArray>
#include <QColor>
#include <QIcon>
#include <QPainterPath>
#include <QPen>
#include <QString>
#include <QtGlobal>

struct PieceSetRecipe;
struct PieceStandardShape;

namespace PieceSvgSerializer {

/// 肉付けの線（文字と同じ色で輪郭をなぞる。幅 0 なら線なし）
QPen thickeningPen(const QColor& ink, qreal width);

/// QPainterPath を SVG の d 属性文字列へ変換する
QString painterPathToSvgData(const QPainterPath& path);

/// 1 枚の文字の駒をライブプレビュー用 QIcon へ描画する
QIcon renderSinglePreview(const PieceSetRecipe& recipe, const PieceStandardShape& shape,
                          const QPainterPath& glyphPath, int pieceIndex, bool gote, int pixelSize);

/// 1 枚の文字の駒をフォント非依存のパス化 SVG バイト列へシリアライズする
QByteArray serializeSvgPiece(const PieceSetRecipe& recipe, const PieceStandardShape& shape,
                             const QPainterPath& glyphPath, int pieceIndex, bool gote);

} // namespace PieceSvgSerializer

#endif // PIECESVGSERIALIZER_H
