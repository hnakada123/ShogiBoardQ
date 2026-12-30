/// @file treenodedrawing.cpp
/// @brief 分岐ツリー・定跡ツリー共通のノード描画・枝パス構築の実装

#include "treenodedrawing.h"
#include "themecolors.h"

#include "movefont.h"
#include "texttruncate.h"

#include <QApplication>
#include <QBrush>
#include <QGraphicsEllipseItem>
#include <QGraphicsSimpleTextItem>
#include <QPen>

namespace TreeNodeDrawing {

QColor selectedFillColor()
{
    // 手番の色の塗りに混ざらないよう、暗い配色では明るめの黄にする
    return AppTheme::isDark() ? QColor(0x75, 0x66, 0x08) : QColor(255, 235, 80);
}

QColor rootFillColor()
{
    return AppTheme::shade(QColor(235, 235, 235));
}

QColor moverFillColor(Turn mover)
{
    return mover == Turn::Black ? AppTheme::shade(QColor(196, 230, 255)) : AppTheme::shade(QColor(255, 223, 196));
}

QColor commentMarkerColor()
{
    return AppTheme::shade(QColor(60, 130, 220));
}

QFont baseFont(int pointSize)
{
    return QFont(QApplication::font().family(), pointSize);
}

QFont moveLabelFont(bool isActualMove)
{
    const QFont f = baseFont(10);
    return isActualMove ? MoveFont::font(f) : f;
}

QFont subLabelFont()
{
    return baseFont(8);
}

QPainterPath roundedNodePath(const QRectF &frame)
{
    QPainterPath path;
    path.addRoundedRect(frame, kCornerRadius, kCornerRadius);
    return path;
}

QGraphicsEllipseItem *createCommentMarker(const QRectF &frame, QGraphicsItem *parent, qreal size)
{
    auto *marker = new QGraphicsEllipseItem(frame.right() - size - 3.0, frame.top() + 3.0, size, size, parent);
    marker->setBrush(commentMarkerColor());
    marker->setPen(QPen(AppTheme::shade(Qt::white), 1.0));
    return marker;
}

QGraphicsSimpleTextItem *createRightBadge(const QRectF &frame, const QString &text, const QFont &font,
                                          const QColor &textColor, qreal margin, QGraphicsItem *parent)
{
    auto *badge = new QGraphicsSimpleTextItem(text, parent);
    badge->setFont(font);
    badge->setBrush(textColor);
    const QRectF br = badge->boundingRect();
    badge->setPos(frame.right() + margin, frame.center().y() - br.height() / 2.0);
    return badge;
}

QString truncateTooltipComment(const QString &comment)
{
    return TextTruncate::truncateWithEllipsis(comment.trimmed(), kTooltipCommentMaxChars);
}

QPainterPath buildElbowEdgePath(const QRectF &fromRect, const QRectF &toRect, bool centerSameLane)
{
    const qreal ay = fromRect.center().y();
    const qreal by = toRect.center().y();

    QPainterPath path;
    if (qFuzzyCompare(ay, by)) {
        const QPointF a = centerSameLane ? fromRect.center() : QPointF(fromRect.right(), ay);
        const QPointF b = centerSameLane ? toRect.center() : QPointF(toRect.left(), by);
        path.moveTo(a);
        path.cubicTo(QPointF(a.x() + 8.0, a.y()), QPointF(b.x() - 8.0, b.y()), b);
    } else {
        const qreal xm = (fromRect.center().x() + toRect.center().x()) / 2.0;
        const qreal r = qMin<qreal>(8.0, qMax<qreal>(1.0, (toRect.left() - fromRect.right()) / 4.0));
        const qreal dir = (by > ay) ? 1.0 : -1.0;
        path.moveTo(fromRect.right(), ay);
        path.lineTo(xm - r, ay);
        path.quadTo(QPointF(xm, ay), QPointF(xm, ay + dir * r));
        path.lineTo(xm, by - dir * r);
        path.quadTo(QPointF(xm, by), QPointF(xm + r, by));
        path.lineTo(toRect.left(), by);
    }
    return path;
}

} // namespace TreeNodeDrawing
