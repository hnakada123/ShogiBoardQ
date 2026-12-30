/// @file branchnodeitem.cpp
/// @brief 分岐ツリーの図の1手の図形の実装

#include "branchnodeitem.h"
#include "themecolors.h"

#include "branchtreeitemroles.h"
#include "plaintooltip.h"
#include "treenodedrawing.h"

#include <QBrush>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QGraphicsEllipseItem>
#include <QGraphicsSimpleTextItem>

BranchNodeItem::BranchNodeItem(int nodeId, int row, int ply, const Content& content, const QPointF& center)
    : m_nodeId(nodeId)
    , m_row(row)
    , m_ply(ply)
    , m_fill(content.fill)
    , m_pen(AppTheme::shade(Qt::black), content.start ? 1.4 : 1.2)
    , m_moveTip(content.tooltip)
{
    const QFontMetrics metrics(content.font);
    const qreal padX = content.start ? 14.0 : 12.0;
    const qreal padY = content.start ? 8.0 : 6.0;
    const qreal width = qMax<qreal>(content.start ? 84.0 : 70.0, metrics.horizontalAdvance(content.label) + padX * 2);
    const qreal height = qMax<qreal>(content.start ? 26.0 : 24.0, metrics.height() + padY * 2);
    m_frame = QRectF(center.x() - width / 2.0, center.y() - height / 2.0, width, height);

    setPath(TreeNodeDrawing::roundedNodePath(m_frame));

    auto* text = new QGraphicsSimpleTextItem(content.label, this);
    text->setFont(content.font);
    text->setBrush(AppTheme::shade(Qt::black));
    const QRectF textRect = text->boundingRect();
    text->setPos(m_frame.center().x() - textRect.width() / 2.0, m_frame.center().y() - textRect.height() / 2.0);

    // 自動化 API が読む（図の中では型付きの値を使う）
    setData(BranchTreeItemRoles::NodeId, nodeId);
    setData(BranchTreeItemRoles::Row, row);
    setData(BranchTreeItemRoles::Ply, ply);

    applyStyle();
    updateToolTip();
}

void BranchNodeItem::setCurrent(bool current)
{
    if (m_current == current) return;
    m_current = current;
    applyStyle();
}

void BranchNodeItem::applyStyle()
{
    QPen pen = m_pen;
    if (m_current) pen.setWidthF(1.8);
    setPen(pen);
    setBrush(m_current ? TreeNodeDrawing::selectedFillColor() : m_fill);
    setZValue(m_current ? 20 : 10);
}

void BranchNodeItem::setComment(const QString& comment)
{
    const QString trimmed = comment.trimmed();
    if (trimmed == m_comment) return;
    m_comment = trimmed;
    if (!m_comment.isEmpty() && !m_commentMarker) {
        m_commentMarker = TreeNodeDrawing::createCommentMarker(m_frame, this);
    }
    if (m_commentMarker) m_commentMarker->setVisible(!m_comment.isEmpty());
    updateToolTip();
}

void BranchNodeItem::setCollapsedBadge(int hiddenCount, const QColor& textColor)
{
    m_collapsed = true;
    m_pen.setStyle(Qt::DashLine);
    QFont badgeFont = TreeNodeDrawing::baseFont(9);
    (void)TreeNodeDrawing::createRightBadge(m_frame, QStringLiteral("▸ +%1").arg(hiddenCount),
                                            badgeFont, textColor, 6.0, this);
    applyStyle();
    updateToolTip();
}

void BranchNodeItem::updateToolTip()
{
    QStringList sections{m_moveTip};
    if (!m_comment.isEmpty()) sections.append(TreeNodeDrawing::truncateTooltipComment(m_comment));
    if (m_collapsed) {
        QString& last = sections.last();
        if (!last.isEmpty()) last += QLatin1Char('\n');
        last += QCoreApplication::translate("BranchTreeView", "（ダブルクリックで展開）");
    }
    setToolTip(plainToolTip(sections));
}
