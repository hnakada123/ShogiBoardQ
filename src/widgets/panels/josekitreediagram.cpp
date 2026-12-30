/// @file josekitreediagram.cpp
/// @brief 定跡ツリーの図形の配置の寸法と描画の実装

#include "josekitreediagram.h"
#include "themecolors.h"

#include "josekitreerows.h"
#include "plaintooltip.h"
#include "treenodedrawing.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QPainter>

#include <climits>
#include <cmath>
#include <utility>

namespace {
constexpr qreal kMinRootCenterX = 86.0;
constexpr qreal kMinColumnSpacing = 116.0;
constexpr qreal kMinBaseY = 44.0;
constexpr qreal kStepYCompact = 52.0;
constexpr qreal kStepYTwoLine = 64.0;
constexpr qreal kMinHeaderHeight = 22.0;
constexpr int kHeaderFontSize = 9;

/// 起点の枠が左端で切れない、起点の列の中心
qreal rootCenterXFor(const QString &rootText)
{
    const qreal width = JosekiTreeNodeItem::estimatedWidth(rootText, QString(), true, false);
    return qMax<qreal>(kMinRootCenterX, width / 2.0 + 18.0);
}

// 訳の文脈は、図形（JosekiTreeNodeItem）と同じく定跡ツリーの図で1つにする
QString plyHeaderText(int ply)
{
    return QCoreApplication::translate("JosekiTreeView", "%1手目").arg(ply);
}

QString subLabelSample(JosekiTreeDiagram::SubLabelMode mode)
{
    using Mode = JosekiTreeDiagram::SubLabelMode;
    switch (mode) {
    case Mode::None: break;
    case Mode::RatioAndValue: return QStringLiteral("100.0% +120");
    case Mode::ValueAndDepth: return QStringLiteral("+120 (d24)");
    case Mode::Frequency: return QStringLiteral("9,999 (100.0%)");
    }
    return {};
}

/// 手の図形の中身。ツールチップはホバー時に JosekiTreeView が作る（大量の手を描き直すときの負荷を省く）
JosekiTreeNodeItem::Content nodeContent(const JosekiTree::Node &node, const QString &rootText,
                                        const JosekiTreeDiagram::Style &style, const QColor &textColor)
{
    const bool isRoot = (node.id == 0);
    JosekiTreeNodeItem::Content content;
    content.label = isRoot ? rootText : node.label;
    content.subLabel = isRoot ? QString() : JosekiTreeNodeItem::formatSubLabel(node, style.subLabelMode);
    content.labelFont = JosekiTreeNodeItem::labelFont(!isRoot);
    content.subFont = JosekiTreeNodeItem::subFont();
    content.fill = isRoot ? TreeNodeDrawing::rootFillColor() : TreeNodeDrawing::moverFillColor(node.mover);
    if (style.evalAccentEnabled) content.evalAccent = JosekiTreeNodeItem::evalAccentColor(node);
    content.isRoot = isRoot;
    content.isTransposition = node.isTransposition;
    content.isCycle = node.isCycle;
    content.hasComment = !node.bookMove.comment.trimmed().isEmpty();
    content.hasContinuation = node.hasUnexpandedChildren;
    content.badgeTextColor = textColor;
    if (node.hasUnexpandedChildren && !node.isTransposition && !node.isCycle) {
        content.rightBadge = QStringLiteral("▸");
    }
    return content;
}
} // namespace

// ============================================================
// 寸法
// ============================================================

void JosekiTreeDiagram::measure(const JosekiTree::Snapshot &snapshot, const QString &rootText, SubLabelMode mode)
{
    m_metrics.rootCenterX = rootCenterXFor(rootText);

    const QFont subLabelFont = JosekiTreeNodeItem::subFont();
    const QFontMetrics moveLabelMetrics(JosekiTreeNodeItem::labelFont(true));
    const QFontMetrics subLabelMetrics(subLabelFont);
    const qreal cornerPad = JosekiTreeNodeItem::cornerMarkPadding(subLabelFont);
    qreal spacing = qMax(kMinColumnSpacing, JosekiTreeNodeItem::requiredColumnSpacing(rootText, QString(), false));
    for (const JosekiTree::Node &node : std::as_const(snapshot.nodes)) {
        if (node.id == 0) continue;
        const QString sub = JosekiTreeNodeItem::formatSubLabel(node, mode);
        const qreal markPad = (node.isTransposition || node.isCycle) ? cornerPad : 0.0;
        spacing = qMax(spacing, JosekiTreeNodeItem::requiredColumnSpacing(node.label, sub, moveLabelMetrics,
                                                                          subLabelMetrics, markPad));
    }
    m_metrics.columnSpacing = spacing;

    const QFontMetricsF headerMetrics(TreeNodeDrawing::baseFont(kHeaderFontSize));
    m_metrics.headerHeight = qMax<qreal>(kMinHeaderHeight, headerMetrics.height() + 4.0);
    const bool twoLine = (mode != SubLabelMode::None);
    const qreal nodeHeight = JosekiTreeNodeItem::estimatedHeight(twoLine);
    m_metrics.baseY = qMax<qreal>(kMinBaseY, m_metrics.headerHeight + nodeHeight / 2.0 + 10.0);
    m_metrics.rowStepY = qMax<qreal>(twoLine ? kStepYTwoLine : kStepYCompact, nodeHeight + 14.0);
}

QSizeF JosekiTreeDiagram::sceneSize(int rootPly, int laneCount) const
{
    qreal right = 360.0;
    const auto include = [&right](const JosekiTreeNodeItem *item) {
        right = qMax(right, item->mapRectToScene(item->boundingRect() | item->childrenBoundingRect()).right() + 16.0);
    };
    for (const JosekiTreeNodeItem *item : std::as_const(m_items)) include(item);
    for (const JosekiTreeNodeItem *chip : std::as_const(m_omittedChips)) include(chip);

    const int maxPly = rootPly + m_maxDepthDrawn;
    if (maxPly > 0) {
        const QFontMetricsF metrics(TreeNodeDrawing::baseFont(kHeaderFontSize));
        right = qMax(right, columnX(m_maxDepthDrawn) + metrics.horizontalAdvance(plyHeaderText(maxPly)) / 2.0 + 16.0);
    }
    return QSizeF(right, laneY(qMax(1, laneCount)) + 16.0);
}

int JosekiTreeDiagram::fittingMaxDepth(qreal sceneWidth, SubLabelMode mode)
{
    // 成駒表記やバッジが含まれても横幅内に収まる代表的な1列間隔を見積もる
    const qreal spacing = qMax<qreal>(
        kMinColumnSpacing,
        JosekiTreeNodeItem::requiredColumnSpacing(QStringLiteral("▲２二角成(88)"), subLabelSample(mode), true, false));
    const qreal rightHalfAndBadge = spacing * 0.5 + 14.0;
    const qreal remaining = sceneWidth - rootCenterXFor(QStringLiteral("▲７六歩(77)")) - rightHalfAndBadge;
    const int depth = (remaining > 0.0) ? static_cast<int>(remaining / spacing) : 0;
    return qBound(JosekiTree::Options::kMinAutoFitDepth, depth, JosekiTree::Options::kMaxDepth);
}

// ============================================================
// 描画
// ============================================================

void JosekiTreeDiagram::clear()
{
    m_items.clear();
    m_omittedChips.clear();
    m_maxDepthDrawn = 0;
    m_transpositionSources.clear();
    m_highlightedTranspositions.clear();
}

void JosekiTreeDiagram::draw(const JosekiTree::Snapshot &snapshot, const JosekiTreeRows &rows,
                             const QString &rootText, const Style &style, const QColor &textColor)
{
    for (const JosekiTree::Node &node : std::as_const(snapshot.nodes)) {
        if (node.isTransposition && node.transpositionTargetId >= 0) {
            m_transpositionSources[node.transpositionTargetId].append(node.id);
        }
    }

    const BranchTreeLayout &layout = rows.layout();
    const QList<int> hiddenCounts = layout.computeHiddenNodeCounts();
    for (qsizetype r = 0; r < rows.rows().size(); ++r) {
        const int row = static_cast<int>(r);
        if (layout.laneForRow(row) < 0) continue;
        const JosekiTreeRows::Row &line = rows.rows().at(r);

        if (line.omittedParentId >= 0) {
            const JosekiTreeNodeItem *parentItem = itemFor(line.omittedParentId);
            if (!parentItem) continue;
            addEdge(parentItem, addOmittedChip(rows, row, snapshot.nodes.constFirst().ply), nullptr,
                    style.edgeWeightEnabled);
            m_maxDepthDrawn = qMax(m_maxDepthDrawn, line.startDepth);
            continue;
        }

        const int lastVisibleDepth = layout.lastVisiblePly(row);
        for (const int nodeId : line.nodeIds) {
            const JosekiTree::Node &node = snapshot.nodes.at(nodeId);
            if (node.depth > lastVisibleDepth) break;

            JosekiTreeNodeItem::Content content = nodeContent(node, rootText, style, textColor);
            if (layout.isCollapsed(row) && node.depth == layout.rows.at(row).startPly) {
                content.rightBadge = QStringLiteral("▸ +%1").arg(hiddenCounts.value(r));
            }
            const QPointF center(columnX(node.depth), laneY(layout.laneForRow(row)));
            auto *item = new JosekiTreeNodeItem(node.id, node.parentId, row, node.ply, content, center);
            m_scene->addItem(item);
            m_items.insert(node.id, item);
            if (const JosekiTreeNodeItem *parentItem = itemFor(node.parentId)) {
                addEdge(parentItem, item, &node, style.edgeWeightEnabled);
            }
            m_maxDepthDrawn = qMax(m_maxDepthDrawn, node.depth);
        }
    }
}

JosekiTreeNodeItem *JosekiTreeDiagram::addOmittedChip(const JosekiTreeRows &rows, int row, int rootPly)
{
    const JosekiTreeRows::Row &line = rows.rows().at(row);
    JosekiTreeNodeItem::Content content;
    content.label = QCoreApplication::translate("JosekiTreeView", "…他 %1 手").arg(line.omittedCount);
    content.tooltip = plainToolTip({QCoreApplication::translate("JosekiTreeView", "絞り込みで省略された定跡手が %1 手あります。\nクリックするとすべて表示します。").arg(line.omittedCount)});
    content.labelFont = TreeNodeDrawing::baseFont(9);
    content.subFont = JosekiTreeNodeItem::subFont();
    content.fill = AppTheme::shade(QColor(242, 245, 248));
    content.isOmittedChip = true;

    const QPointF center(columnX(line.startDepth), laneY(rows.layout().laneForRow(row)));
    auto *chip = new JosekiTreeNodeItem(-1, line.omittedParentId, row, rootPly + line.startDepth, content, center);
    m_scene->addItem(chip);
    m_omittedChips.append(chip);
    return chip;
}

void JosekiTreeDiagram::addEdge(const JosekiTreeNodeItem *from, const JosekiTreeNodeItem *to,
                                const JosekiTree::Node *toNode, bool weightEnabled)
{
    // 行き先の手が無い枝は「…他N手」への枝
    const QPainterPath path = TreeNodeDrawing::buildElbowEdgePath(from->frame(), to->frame(), false);
    auto *edge = m_scene->addPath(path, JosekiTreeNodeItem::edgePenFor(toNode, toNode == nullptr, weightEnabled));
    edge->setZValue((toNode && toNode->onCurrentKifuPath) ? 2.0 : 0.0);
}

void JosekiTreeDiagram::drawHeaderLabels(QPainter *painter, const QRectF &visibleRect, qreal headerTop, int rootPly,
                                         const QColor &textColor) const
{
    const qreal spacing = m_metrics.columnSpacing;
    const int minDepth = (rootPly > 0) ? 0 : 1;
    const int firstDepth = qMax(minDepth,
        static_cast<int>(std::floor((visibleRect.left() - m_metrics.rootCenterX) / spacing)) - 1);
    const int lastDepth = qMin(m_maxDepthDrawn,
        static_cast<int>(std::ceil((visibleRect.right() - m_metrics.rootCenterX) / spacing)) + 1);
    if (firstDepth > lastDepth) return;

    const QFont headerFont = TreeNodeDrawing::baseFont(kHeaderFontSize);
    painter->setFont(headerFont);
    painter->setPen(textColor);
    const QFontMetricsF metrics(headerFont);
    const qreal baselineY = headerTop + m_metrics.headerHeight - metrics.descent() - 1.0;
    for (int depth = firstDepth; depth <= lastDepth; ++depth) {
        const QString text = plyHeaderText(rootPly + depth);
        painter->drawText(QPointF(columnX(depth) - metrics.horizontalAdvance(text) / 2.0, baselineY), text);
    }
}

// ============================================================
// 描いた手の間の関係
// ============================================================

const JosekiTreeNodeItem *JosekiTreeDiagram::neighbor(const JosekiTreeNodeItem *current, int key,
                                                      const JosekiTree::Snapshot &snapshot,
                                                      const JosekiTreeRows &rows) const
{
    const JosekiTree::Node *node = current ? snapshot.nodeAt(current->nodeId()) : nullptr;
    if (!node) return nullptr;

    switch (key) {
    case Qt::Key_Right: return node->children.isEmpty() ? nullptr : itemFor(node->children.constFirst());
    case Qt::Key_Left: return itemFor(node->parentId);
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int lane = rows.layout().laneForRow(current->row());
        const bool up = (key == Qt::Key_Up);
        const JosekiTreeNodeItem *best = nullptr;
        int bestLane = up ? -1 : INT_MAX;
        for (const JosekiTreeNodeItem *item : std::as_const(m_items)) {
            const JosekiTree::Node *candidate = snapshot.nodeAt(item->nodeId());
            if (!candidate || candidate->depth != node->depth) continue;
            const int candidateLane = rows.layout().laneForRow(item->row());
            const bool closer = up ? (candidateLane < lane && candidateLane > bestLane)
                                   : (candidateLane > lane && candidateLane < bestLane);
            if (candidateLane < 0 || !closer) continue;
            bestLane = candidateLane;
            best = item;
        }
        return best;
    }
    case Qt::Key_Home: return itemFor(0);
    case Qt::Key_End: {
        const JosekiTreeNodeItem *last = current;
        while (node && !node->children.isEmpty()) {
            const int nextId = node->children.constFirst();
            const JosekiTreeNodeItem *next = itemFor(nextId);
            if (!next) break;
            last = next;
            node = snapshot.nodeAt(nextId);
        }
        return last;
    }
    default: return nullptr;
    }
}

void JosekiTreeDiagram::highlightTranspositions(const JosekiTree::Snapshot &snapshot, int nodeId)
{
    clearTranspositionHighlight();
    const JosekiTree::Node *node = snapshot.nodeAt(nodeId);
    if (!node) return;

    int targetId = -1;
    if (node->isTransposition && node->transpositionTargetId >= 0) targetId = node->transpositionTargetId;
    else if (m_transpositionSources.contains(node->id)) targetId = node->id;
    if (targetId < 0) return;

    QList<int> ids{targetId};
    ids.append(m_transpositionSources.value(targetId));
    for (const int id : std::as_const(ids)) {
        if (JosekiTreeNodeItem *item = itemFor(id)) {
            item->setTranspositionHighlight(true);
            m_highlightedTranspositions.append(id);
        }
    }
}

void JosekiTreeDiagram::clearTranspositionHighlight()
{
    for (const int id : std::as_const(m_highlightedTranspositions)) {
        if (JosekiTreeNodeItem *item = itemFor(id)) item->setTranspositionHighlight(false);
    }
    m_highlightedTranspositions.clear();
}
