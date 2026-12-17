/// @file josekitreeview.cpp
/// @brief 定跡ツリーの図の実装（レイアウト・描画・合流強調・検索・キー／マウス操作）

#include "josekitreeview.h"

#include "josekisettings.h"
#include "plaintooltip.h"
#include "treenodedrawing.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QGraphicsPathItem>
#include <QGraphicsSimpleTextItem>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QShowEvent>
#include <QStyle>
#include <QToolTip>

#include <climits>
#include <cmath>

namespace {
constexpr qreal kBaseX = 44.0;
constexpr qreal kShiftX = 42.0;
constexpr qreal kBaseY = 44.0;
constexpr qreal kStepYCompact = 52.0;
constexpr qreal kStepYTwoLine = 64.0;
constexpr qreal kHeaderHeight = 22.0;
} // namespace

// ============================================================
// 生成・データ設定
// ============================================================

JosekiTreeView::JosekiTreeView(QWidget *parent)
    : ShogiTreeGraphicsView(parent)
{
    setObjectName(QStringLiteral("josekiTreeView"));
    setMouseTracking(true);

    m_subLabelMode = static_cast<SubLabelMode>(JosekiSettings::josekiTreeSubLabelMode());
    m_compactLayout = JosekiSettings::josekiTreeCompactLayout();
    m_edgeWeightEnabled = JosekiSettings::josekiTreeEdgeWeightEnabled();
    m_evalAccentEnabled = JosekiSettings::josekiTreeEvalAccentEnabled();
    configureZoom(JosekiSettings::josekiTreeZoomPercent.minimum(),
                  JosekiSettings::josekiTreeZoomPercent.maximum(),
                  JosekiSettings::josekiTreeZoomPercent.defaultValue(),
                  JosekiSettings::josekiTreeZoomPercent());
}

JosekiTreeView::~JosekiTreeView() = default;

void JosekiTreeView::setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                                 const QString &emptyMessage)
{
    m_snapshot = snapshot;
    m_rootLabel = rootLabel;
    m_emptyMessage = emptyMessage;

    int preservedId = -1;
    if (!m_selectedPathKey.isEmpty()) preservedId = m_snapshot.findByPathKey(m_selectedPathKey);
    if (preservedId < 0 && !m_snapshot.isEmpty()) preservedId = 0;
    m_selectedNodeId = preservedId;
    m_selectedPathKey = (preservedId >= 0) ? m_snapshot.nodes.at(preservedId).pathKey : QString();

    rebuild();
    if (m_selectedNodeId >= 0) emit nodeSelected(m_selectedNodeId);
}

// ============================================================
// レイアウト構築・描画
// ============================================================

void JosekiTreeView::buildVisualRows()
{
    m_visualRows.clear();
    m_rowOf.clear();
    m_transpositionSources.clear();
    if (m_snapshot.isEmpty()) return;

    for (const JosekiTree::Node &node : std::as_const(m_snapshot.nodes)) {
        if (node.isTransposition && node.transpositionTargetId >= 0) {
            m_transpositionSources[node.transpositionTargetId].append(node.id);
        }
    }

    VisualRow mainRow;
    mainRow.parentRow = -1;
    mainRow.startDepth = 0;
    m_visualRows.append(std::move(mainRow));
    collectLinesDfs(0, 0, 0);
}

void JosekiTreeView::collectLinesDfs(int nodeId, int rowIdx, int startDepth)
{
    Q_UNUSED(startDepth)
    int currentId = nodeId;
    QList<QPair<int, int>> deferredBranches;
    QList<QPair<int, int>> deferredOmitted;

    while (currentId >= 0 && currentId < m_snapshot.nodes.size()) {
        m_visualRows[rowIdx].nodeIds.append(currentId);
        m_rowOf.insert(currentId, rowIdx);

        const JosekiTree::Node &node = m_snapshot.nodes.at(currentId);
        for (qsizetype i = 1; i < node.children.size(); ++i) {
            deferredBranches.append(qMakePair(currentId, node.children.at(i)));
        }
        if (node.omittedChildCount > 0) deferredOmitted.append(qMakePair(currentId, node.omittedChildCount));
        currentId = node.children.isEmpty() ? -1 : node.children.constFirst();
    }

    for (const auto &branch : std::as_const(deferredBranches)) {
        const int childId = branch.second;
        const int childDepth = m_snapshot.nodes.at(childId).depth;
        VisualRow subRow;
        subRow.parentRow = rowIdx;
        subRow.startDepth = childDepth;
        const int newRowIdx = static_cast<int>(m_visualRows.size());
        m_visualRows.append(std::move(subRow));
        collectLinesDfs(childId, newRowIdx, childDepth);
    }

    for (const auto &omitted : std::as_const(deferredOmitted)) {
        const int parentId = omitted.first;
        const int parentDepth = m_snapshot.nodes.at(parentId).depth;
        VisualRow chipRow;
        chipRow.parentRow = rowIdx;
        chipRow.startDepth = parentDepth + 1;
        chipRow.omittedParentId = parentId;
        chipRow.omittedCount = omitted.second;
        m_visualRows.append(std::move(chipRow));
    }
}

void JosekiTreeView::syncLayoutFromVisualRows()
{
    m_layout.rows.clear();
    m_layout.collapsedHeads.clear();
    m_layout.rows.reserve(m_visualRows.size());

    QSet<QString> validCollapsedKeys;
    for (qsizetype i = 0; i < m_visualRows.size(); ++i) {
        const VisualRow &vr = m_visualRows.at(i);
        BranchTreeLayout::Row row;
        row.parent = vr.parentRow;
        if (vr.omittedParentId >= 0) {
            row.startPly = qMax(1, vr.startDepth);
            row.length = vr.startDepth + 1;
            row.headNodeId = -1;
        } else {
            row.startPly = (i == 0) ? 1 : qMax(1, vr.startDepth);
            const int lastDepth = vr.nodeIds.isEmpty() ? 0 : m_snapshot.nodes.at(vr.nodeIds.constLast()).depth;
            row.length = lastDepth + 1;
            if (i > 0 && !vr.nodeIds.isEmpty()) {
                row.headNodeId = vr.nodeIds.constFirst();
                const QString &key = m_snapshot.nodes.at(row.headNodeId).pathKey;
                if (m_collapsedPathKeys.contains(key)) {
                    m_layout.collapsedHeads.insert(row.headNodeId);
                    validCollapsedKeys.insert(key);
                }
            }
        }
        m_layout.rows.append(row);
    }
    m_collapsedPathKeys = validCollapsedKeys;
    m_layout.assignLanes(m_compactLayout);
}

void JosekiTreeView::rebuild()
{
    if (m_rebuilding) return;
    const QScopedValueRollback<bool> guard(m_rebuilding, true);

    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
    m_scene->clear();
    resetStickyHeader();
    m_items.clear();
    m_omittedChips.clear();
    m_maxDepthDrawn = 0;
    m_hoveredNodeId = -1;
    m_highlightedTranspositions.clear();
    m_selectedItem = nullptr;

    if (m_snapshot.isEmpty()) {
        setStickyHeaderHeight(0.0);
        const QString msg = m_emptyMessage.isEmpty()
            ? tr("定跡ファイルを開くと、ここに定跡ツリーが表示されます。")
            : m_emptyMessage;
        auto *placeholder = m_scene->addSimpleText(msg, TreeNodeDrawing::baseFont(10));
        placeholder->setBrush(palette().color(QPalette::PlaceholderText));
        placeholder->setPos(24.0, 24.0);
        m_scene->setItemIndexMethod(QGraphicsScene::BspTreeIndex);
        m_scene->setSceneRect(QRectF(0, 0, qMax<qreal>(360.0, placeholder->boundingRect().width() + 48.0), 120.0));
        m_searchMatches.clear();
        m_searchCursor = -1;
        return;
    }

    buildVisualRows();
    syncLayoutFromVisualRows();
    const QList<int> hiddenCounts = m_layout.computeHiddenNodeCounts();

    m_columnSpacing = 116.0;
    const QString rootText = m_rootLabel.isEmpty() ? tr("開始局面") : m_rootLabel;
    const qreal rootWidth = JosekiTreeNodeItem::estimatedWidth(rootText, QString(), true, false);
    m_rootCenterX = qMax<qreal>(kBaseX + kShiftX, rootWidth / 2.0 + 18.0);
    const QFont moveLabelF = JosekiTreeNodeItem::labelFont(true);
    const QFont subLabelF = JosekiTreeNodeItem::subFont();
    const QFontMetrics moveLabelFm(moveLabelF);
    const QFontMetrics subLabelFm(subLabelF);
    const qreal cornerPad = JosekiTreeNodeItem::cornerMarkPadding(subLabelF);
    m_columnSpacing = qMax(m_columnSpacing, JosekiTreeNodeItem::requiredColumnSpacing(rootText, QString(), false));
    for (const JosekiTree::Node &node : std::as_const(m_snapshot.nodes)) {
        if (node.id == 0) continue;
        const QString sub = JosekiTreeNodeItem::formatSubLabel(node, m_subLabelMode);
        const qreal markPad = (node.isTransposition || node.isCycle) ? cornerPad : 0.0;
        m_columnSpacing = qMax(m_columnSpacing, JosekiTreeNodeItem::requiredColumnSpacing(
                                                    node.label, sub, moveLabelFm, subLabelFm, markPad));
    }

    const QFontMetricsF headerMetrics(TreeNodeDrawing::baseFont(9));
    m_headerHeight = qMax<qreal>(kHeaderHeight, headerMetrics.height() + 4.0);
    const bool twoLine = (m_subLabelMode != SubLabelMode::None);
    const qreal nodeH = JosekiTreeNodeItem::estimatedHeight(twoLine);
    m_baseY = qMax<qreal>(kBaseY, m_headerHeight + nodeH / 2.0 + 10.0);
    m_rowStepY = qMax<qreal>(twoLine ? kStepYTwoLine : kStepYCompact, nodeH + 14.0);

    setStickyHeaderHeight(m_headerHeight);

    drawSceneContents(hiddenCounts);
    m_scene->setItemIndexMethod(QGraphicsScene::BspTreeIndex);
    updateSceneRect();
    applySearchHighlights();
    applySelection(false);
}

void JosekiTreeView::drawSceneContents(const QList<int> &hiddenCounts)
{
    int maxDepthDrawn = 0;
    for (qsizetype r = 0; r < m_visualRows.size(); ++r) {
        const int row = static_cast<int>(r);
        if (m_layout.laneForRow(row) < 0) continue;
        const VisualRow &vr = m_visualRows.at(r);

        if (vr.omittedParentId >= 0) {
            const JosekiTreeNodeItem *parentItem = m_items.value(vr.omittedParentId, nullptr);
            if (!parentItem) continue;
            JosekiTreeNodeItem *chip = addOmittedChip(row, vr.omittedParentId, vr.startDepth, vr.omittedCount);
            addEdge(parentItem, chip, nullptr, true);
            maxDepthDrawn = qMax(maxDepthDrawn, vr.startDepth);
            continue;
        }

        const int lastVisibleDepth = m_layout.lastVisiblePly(row);
        const int rowHidden = (r < hiddenCounts.size()) ? hiddenCounts.at(r) : 0;
        for (const int nodeId : vr.nodeIds) {
            const JosekiTree::Node &node = m_snapshot.nodes.at(nodeId);
            if (node.depth > lastVisibleDepth) break;
            JosekiTreeNodeItem *item = addTreeNode(row, node, rowHidden);
            if (node.parentId >= 0) {
                if (const JosekiTreeNodeItem *parentItem = m_items.value(node.parentId, nullptr)) {
                    addEdge(parentItem, item, &node, false);
                }
            }
            maxDepthDrawn = qMax(maxDepthDrawn, node.depth);
        }
    }
    m_maxDepthDrawn = maxDepthDrawn;
}

JosekiTreeNodeItem *JosekiTreeView::addTreeNode(int row, const JosekiTree::Node &node, int collapsedHiddenCount)
{
    const bool isRoot = (node.id == 0);
    JosekiTreeNodeItem::Content content;
    content.label = isRoot ? (m_rootLabel.isEmpty() ? tr("開始局面") : m_rootLabel) : node.label;
    content.subLabel = isRoot ? QString() : JosekiTreeNodeItem::formatSubLabel(node, m_subLabelMode);
    // ツールチップはホバー時（QEvent::ToolTip）にオンデマンド構築して大量ノード再構築の文字列負荷を省く
    content.labelFont = JosekiTreeNodeItem::labelFont(!isRoot);
    content.subFont = JosekiTreeNodeItem::subFont();
    content.fill = isRoot ? TreeNodeDrawing::rootFillColor() : TreeNodeDrawing::moverFillColor(node.mover);
    if (m_evalAccentEnabled) content.evalAccent = JosekiTreeNodeItem::evalAccentColor(node);
    content.isRoot = isRoot;
    content.isTransposition = node.isTransposition;
    content.isCycle = node.isCycle;
    content.hasComment = !node.bookMove.comment.trimmed().isEmpty();
    content.hasContinuation = node.hasUnexpandedChildren;
    content.badgeTextColor = palette().color(QPalette::Text);

    if (row >= 1 && m_layout.isCollapsed(row) && node.depth == m_layout.rows.at(row).startPly) {
        content.rightBadge = QStringLiteral("▸ +%1").arg(collapsedHiddenCount);
    } else if (node.hasUnexpandedChildren && !node.isTransposition && !node.isCycle) {
        content.rightBadge = QStringLiteral("▸");
    }

    const QPointF center(columnX(node.depth), laneY(m_layout.laneForRow(row)));
    auto *item = new JosekiTreeNodeItem(node.id, node.parentId, row, node.ply, content, center);
    m_scene->addItem(item);
    m_items.insert(node.id, item);
    return item;
}

JosekiTreeNodeItem *JosekiTreeView::addOmittedChip(int row, int parentNodeId, int depth, int omittedCount)
{
    JosekiTreeNodeItem::Content content;
    content.label = tr("…他 %1 手").arg(omittedCount);
    content.tooltip = plainToolTip({tr("絞り込みで省略された定跡手が %1 手あります。\nクリックするとすべて表示します。").arg(omittedCount)});
    content.labelFont = TreeNodeDrawing::baseFont(9);
    content.subFont = JosekiTreeNodeItem::subFont();
    content.fill = QColor(242, 245, 248);
    content.isOmittedChip = true;

    const int rootPly = m_snapshot.isEmpty() ? 0 : m_snapshot.nodes.constFirst().ply;
    const QPointF center(columnX(depth), laneY(m_layout.laneForRow(row)));
    auto *chip = new JosekiTreeNodeItem(-1, parentNodeId, row, rootPly + depth, content, center);
    m_scene->addItem(chip);
    m_omittedChips.append(chip);
    return chip;
}

void JosekiTreeView::addEdge(const JosekiTreeNodeItem *from, const JosekiTreeNodeItem *to,
                             const JosekiTree::Node *toNode, bool omitted)
{
    if (!from || !to) return;
    const QPainterPath path = TreeNodeDrawing::buildElbowEdgePath(from->frame(), to->frame(), false);
    auto *edge = m_scene->addPath(path, JosekiTreeNodeItem::edgePenFor(toNode, omitted, m_edgeWeightEnabled));
    edge->setZValue((toNode && toNode->onCurrentKifuPath) ? 2.0 : 0.0);
}

void JosekiTreeView::drawStickyHeaderLabels(QPainter *painter, const QRectF &visibleRect, qreal headerTop)
{
    if (m_snapshot.isEmpty() || m_columnSpacing <= 0.0) return;
    const int basePly = m_snapshot.nodes.constFirst().ply;
    const int minDepth = (basePly > 0) ? 0 : 1;
    if (m_maxDepthDrawn < minDepth) return;

    const int firstDepth = qMax(minDepth,
        static_cast<int>(std::floor((visibleRect.left() - m_rootCenterX) / m_columnSpacing)) - 1);
    const int lastDepth = qMin(m_maxDepthDrawn,
        static_cast<int>(std::ceil((visibleRect.right() - m_rootCenterX) / m_columnSpacing)) + 1);
    if (firstDepth > lastDepth) return;

    const QFont headerFont = TreeNodeDrawing::baseFont(9);
    painter->setFont(headerFont);
    painter->setPen(palette().color(QPalette::Text));
    const QFontMetricsF fm(headerFont);
    const qreal baselineY = headerTop + m_headerHeight - fm.descent() - 1.0;

    for (int d = firstDepth; d <= lastDepth; ++d) {
        const int ply = basePly + d;
        if (ply <= 0) continue;
        const QString text = tr("%1手目").arg(ply);
        const qreal x = columnX(d);
        painter->drawText(QPointF(x - fm.horizontalAdvance(text) / 2.0, baselineY), text);
    }
}

void JosekiTreeView::updateSceneRect()
{
    qreal maxRight = 360.0;
    for (const JosekiTreeNodeItem *item : std::as_const(m_items)) {
        if (!item) continue;
        const QRectF bounds = item->mapRectToScene(item->boundingRect() | item->childrenBoundingRect());
        maxRight = qMax(maxRight, bounds.right() + 16.0);
    }
    for (const JosekiTreeNodeItem *chip : std::as_const(m_omittedChips)) {
        if (!chip) continue;
        const QRectF bounds = chip->mapRectToScene(chip->boundingRect() | chip->childrenBoundingRect());
        maxRight = qMax(maxRight, bounds.right() + 16.0);
    }
    if (!m_snapshot.isEmpty()) {
        const int maxPly = m_snapshot.nodes.constFirst().ply + m_maxDepthDrawn;
        if (maxPly > 0) {
            const QFontMetricsF fm(TreeNodeDrawing::baseFont(9));
            const qreal halfW = fm.horizontalAdvance(tr("%1手目").arg(maxPly)) / 2.0;
            maxRight = qMax(maxRight, columnX(m_maxDepthDrawn) + halfW + 16.0);
        }
    }

    const qreal height = m_baseY + rowStepY() * static_cast<qreal>(qMax(1, m_layout.laneCount())) + 16.0;
    updateSceneRectAndHeader(maxRight, height, m_headerHeight);
}

qreal JosekiTreeView::columnX(int depth) const { return m_rootCenterX + static_cast<qreal>(depth) * m_columnSpacing; }
qreal JosekiTreeView::rowStepY() const { return m_rowStepY; }
qreal JosekiTreeView::laneY(int lane) const { return m_baseY + static_cast<qreal>(qMax(0, lane)) * rowStepY(); }

// ============================================================
// 選択・スクロール・合流ホバー・検索
// ============================================================

void JosekiTreeView::selectNode(int nodeId, bool center, bool emitSignal)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) return;

    m_selectedNodeId = nodeId;
    m_selectedPathKey = node->pathKey;

    const int row = rowOf(nodeId);
    if (row >= 0 && m_layout.reveal(row, node->depth)) {
        m_collapsedPathKeys.clear();
        for (const int headId : std::as_const(m_layout.collapsedHeads)) {
            if (const JosekiTree::Node *h = m_snapshot.nodeAt(headId)) m_collapsedPathKeys.insert(h->pathKey);
        }
        rebuild();
        if (center) applySelection(true);
    } else {
        applySelection(center);
    }
    if (emitSignal) emit nodeSelected(nodeId);
}

void JosekiTreeView::jumpToNode(int nodeId) { selectNode(nodeId, true, true); }

void JosekiTreeView::resetSelectionKey() { m_selectedPathKey.clear(); }

void JosekiTreeView::applySelection(bool center)
{
    JosekiTreeNodeItem *item = m_items.value(m_selectedNodeId, nullptr);
    if (m_selectedItem && m_selectedItem != item) m_selectedItem->setSelectedNode(false);
    m_selectedItem = item;
    if (!item) return;
    item->setSelectedNode(true);
    scrollToGraphicsItem(item, center, true);
}

void JosekiTreeView::scrollToFocusItem()
{
    scrollToGraphicsItem(m_selectedItem, false, true);
}

void JosekiTreeView::rebuildForFontChange()
{
    rebuild();
    notifyFittingMaxDepthIfChanged();
}

void JosekiTreeView::updateTranspositionHover(int hoveredNodeId)
{
    clearTranspositionHover();
    const JosekiTree::Node *node = m_snapshot.nodeAt(hoveredNodeId);
    if (!node) return;

    int canonicalId = -1;
    if (node->isTransposition && node->transpositionTargetId >= 0) canonicalId = node->transpositionTargetId;
    else if (m_transpositionSources.contains(node->id)) canonicalId = node->id;
    if (canonicalId < 0) return;

    QList<int> ids{canonicalId};
    ids.append(m_transpositionSources.value(canonicalId));
    for (const int id : std::as_const(ids)) {
        if (JosekiTreeNodeItem *item = m_items.value(id, nullptr)) {
            item->setTranspositionHighlight(true);
            m_highlightedTranspositions.append(id);
        }
    }
}

void JosekiTreeView::clearTranspositionHover()
{
    for (const int id : std::as_const(m_highlightedTranspositions)) {
        if (JosekiTreeNodeItem *item = m_items.value(id, nullptr)) item->setTranspositionHighlight(false);
    }
    m_highlightedTranspositions.clear();
}

void JosekiTreeView::setSearchFilter(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (m_searchQuery == trimmed) return;
    m_searchQuery = trimmed;
    m_searchCursor = -1;
    applySearchHighlights();
    if (!m_searchMatches.isEmpty()) {
        m_searchCursor = 0;
        selectNode(m_searchMatches.constFirst(), true, true);
    }
}

void JosekiTreeView::applySearchHighlights()
{
    for (JosekiTreeNodeItem *item : std::as_const(m_items)) item->setSearchMatch(false);
    m_searchMatches.clear();
    if (m_searchQuery.isEmpty()) {
        m_searchCursor = -1;
        return;
    }
    for (const JosekiTree::Node &node : std::as_const(m_snapshot.nodes)) {
        if (node.id == 0) continue;
        const bool match = node.label.contains(m_searchQuery, Qt::CaseInsensitive)
            || node.tooltipMove.contains(m_searchQuery, Qt::CaseInsensitive)
            || node.bookMove.comment.contains(m_searchQuery, Qt::CaseInsensitive)
            || node.bookMove.move.contains(m_searchQuery, Qt::CaseInsensitive);
        if (!match) continue;
        if (JosekiTreeNodeItem *item = m_items.value(node.id, nullptr)) {
            item->setSearchMatch(true);
            m_searchMatches.append(node.id);
        }
    }
    if (m_searchCursor >= m_searchMatches.size()) m_searchCursor = -1;
}

void JosekiTreeView::jumpToNextSearchMatch()
{
    if (m_searchMatches.isEmpty()) return;
    m_searchCursor = (m_searchCursor + 1) % static_cast<int>(m_searchMatches.size());
    selectNode(m_searchMatches.at(m_searchCursor), true, true);
}

// ============================================================
// 表示設定・折りたたみ
// ============================================================

void JosekiTreeView::setSubLabelMode(SubLabelMode mode)
{
    if (m_subLabelMode == mode) return;
    m_subLabelMode = mode;
    JosekiSettings::josekiTreeSubLabelMode.set(static_cast<int>(mode));
    rebuild();
    notifyFittingMaxDepthIfChanged();
}

void JosekiTreeView::setCompactLayout(bool compact)
{
    if (m_compactLayout == compact) return;
    m_compactLayout = compact;
    JosekiSettings::josekiTreeCompactLayout.set(compact);
    rebuild();
}

void JosekiTreeView::setEdgeWeightEnabled(bool enabled)
{
    if (m_edgeWeightEnabled == enabled) return;
    m_edgeWeightEnabled = enabled;
    JosekiSettings::josekiTreeEdgeWeightEnabled.set(enabled);
    rebuild();
}

void JosekiTreeView::setEvalAccentEnabled(bool enabled)
{
    if (m_evalAccentEnabled == enabled) return;
    m_evalAccentEnabled = enabled;
    JosekiSettings::josekiTreeEvalAccentEnabled.set(enabled);
    rebuild();
}

void JosekiTreeView::setAutoDepthEnabled(bool enabled)
{
    m_autoDepthEnabled = enabled;
}

int JosekiTreeView::fittingMaxDepth() const
{
    const int contentW = contentsRect().width();
    if (!isVisible() && contentW < 200) return JosekiTree::Options::kDefaultMaxDepth;

    // 垂直スクロールバーの有無で表示深さが振動しないよう、スクロールバー幅を差し引いた安定幅で算出する
    const int scrollBarW = style() ? style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, this) : 16;
    const qreal usableW = qMax<qreal>(0.0, static_cast<qreal>(contentW - scrollBarW));
    const qreal scale = static_cast<qreal>(qMax(1, m_zoomPercent)) / 100.0;
    const qreal availSceneW = usableW / scale;

    const qreal rootW = JosekiTreeNodeItem::estimatedWidth(QStringLiteral("▲７六歩(77)"), QString(), true, false);
    const qreal rootCenterX = qMax<qreal>(kBaseX + kShiftX, rootW / 2.0 + 18.0);

    QString subSample;
    switch (m_subLabelMode) {
    case SubLabelMode::None:
        break;
    case SubLabelMode::RatioAndValue:
        subSample = QStringLiteral("100.0% +120");
        break;
    case SubLabelMode::ValueAndDepth:
        subSample = QStringLiteral("+120 (d24)");
        break;
    case SubLabelMode::Frequency:
        subSample = QStringLiteral("9,999 (100.0%)");
        break;
    }

    // 成駒表記やバッジが含まれても横幅内に収まる代表的な1列間隔を見積もる
    const qreal estSpacing = qMax<qreal>(
        116.0,
        JosekiTreeNodeItem::requiredColumnSpacing(QStringLiteral("▲２二角成(88)"), subSample, true, false));
    const qreal rightHalfAndBadge = estSpacing * 0.5 + 14.0;
    const qreal remaining = availSceneW - rootCenterX - rightHalfAndBadge;
    const int rawDepth = (remaining > 0.0) ? static_cast<int>(remaining / estSpacing) : 0;

    return qBound(JosekiTree::Options::kMinAutoFitDepth, rawDepth, JosekiTree::Options::kMaxDepth);
}

void JosekiTreeView::notifyFittingMaxDepthIfChanged()
{
    if (!isVisible() && contentsRect().width() < 200) return;
    const int depth = fittingMaxDepth();
    if (depth == m_lastNotifiedFittingDepth) return;
    m_lastNotifiedFittingDepth = depth;
    emit fittingMaxDepthChanged(depth);
}

void JosekiTreeView::setZoomPercent(int percent)
{
    if (!setZoomClamped(percent)) return;
    JosekiSettings::josekiTreeZoomPercent.set(m_zoomPercent);
    scrollToFocusItem();
    notifyFittingMaxDepthIfChanged();
}

bool JosekiTreeView::isCollapsed(int nodeId) const { return m_layout.isCollapsed(rowOf(nodeId)); }
bool JosekiTreeView::isCollapsible(int nodeId) const { return m_layout.isCollapsible(rowOf(nodeId)); }

void JosekiTreeView::setCollapsed(int nodeId, bool collapsed)
{
    const int row = rowOf(nodeId);
    if (!m_layout.setCollapsed(row, collapsed)) return;
    const int headId = m_layout.rows.at(row).headNodeId;
    if (const JosekiTree::Node *head = m_snapshot.nodeAt(headId)) {
        if (collapsed) m_collapsedPathKeys.insert(head->pathKey);
        else m_collapsedPathKeys.remove(head->pathKey);
    }
    rebuild();
    if (!m_selectedItem && headId >= 0) selectNode(headId, false, true);
}

void JosekiTreeView::expandAllCollapsed()
{
    if (m_collapsedPathKeys.isEmpty() && m_layout.collapsedHeads.isEmpty()) return;
    m_collapsedPathKeys.clear();
    m_layout.expandAll();
    rebuild();
}

void JosekiTreeView::clearCollapsedState()
{
    m_collapsedPathKeys.clear();
    m_layout.expandAll();
}

// ============================================================
// キー・マウス・コンテキストメニュー
// ============================================================

const JosekiTreeNodeItem *JosekiTreeView::keyTarget(int key) const
{
    const JosekiTreeNodeItem *current = m_selectedItem;
    const JosekiTree::Node *node = current ? m_snapshot.nodeAt(current->nodeId()) : nullptr;
    if (!node) return nullptr;

    switch (key) {
    case Qt::Key_Right:
        return node->children.isEmpty() ? nullptr : m_items.value(node->children.constFirst(), nullptr);
    case Qt::Key_Left:
        return (node->parentId >= 0) ? m_items.value(node->parentId, nullptr) : nullptr;
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int lane = m_layout.laneForRow(current->row());
        const bool up = (key == Qt::Key_Up);
        const JosekiTreeNodeItem *best = nullptr;
        int bestLane = up ? -1 : INT_MAX;
        for (const JosekiTreeNodeItem *item : std::as_const(m_items)) {
            const JosekiTree::Node *cand = m_snapshot.nodeAt(item->nodeId());
            if (!cand || cand->depth != node->depth) continue;
            const int candLane = m_layout.laneForRow(item->row());
            if (candLane < 0) continue;
            if ((up && candLane < lane && candLane > bestLane) || (!up && candLane > lane && candLane < bestLane)) {
                bestLane = candLane;
                best = item;
            }
        }
        return best;
    }
    case Qt::Key_Home: return m_items.value(0, nullptr);
    case Qt::Key_End: {
        const JosekiTreeNodeItem *last = current;
        const JosekiTree::Node *cur = node;
        while (cur && !cur->children.isEmpty()) {
            const JosekiTreeNodeItem *next = m_items.value(cur->children.constFirst(), nullptr);
            if (!next) break;
            last = next;
            cur = m_snapshot.nodeAt(cur->children.constFirst());
        }
        return last;
    }
    default: return nullptr;
    }
}

void JosekiTreeView::showEvent(QShowEvent *event)
{
    ShogiTreeGraphicsView::showEvent(event);
    notifyFittingMaxDepthIfChanged();
}

void JosekiTreeView::resizeEvent(QResizeEvent *event)
{
    ShogiTreeGraphicsView::resizeEvent(event);
    notifyFittingMaxDepthIfChanged();
}

void JosekiTreeView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (const JosekiTree::Node *node = m_snapshot.nodeAt(m_selectedNodeId)) {
            event->accept();
            if (isCollapsed(node->id)) setCollapsed(node->id, false);
            else if (node->hasUnexpandedChildren && !node->isTransposition && !node->isCycle) {
                emit expandBranchRequested(node->id);
            } else {
                emit nodeActivated(node->id);
            }
            return;
        }
    }

    if (!m_selectedItem || !isNavigationKey(event->key())) {
        ShogiTreeGraphicsView::keyPressEvent(event);
        return;
    }
    event->accept();
    const JosekiTreeNodeItem *target = keyTarget(event->key());
    if (target && target != m_selectedItem) selectNode(target->nodeId(), false, true);
}

bool JosekiTreeView::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *helpEvent = static_cast<QHelpEvent *>(event);
        if (JosekiTreeNodeItem *hit = itemAtViewport<JosekiTreeNodeItem>(helpEvent->pos())) {
            if (!hit->isOmittedChip() && hit->toolTip().isEmpty()) {
                if (const JosekiTree::Node *node = m_snapshot.nodeAt(hit->nodeId())) {
                    hit->setToolTip(JosekiTreeNodeItem::buildTooltip(m_snapshot, *node));
                }
            }
            if (!hit->toolTip().isEmpty()) {
                QToolTip::showText(helpEvent->globalPos(), hit->toolTip(), viewport());
                return true;
            }
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    return ShogiTreeGraphicsView::viewportEvent(event);
}

void JosekiTreeView::mouseMoveEvent(QMouseEvent *event)
{
    const JosekiTreeNodeItem *hit = itemAtViewport<JosekiTreeNodeItem>(event->pos());
    const int hoveredId = (hit && !hit->isOmittedChip()) ? hit->nodeId() : -1;
    if (hoveredId != m_hoveredNodeId) {
        m_hoveredNodeId = hoveredId;
        if (hoveredId >= 0) updateTranspositionHover(hoveredId);
        else clearTranspositionHover();
    }
    ShogiTreeGraphicsView::mouseMoveEvent(event);
}

void JosekiTreeView::leaveEvent(QEvent *event)
{
    m_hoveredNodeId = -1;
    clearTranspositionHover();
    ShogiTreeGraphicsView::leaveEvent(event);
}

void JosekiTreeView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() & Qt::LeftButton) {
        if (const JosekiTreeNodeItem *hit = itemAtViewport<JosekiTreeNodeItem>(event->pos())) {
            event->accept();
            if (hit->isOmittedChip()) emit showAllMovesRequested(hit->parentNodeId());
            else selectNode(hit->nodeId(), false, true);
            return;
        }
    }
    ShogiTreeGraphicsView::mouseReleaseEvent(event);
}

void JosekiTreeView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() & Qt::LeftButton) {
        if (const JosekiTreeNodeItem *hit = itemAtViewport<JosekiTreeNodeItem>(event->pos())) {
            event->accept();
            if (hit->isOmittedChip()) {
                emit showAllMovesRequested(hit->parentNodeId());
                return;
            }
            const int nodeId = hit->nodeId();
            if (isCollapsed(nodeId)) {
                setCollapsed(nodeId, false);
                return;
            }
            const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
            if (node && node->hasUnexpandedChildren && !node->isTransposition && !node->isCycle) {
                emit expandBranchRequested(nodeId);
            } else {
                emit nodeActivated(nodeId);
            }
            return;
        }
    }
    ShogiTreeGraphicsView::mouseDoubleClickEvent(event);
}

void JosekiTreeView::contextMenuEvent(QContextMenuEvent *event)
{
    showContextMenu(event->pos(), event->globalPos());
    event->accept();
}

void JosekiTreeView::showContextMenu(const QPoint &viewportPos, const QPoint &globalPos)
{
    const JosekiTreeNodeItem *hit = itemAtViewport<JosekiTreeNodeItem>(viewportPos);
    const int nodeId = (hit && !hit->isOmittedChip()) ? hit->nodeId() : -1;
    if (nodeId >= 0 && nodeId != m_selectedNodeId) selectNode(nodeId, false, true);

    QMenu menu(this);
    if (nodeId >= 0) emit nodeContextMenuAboutToShow(nodeId, &menu);
    if (!menu.isEmpty()) menu.addSeparator();

    QAction *collapseAction = nullptr;
    if (nodeId >= 0 && hit && hit->row() >= 1 && isCollapsible(nodeId)) {
        collapseAction = menu.addAction(isCollapsed(nodeId) ? tr("この変化を展開する") : tr("この変化を折りたたむ"));
    }
    QAction *expandAllAction = nullptr;
    if (!m_layout.collapsedHeads.isEmpty()) expandAllAction = menu.addAction(tr("折りたたんだ変化をすべて展開"));

    QAction *autoDepthAction = menu.addAction(tr("深さを横幅に合わせる"));
    autoDepthAction->setCheckable(true);
    autoDepthAction->setChecked(m_autoDepthEnabled);

    QAction *compactAction = menu.addAction(tr("変化を詰めて表示する"));
    compactAction->setCheckable(true);
    compactAction->setChecked(m_compactLayout);

    QAction *edgeWeightAction = menu.addAction(tr("出現比率を枝の太さに反映"));
    edgeWeightAction->setCheckable(true);
    edgeWeightAction->setChecked(m_edgeWeightEnabled);

    QAction *evalAccentAction = menu.addAction(tr("評価値の色バーを表示"));
    evalAccentAction->setCheckable(true);
    evalAccentAction->setChecked(m_evalAccentEnabled);

    menu.addSeparator();
    const ZoomMenuActions zoomActions = appendZoomMenuActions(menu);

    QAction *chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == collapseAction) setCollapsed(nodeId, !isCollapsed(nodeId));
    else if (chosen == expandAllAction) expandAllCollapsed();
    else if (chosen == autoDepthAction) {
        setAutoDepthEnabled(autoDepthAction->isChecked());
        emit autoDepthToggled(m_autoDepthEnabled);
    } else if (chosen == compactAction) setCompactLayout(compactAction->isChecked());
    else if (chosen == edgeWeightAction) setEdgeWeightEnabled(edgeWeightAction->isChecked());
    else if (chosen == evalAccentAction) setEvalAccentEnabled(evalAccentAction->isChecked());
    else (void)handleZoomMenuAction(chosen, zoomActions);
}
