#ifndef TREENODEDRAWING_H
#define TREENODEDRAWING_H

/// @file treenodedrawing.h
/// @brief 分岐ツリー・定跡ツリーで共有するノード描画定数・色・書体・装飾生成・枝パス構築ヘルパ

#include "shogitypes.h"

#include <QColor>
#include <QFont>
#include <QPainterPath>
#include <QRectF>
#include <QString>

class QGraphicsEllipseItem;
class QGraphicsItem;
class QGraphicsSimpleTextItem;

namespace TreeNodeDrawing {

inline constexpr qreal kCornerRadius = 8.0;
inline constexpr qreal kCommentMarkerSize = 8.0;
inline constexpr int kTooltipCommentMaxChars = 400;

QColor selectedFillColor();
QColor rootFillColor();
QColor moverFillColor(Turn mover);
QColor commentMarkerColor();

QFont baseFont(int pointSize);
QFont moveLabelFont(bool isActualMove);
QFont subLabelFont();

QPainterPath roundedNodePath(const QRectF &frame);

/// 枠の右上にコメント印（青い丸）を生成する
QGraphicsEllipseItem *createCommentMarker(const QRectF &frame, QGraphicsItem *parent,
                                          qreal size = kCommentMarkerSize);

/// 枠の右外側に折りたたみ／未展開バッジを生成する
QGraphicsSimpleTextItem *createRightBadge(const QRectF &frame, const QString &text, const QFont &font,
                                          const QColor &textColor, qreal margin, QGraphicsItem *parent);

/// ツールチップ表示用にコメントを規定文字数で省略する
QString truncateTooltipComment(const QString &comment);

/// 親ノード枠から子ノード枠へ角丸エルボー枝パスを構築する
QPainterPath buildElbowEdgePath(const QRectF &fromRect, const QRectF &toRect, bool centerSameLane);

} // namespace TreeNodeDrawing

#endif // TREENODEDRAWING_H
