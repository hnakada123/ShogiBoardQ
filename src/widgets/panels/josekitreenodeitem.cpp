/// @file josekitreenodeitem.cpp
/// @brief 定跡ツリーの1ノード図形と見た目生成ヘルパの実装

#include "josekitreenodeitem.h"
#include "themecolors.h"

#include "plaintooltip.h"
#include "treenodedrawing.h"

#include <QBrush>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <QLocale>

namespace {
constexpr qreal kMarkerSize = 7.5;
constexpr qreal kAccentWidth = 4.0;
QColor searchFill() { return AppTheme::shade(QColor(210, 245, 210)); }
QColor transpositionPenColor() { return AppTheme::shade(QColor(125, 70, 200)); }
QColor searchPenColor() { return AppTheme::shade(QColor(35, 145, 70)); }

/// 合流（⇄）・循環（↻）の印の書体。枠の右下に置く
QFont cornerMarkFont(const QFont &subFont)
{
    QFont f = subFont;
    f.setBold(true);
    return f;
}

/// 印の幅。印のある手は、文字がそこへ掛からないよう枠の右にこの幅を空ける
qreal cornerMarkWidth(const QFont &subFont)
{
    const QFontMetricsF metrics(cornerMarkFont(subFont));
    return qMax(metrics.horizontalAdvance(QStringLiteral("⇄")), metrics.horizontalAdvance(QStringLiteral("↻")));
}

QString formatSignedEval(int value)
{
    return value > 0 ? QStringLiteral("+%1").arg(value) : QString::number(value);
}
} // namespace

JosekiTreeNodeItem::JosekiTreeNodeItem(int nodeId, int parentNodeId, int row, int ply,
                                       const Content &content, const QPointF &center)
    : m_nodeId(nodeId)
    , m_parentNodeId(parentNodeId)
    , m_row(row)
    , m_ply(ply)
    , m_isOmittedChip(content.isOmittedChip)
    , m_fill(content.fill)
    , m_basePen(content.isOmittedChip ? AppTheme::shade(QColor(110, 120, 130)) : AppTheme::shade(QColor(Qt::black)),
                content.isRoot ? 1.5 : 1.1)
{
    if (content.isOmittedChip || content.isTransposition || content.isCycle) {
        m_basePen.setStyle(Qt::DashLine);
    }

    const QFontMetrics labelMetrics(content.labelFont);
    const QFontMetrics subMetrics(content.subFont);
    const bool hasSub = !content.subLabel.isEmpty();
    const qreal leftAccentPad = content.evalAccent ? (kAccentWidth + 4.0) : 0.0;
    const qreal rightMarkPad = (content.isTransposition || content.isCycle) ? cornerMarkWidth(content.subFont) : 0.0;
    const qreal padX = content.isRoot ? 13.0 : 11.0;
    const qreal padY = hasSub ? 4.5 : (content.isRoot ? 7.0 : 5.5);

    auto *labelItem = new QGraphicsSimpleTextItem(content.label, this);
    labelItem->setFont(content.labelFont);
    labelItem->setBrush(AppTheme::shade(content.isOmittedChip ? QColor(70, 85, 100) : QColor(Qt::black)));
    const QRectF lr = labelItem->boundingRect();

    QGraphicsSimpleTextItem *subItem = nullptr;
    QRectF sr;
    if (hasSub) {
        subItem = new QGraphicsSimpleTextItem(content.subLabel, this);
        subItem->setFont(content.subFont);
        subItem->setBrush(AppTheme::shade(QColor(65, 75, 85)));
        sr = subItem->boundingRect();
    }

    const qreal labelW = qMax<qreal>(labelMetrics.horizontalAdvance(content.label), lr.width());
    const qreal subW = hasSub ? qMax<qreal>(subMetrics.horizontalAdvance(content.subLabel), sr.width()) : 0.0;
    const qreal minW = content.isRoot ? 84.0 : (content.isOmittedChip ? 76.0 : 74.0);
    const qreal width = qMax<qreal>(minW, qMax(labelW, subW) + padX * 2.0 + leftAccentPad + rightMarkPad);
    const qreal textH = hasSub ? (lr.height() + sr.height() + 1.0) : lr.height();
    const qreal minH = hasSub ? 36.0 : (content.isRoot ? 26.0 : 24.0);
    const qreal height = qMax<qreal>(minH, textH + padY * 2.0);
    m_frame = QRectF(center.x() - width / 2.0, center.y() - height / 2.0, width, height);

    setPath(TreeNodeDrawing::roundedNodePath(m_frame));

    const qreal textCenterX = m_frame.center().x() + leftAccentPad * 0.35 - rightMarkPad * 0.5;
    if (subItem) {
        const qreal totalH = lr.height() + sr.height() + 1.0;
        const qreal topY = m_frame.center().y() - totalH / 2.0;
        labelItem->setPos(textCenterX - lr.width() / 2.0, topY);
        subItem->setPos(textCenterX - sr.width() / 2.0, topY + lr.height() + 1.0);
    } else {
        labelItem->setPos(textCenterX - lr.width() / 2.0, m_frame.center().y() - lr.height() / 2.0);
    }

    buildDecorations(content);
    if (!content.tooltip.isEmpty()) setToolTip(content.tooltip);
    setAcceptHoverEvents(true);
    applyStyle();
}

void JosekiTreeNodeItem::buildDecorations(const Content &content)
{
    if (content.evalAccent) {
        const QRectF barRect(m_frame.left() + 3.0, m_frame.top() + 4.0, kAccentWidth, m_frame.height() - 8.0);
        auto *bar = new QGraphicsRectItem(barRect, this);
        bar->setBrush(*content.evalAccent);
        bar->setPen(Qt::NoPen);
    }

    if (content.hasComment) {
        (void)TreeNodeDrawing::createCommentMarker(m_frame, this, kMarkerSize);
    }

    if (content.isTransposition || content.isCycle) {
        const QString symbol = content.isCycle ? QStringLiteral("↻") : QStringLiteral("⇄");
        auto *mark = new QGraphicsSimpleTextItem(symbol, this);
        mark->setFont(cornerMarkFont(content.subFont));
        mark->setBrush(content.isCycle ? AppTheme::shade(QColor(175, 85, 35)) : transpositionPenColor());
        const QRectF mr = mark->boundingRect();
        mark->setPos(m_frame.right() - mr.width() - 3.0, m_frame.bottom() - mr.height() - 1.0);
    }

    if (!content.rightBadge.isEmpty()) {
        (void)TreeNodeDrawing::createRightBadge(m_frame, content.rightBadge, content.subFont,
                                                content.badgeTextColor, 5.0, this);
    }
}

void JosekiTreeNodeItem::setSelectedNode(bool selected)
{
    if (m_selected == selected) return;
    m_selected = selected;
    applyStyle();
}

void JosekiTreeNodeItem::setTranspositionHighlight(bool highlighted)
{
    if (m_transpositionHighlighted == highlighted) return;
    m_transpositionHighlighted = highlighted;
    applyStyle();
}

void JosekiTreeNodeItem::setSearchMatch(bool matched)
{
    if (m_searchMatched == matched) return;
    m_searchMatched = matched;
    applyStyle();
}

void JosekiTreeNodeItem::applyStyle()
{
    QPen pen = m_basePen;
    QColor fill = m_fill;
    qreal z = 10.0;

    if (m_searchMatched) {
        fill = searchFill();
        pen.setColor(searchPenColor());
        pen.setWidthF(1.7);
        z = 15.0;
    }
    if (m_transpositionHighlighted) {
        pen.setColor(transpositionPenColor());
        pen.setStyle(Qt::SolidLine);
        pen.setWidthF(2.2);
        z = 18.0;
    }
    if (m_selected) {
        fill = TreeNodeDrawing::selectedFillColor();
        pen.setWidthF(2.0);
        z = 22.0;
    }

    setPen(pen);
    setBrush(fill);
    setZValue(z);
}

// ============================================================
// 見た目生成ヘルパ
// ============================================================

QFont JosekiTreeNodeItem::baseFont(int pointSize)
{
    return TreeNodeDrawing::baseFont(pointSize);
}

QFont JosekiTreeNodeItem::labelFont(bool isMove)
{
    return TreeNodeDrawing::moveLabelFont(isMove);
}

QFont JosekiTreeNodeItem::subFont()
{
    return TreeNodeDrawing::subLabelFont();
}

QString JosekiTreeNodeItem::formatSubLabel(const JosekiTree::Node &node, SubLabelMode mode)
{
    if (node.id == 0 || mode == SubLabelMode::None) return QString();
    const bool hasEval = (node.bookMove.value != 0 || node.bookMove.depth > 0);
    switch (mode) {
    case SubLabelMode::None:
        return QString();
    case SubLabelMode::RatioAndValue: {
        QStringList parts;
        if (node.ratioPercent) parts.append(QStringLiteral("%1%").arg(QString::number(*node.ratioPercent, 'f', 1)));
        if (hasEval) parts.append(formatSignedEval(node.bookMove.value));
        if (parts.isEmpty() && node.bookMove.frequency > 0) {
            parts.append(QLocale().toString(node.bookMove.frequency));
        }
        return parts.join(QLatin1Char(' '));
    }
    case SubLabelMode::ValueAndDepth:
        if (!hasEval) return QString();
        if (node.bookMove.depth > 0) {
            return QStringLiteral("%1 (d%2)").arg(formatSignedEval(node.bookMove.value)).arg(node.bookMove.depth);
        }
        return formatSignedEval(node.bookMove.value);
    case SubLabelMode::Frequency:
        if (node.bookMove.frequency <= 0) return QString();
        if (node.ratioPercent) {
            return QStringLiteral("%1 (%2%)")
                .arg(QLocale().toString(node.bookMove.frequency), QString::number(*node.ratioPercent, 'f', 1));
        }
        return QLocale().toString(node.bookMove.frequency);
    }
    return QString();
}

std::optional<QColor> JosekiTreeNodeItem::evalAccentColor(const JosekiTree::Node &node)
{
    if (node.id == 0) return std::nullopt;
    if (node.bookMove.value == 0 && node.bookMove.depth == 0) return std::nullopt;
    const qint64 rawScore = node.bookMove.value;
    const qint64 senteScore = (node.mover == Turn::Black) ? rawScore : -rawScore;
    if (senteScore >= 150) return AppTheme::shade(QColor(43, 125, 233));
    if (senteScore <= -150) return AppTheme::shade(QColor(217, 83, 79));
    return AppTheme::shade(QColor(76, 175, 80));
}

QString JosekiTreeNodeItem::buildTooltip(const JosekiTree::Snapshot &snapshot, const JosekiTree::Node &node)
{
    if (node.id == 0) {
        return plainToolTip({QCoreApplication::translate("JosekiTreeView", "起点局面（%1手目）").arg(node.ply),
                             node.afterSfen});
    }
    QStringList head;
    head.append(QCoreApplication::translate("JosekiTreeView", "%1手目 %2").arg(node.ply).arg(node.tooltipMove));
    if (!node.nextMoveLabel.isEmpty()) {
        head.append(QCoreApplication::translate("JosekiTreeView", "予想応手: %1").arg(node.nextMoveLabel));
    }

    QStringList stats;
    if (node.bookMove.value != 0 || node.bookMove.depth > 0) {
        stats.append(QCoreApplication::translate("JosekiTreeView", "評価値: %1 / 深さ: %2")
                         .arg(formatSignedEval(node.bookMove.value))
                         .arg(node.bookMove.depth));
    }
    if (node.bookMove.frequency > 0 || node.ratioPercent) {
        QString freqText = QCoreApplication::translate("JosekiTreeView", "出現頻度: %1")
                               .arg(QLocale().toString(node.bookMove.frequency));
        if (node.ratioPercent) freqText += QStringLiteral(" (%1%)").arg(QString::number(*node.ratioPercent, 'f', 1));
        stats.append(freqText);
    }

    QStringList sections{head.join(QLatin1Char('\n'))};
    if (!stats.isEmpty()) sections.append(stats.join(QLatin1Char('\n')));

    const QString comment = TreeNodeDrawing::truncateTooltipComment(node.bookMove.comment);
    if (!comment.isEmpty()) sections.append(comment);

    QStringList hints;
    if (node.isTransposition) {
        if (const JosekiTree::Node *target = snapshot.nodeAt(node.transpositionTargetId)) {
            hints.append(QCoreApplication::translate("JosekiTreeView", "⇄ 合流: %1手目 %2 の局面と同一")
                             .arg(target->ply)
                             .arg(target->label.isEmpty()
                                      ? QCoreApplication::translate("JosekiTreeView", "起点局面")
                                      : target->label));
        }
    } else if (node.isCycle) {
        hints.append(QCoreApplication::translate("JosekiTreeView", "↻ 先祖の同一局面へ循環するため展開停止"));
    } else if (node.hasUnexpandedChildren) {
        hints.append(QCoreApplication::translate("JosekiTreeView", "▸ ダブルクリックでここからさらに展開"));
    }
    if (!hints.isEmpty()) sections.append(hints.join(QLatin1Char('\n')));
    return plainToolTip(sections);
}

QPen JosekiTreeNodeItem::edgePenFor(const JosekiTree::Node *toNode, bool omitted, bool weightEnabled)
{
    if (omitted) return QPen(AppTheme::shade(QColor(145, 155, 165)), 1.0, Qt::DashLine);
    if (toNode && toNode->onCurrentKifuPath) return QPen(AppTheme::shade(QColor(40, 110, 210)), 2.6);
    if (weightEnabled && toNode && toNode->ratioPercent) {
        const qreal ratio = qBound<qreal>(0.0, static_cast<qreal>(*toNode->ratioPercent) / 100.0, 1.0);
        const qreal width = 1.0 + ratio * 2.0;
        const int gray = static_cast<int>(155.0 - ratio * 105.0);
        return QPen(AppTheme::shade(QColor(gray, gray, gray)), width);
    }
    return QPen(AppTheme::shade(QColor(95, 95, 95)), 1.1);
}

qreal JosekiTreeNodeItem::estimatedWidth(const QString &label, const QString &subLabel, bool isRoot, bool hasEvalAccent)
{
    const qreal leftAccentPad = hasEvalAccent ? (kAccentWidth + 4.0) : 0.0;
    const qreal padX = isRoot ? 13.0 : 11.0;
    const qreal w1 = QFontMetrics(labelFont(!isRoot)).horizontalAdvance(label);
    const qreal w2 = subLabel.isEmpty() ? 0.0 : QFontMetrics(subFont()).horizontalAdvance(subLabel);
    const qreal minW = isRoot ? 84.0 : 74.0;
    return qMax<qreal>(minW, qMax(w1, w2) + padX * 2.0 + leftAccentPad);
}

qreal JosekiTreeNodeItem::estimatedHeight(bool twoLine)
{
    const QFontMetricsF lm(labelFont(true));
    const qreal labelH = qMax(lm.height(), lm.boundingRect(QStringLiteral("▲７六歩(77)")).height());
    const qreal padY = twoLine ? 4.5 : 5.5;
    if (!twoLine) {
        return qMax<qreal>(26.0, labelH + padY * 2.0);
    }
    const QFontMetricsF sm(subFont());
    const qreal subH = qMax(sm.height(), sm.boundingRect(QStringLiteral("5,563 (100.0%)")).height());
    return qMax<qreal>(36.0, labelH + subH + 1.0 + padY * 2.0);
}

qreal JosekiTreeNodeItem::cornerMarkPadding(const QFont &subFont)
{
    return cornerMarkWidth(subFont);
}

qreal JosekiTreeNodeItem::requiredColumnSpacing(const QString &label, const QString &subLabel,
                                                const QFontMetrics &labelMetrics, const QFontMetrics &subMetrics,
                                                qreal cornerMarkPad)
{
    const qreal w1 = labelMetrics.horizontalAdvance(label);
    const qreal w2 = subLabel.isEmpty() ? 0.0 : subMetrics.horizontalAdvance(subLabel);
    return qMax(w1, w2) + 46.0 + cornerMarkPad;
}

qreal JosekiTreeNodeItem::requiredColumnSpacing(const QString &label, const QString &subLabel, bool isMove,
                                                bool hasCornerMark)
{
    const QFont sub = subFont();
    return requiredColumnSpacing(label, subLabel, QFontMetrics(labelFont(isMove)), QFontMetrics(sub),
                                 hasCornerMark ? cornerMarkWidth(sub) : 0.0);
}
