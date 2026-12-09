/// @file josekitreeview.cpp
/// @brief 定跡ツリーの図の実装（レイアウト・描画・合流強調・検索・キー／マウス操作）

#include "josekitreeview.h"

#include "josekisettings.h"
#include "opaquebackground.h"
#include "plaintooltip.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainterPath>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTimer>
#include <QTransform>
#include <QWheelEvent>

#include <climits>

namespace {
constexpr qreal kBaseX = 44.0;
constexpr qreal kShiftX = 42.0;
constexpr qreal kBaseY = 44.0;
constexpr qreal kStepYCompact = 52.0;
constexpr qreal kStepYTwoLine = 64.0;
constexpr qreal kHeaderHeight = 22.0;
constexpr int kZoomStep = 10;
} // namespace

// ============================================================
// 生成・データ設定
// ============================================================

JosekiTreeView::JosekiTreeView(QWidget *parent)
    : QGraphicsView(parent)
    , m_scene(new QGraphicsScene(this))
{
    setObjectName(QStringLiteral("josekiTreeView"));
    setRenderHint(QPainter::Antialiasing, true);
    setRenderHint(QPainter::TextAntialiasing, true);
    setRenderHint(QPainter::SmoothPixmapTransform, true);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setAlignment(Qt::AlignLeft | Qt::AlignTop);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setScene(m_scene);
    OpaqueBackground::keepScrollBars(this);

    m_subLabelMode = static_cast<SubLabelMode>(JosekiSettings::josekiTreeSubLabelMode());
    m_compactLayout = JosekiSettings::josekiTreeCompactLayout();
    m_edgeWeightEnabled = JosekiSettings::josekiTreeEdgeWeightEnabled();
    m_evalAccentEnabled = JosekiSettings::josekiTreeEvalAccentEnabled();
    m_zoomPercent = JosekiSettings::josekiTreeZoomPercent();
    applyZoom();
}

JosekiTreeView::~JosekiTreeView() = default;

void JosekiTreeView::setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                                 const QString &emptyMessage)
{
    m_snapshot = snapshot;
    m_rootLabel = rootLabel;
    m_emptyMessage = emptyMessage;

    int preservedId = -1;
    if (!m_selectedPathKey.isEmpty()) {
        preservedId = m_snapshot.findByPathKey(m_selectedPathKey);
    }
    if (preservedId < 0 && !m_snapshot.isEmpty()) {
        preservedId = 0;
    }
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
    QList<QPair<int, int>> deferredBranches;   // (parentNodeId, childNodeId)
    QList<QPair<int, int>> deferredOmitted;    // (parentNodeId, omittedCount)

    while (currentId >= 0 && currentId < m_snapshot.nodes.size()) {
        m_visualRows[rowIdx].nodeIds.append(currentId);
        m_rowOf.insert(currentId, rowIdx);

        const JosekiTree::Node &node = m_snapshot.nodes.at(currentId);
        for (qsizetype i = 1; i < node.children.size(); ++i) {
            deferredBranches.append(qMakePair(currentId, node.children.at(i)));
        }
        if (node.omittedChildCount > 0) {
            deferredOmitted.append(qMakePair(currentId, node.omittedChildCount));
        }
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

    m_scene->clear();
    m_items.clear();
    m_omittedChips.clear();
    m_depthLabels.clear();
    m_highlightedTranspositions.clear();
    m_headerBand = nullptr;
    m_selectedItem = nullptr;

    if (m_snapshot.isEmpty()) {
        const QString msg = m_emptyMessage.isEmpty()
            ? tr("定跡ファイルを開くと、ここに定跡ツリーが表示されます。")
            : m_emptyMessage;
        auto *placeholder = m_scene->addSimpleText(msg, JosekiTreeNodeItem::baseFont(10));
        placeholder->setBrush(palette().color(QPalette::PlaceholderText));
        placeholder->setPos(24.0, 24.0);
        m_scene->setSceneRect(QRectF(0, 0, qMax<qreal>(360.0, placeholder->boundingRect().width() + 48.0), 120.0));
        m_searchMatches.clear();
        m_searchCursor = -1;
        return;
    }

    buildVisualRows();
    syncLayoutFromVisualRows();

    m_columnSpacing = 116.0;
    const QString rootText = m_rootLabel.isEmpty() ? tr("開始局面") : m_rootLabel;
    const qreal rootWidth = JosekiTreeNodeItem::estimatedWidth(rootText, QString(), true, false);
    m_rootCenterX = qMax<qreal>(kBaseX + kShiftX, rootWidth / 2.0 + 18.0);
    m_columnSpacing = qMax(m_columnSpacing, JosekiTreeNodeItem::requiredColumnSpacing(rootText, QString(), false));
    for (const JosekiTree::Node &node : std::as_const(m_snapshot.nodes)) {
        if (node.id == 0) continue;
        const QString sub = JosekiTreeNodeItem::formatSubLabel(node, m_subLabelMode);
        m_columnSpacing = qMax(m_columnSpacing, JosekiTreeNodeItem::requiredColumnSpacing(node.label, sub, true));
    }

    const QFontMetricsF headerMetrics(JosekiTreeNodeItem::baseFont(9));
    m_headerHeight = qMax<qreal>(kHeaderHeight, headerMetrics.height() + 4.0);
    const bool twoLine = (m_subLabelMode != SubLabelMode::None);
    const qreal nodeH = JosekiTreeNodeItem::estimatedHeight(twoLine);
    // 1段目ノードの上端枠線が手数見出し帯（Z=40）の下に確実に収まるよう余白を確保する
    m_baseY = qMax<qreal>(kBaseY, m_headerHeight + nodeH / 2.0 + 10.0);
    m_rowStepY = qMax<qreal>(twoLine ? kStepYTwoLine : kStepYCompact, nodeH + 14.0);

    m_headerBand = m_scene->addRect(QRectF(0, 0, 1, m_headerHeight), Qt::NoPen, palette().color(QPalette::Base));
    m_headerBand->setZValue(40);

    drawSceneContents();
    updateSceneRect();
    applySearchHighlights();
    applySelection(false);
}

void JosekiTreeView::drawSceneContents()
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
        for (const int nodeId : vr.nodeIds) {
            const JosekiTree::Node &node = m_snapshot.nodes.at(nodeId);
            if (node.depth > lastVisibleDepth) break;
            JosekiTreeNodeItem *item = addTreeNode(row, node);
            if (node.parentId >= 0) {
                if (const JosekiTreeNodeItem *parentItem = m_items.value(node.parentId, nullptr)) {
                    addEdge(parentItem, item, &node, false);
                }
            }
            maxDepthDrawn = qMax(maxDepthDrawn, node.depth);
        }
    }

    if (!m_snapshot.isEmpty() && m_snapshot.nodes.constFirst().ply > 0) addDepthHeaderLabel(0);
    for (int d = 1; d <= maxDepthDrawn; ++d) addDepthHeaderLabel(d);
}

JosekiTreeNodeItem *JosekiTreeView::addTreeNode(int row, const JosekiTree::Node &node)
{
    const bool isRoot = (node.id == 0);
    JosekiTreeNodeItem::Content content;
    content.label = isRoot ? (m_rootLabel.isEmpty() ? tr("開始局面") : m_rootLabel) : node.label;
    content.subLabel = isRoot ? QString() : JosekiTreeNodeItem::formatSubLabel(node, m_subLabelMode);
    content.tooltip = JosekiTreeNodeItem::buildTooltip(m_snapshot, node);
    content.labelFont = JosekiTreeNodeItem::labelFont(!isRoot);
    content.subFont = JosekiTreeNodeItem::subFont();
    content.fill = isRoot ? QColor(235, 235, 235)
                          : (node.mover == Turn::Black ? QColor(196, 230, 255) : QColor(255, 223, 196));
    if (m_evalAccentEnabled) content.evalAccent = JosekiTreeNodeItem::evalAccentColor(node);
    content.isRoot = isRoot;
    content.isTransposition = node.isTransposition;
    content.isCycle = node.isCycle;
    content.hasComment = !node.bookMove.comment.trimmed().isEmpty();
    content.hasContinuation = node.hasUnexpandedChildren;
    content.badgeTextColor = palette().color(QPalette::Text);

    if (row >= 1 && m_layout.isCollapsed(row) && node.depth == m_layout.rows.at(row).startPly) {
        content.rightBadge = QStringLiteral("▸ +%1").arg(m_layout.hiddenNodeCount(row));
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
    content.labelFont = JosekiTreeNodeItem::baseFont(9);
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
    const QRectF fromRect = from->frame();
    const QRectF toRect = to->frame();
    const qreal ay = fromRect.center().y();
    const qreal by = toRect.center().y();

    QPainterPath path;
    if (qFuzzyCompare(ay, by)) {
        const QPointF a(fromRect.right(), ay);
        const QPointF b(toRect.left(), by);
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

    auto *edge = m_scene->addPath(path, JosekiTreeNodeItem::edgePenFor(toNode, omitted, m_edgeWeightEnabled));
    edge->setZValue((toNode && toNode->onCurrentKifuPath) ? 2.0 : 0.0);
}

void JosekiTreeView::addDepthHeaderLabel(int depth)
{
    if (!m_headerBand || depth < 0 || m_depthLabels.contains(depth) || m_snapshot.isEmpty()) return;
    const int ply = m_snapshot.nodes.constFirst().ply + depth;
    if (ply <= 0) return;
    auto *label = new QGraphicsSimpleTextItem(tr("%1手目").arg(ply), m_headerBand);
    label->setFont(JosekiTreeNodeItem::baseFont(9));
    label->setBrush(palette().color(QPalette::Text));
    const QRectF rect = label->boundingRect();
    label->setPos(columnX(depth) - rect.width() / 2.0, m_headerHeight - rect.height() - 1.0);
    m_depthLabels.insert(depth, label);
}

void JosekiTreeView::updateSceneRect()
{
    int maxDepth = 0;
    for (const JosekiTreeNodeItem *item : std::as_const(m_items)) {
        if (const JosekiTree::Node *n = m_snapshot.nodeAt(item->nodeId())) maxDepth = qMax(maxDepth, n->depth);
    }
    for (const JosekiTreeNodeItem *chip : std::as_const(m_omittedChips)) {
        if (const JosekiTree::Node *p = m_snapshot.nodeAt(chip->parentNodeId())) {
            maxDepth = qMax(maxDepth, p->depth + 1);
        }
    }
    const qreal width = m_rootCenterX + m_columnSpacing * static_cast<qreal>(qMax(4, maxDepth + 1)) + 80.0;
    const qreal height = m_baseY + rowStepY() * static_cast<qreal>(qMax(1, m_layout.laneCount())) + 16.0;
    m_scene->setSceneRect(QRectF(0, 0, width, height));
    if (m_headerBand) m_headerBand->setRect(QRectF(0, 0, width, m_headerHeight));
    updateStickyHeader();
}

void JosekiTreeView::updateStickyHeader()
{
    if (!m_headerBand) return;
    const qreal visibleTop = mapToScene(QPoint(0, 0)).y();
    m_headerBand->setY(qMax<qreal>(0.0, visibleTop));
}

void JosekiTreeView::applyZoom()
{
    const qreal scale = static_cast<qreal>(m_zoomPercent) / 100.0;
    setTransform(QTransform::fromScale(scale, scale));
    updateStickyHeader();
}

qreal JosekiTreeView::columnX(int depth) const
{
    return m_rootCenterX + static_cast<qreal>(depth) * m_columnSpacing;
}

qreal JosekiTreeView::rowStepY() const
{
    return m_rowStepY;
}

qreal JosekiTreeView::laneY(int lane) const
{
    return m_baseY + static_cast<qreal>(qMax(0, lane)) * rowStepY();
}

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
        // 折りたたみを解除したので記憶からも外して再描画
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

void JosekiTreeView::jumpToNode(int nodeId)
{
    selectNode(nodeId, true, true);
}

void JosekiTreeView::applySelection(bool center)
{
    JosekiTreeNodeItem *item = m_items.value(m_selectedNodeId, nullptr);
    if (m_selectedItem && m_selectedItem != item) m_selectedItem->setSelectedNode(false);
    m_selectedItem = item;
    if (!item) return;
    item->setSelectedNode(true);
    scrollToNode(item, center);
}

void JosekiTreeView::scrollToNode(const JosekiTreeNodeItem *item, bool center)
{
    if (!item || !isVisible()) return;
    QRectF area = item->mapRectToScene(item->boundingRect() | item->childrenBoundingRect());
    const qreal scale = static_cast<qreal>(m_zoomPercent) / 100.0;
    if ((area.bottom() + 8.0) * scale <= static_cast<qreal>(viewport()->height())) {
        area.setTop(m_scene->sceneRect().top());
    }
    if ((area.right() + 16.0) * scale <= static_cast<qreal>(viewport()->width())) {
        area.setLeft(m_scene->sceneRect().left());
    }
    const QRectF visible = mapToScene(viewport()->rect()).boundingRect();
    if (center || !visible.contains(area)) {
        centerOn(area.center());
        ensureVisible(area, 40, 8);
    }
    updateStickyHeader();
}

void JosekiTreeView::scrollToSelectedNode()
{
    scrollToNode(m_selectedItem, false);
}

void JosekiTreeView::updateTranspositionHover(int hoveredNodeId)
{
    clearTranspositionHover();
    const JosekiTree::Node *node = m_snapshot.nodeAt(hoveredNodeId);
    if (!node) return;

    int canonicalId = -1;
    if (node->isTransposition && node->transpositionTargetId >= 0) {
        canonicalId = node->transpositionTargetId;
    } else if (m_transpositionSources.contains(node->id)) {
        canonicalId = node->id;
    }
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
        if (JosekiTreeNodeItem *item = m_items.value(id, nullptr)) {
            item->setTranspositionHighlight(false);
        }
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
}

void JosekiTreeView::setCompactLayout(bool compact)
{
    if (m_compactLayout == compact) return;
    m_compactLayout = compact;
    JosekiSettings::josekiTreeCompactLayout.set(compact);
    rebuild();
    emit viewOptionsChanged();
}

void JosekiTreeView::setEdgeWeightEnabled(bool enabled)
{
    if (m_edgeWeightEnabled == enabled) return;
    m_edgeWeightEnabled = enabled;
    JosekiSettings::josekiTreeEdgeWeightEnabled.set(enabled);
    rebuild();
    emit viewOptionsChanged();
}

void JosekiTreeView::setEvalAccentEnabled(bool enabled)
{
    if (m_evalAccentEnabled == enabled) return;
    m_evalAccentEnabled = enabled;
    JosekiSettings::josekiTreeEvalAccentEnabled.set(enabled);
    rebuild();
    emit viewOptionsChanged();
}

void JosekiTreeView::setZoomPercent(int percent)
{
    const int clamped = qBound(JosekiSettings::josekiTreeZoomPercent.minimum(), percent,
                               JosekiSettings::josekiTreeZoomPercent.maximum());
    if (clamped == m_zoomPercent) return;
    m_zoomPercent = clamped;
    JosekiSettings::josekiTreeZoomPercent.set(clamped);
    applyZoom();
    scrollToSelectedNode();
}

bool JosekiTreeView::isCollapsed(int nodeId) const
{
    return m_layout.isCollapsed(rowOf(nodeId));
}

bool JosekiTreeView::isCollapsible(int nodeId) const
{
    return m_layout.isCollapsible(rowOf(nodeId));
}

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

JosekiTreeNodeItem *JosekiTreeView::nodeItemAt(const QPoint &viewportPos) const
{
    const QPointF scenePt = mapToScene(viewportPos);
    if (m_headerBand && m_headerBand->sceneBoundingRect().contains(scenePt)) return nullptr;
    const QList<QGraphicsItem *> hits = m_scene->items(scenePt);
    for (QGraphicsItem *hit : hits) {
        for (; hit; hit = hit->parentItem()) {
            if (auto *item = qgraphicsitem_cast<JosekiTreeNodeItem *>(hit)) return item;
        }
    }
    return nullptr;
}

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
    case Qt::Key_Home:
        return m_items.value(0, nullptr);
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
    default:
        return nullptr;
    }
}

void JosekiTreeView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (const JosekiTree::Node *node = m_snapshot.nodeAt(m_selectedNodeId)) {
            event->accept();
            if (isCollapsed(node->id)) {
                setCollapsed(node->id, false);
            } else if (node->hasUnexpandedChildren && !node->isTransposition && !node->isCycle) {
                emit expandBranchRequested(node->id);
            } else {
                emit nodeActivated(node->id);
            }
            return;
        }
    }

    static const QList<int> kNavKeys{Qt::Key_Right, Qt::Key_Left, Qt::Key_Up, Qt::Key_Down,
                                     Qt::Key_Home, Qt::Key_End};
    if (!m_selectedItem || !kNavKeys.contains(event->key())) {
        QGraphicsView::keyPressEvent(event);
        return;
    }
    event->accept();
    const JosekiTreeNodeItem *target = keyTarget(event->key());
    if (target && target != m_selectedItem) selectNode(target->nodeId(), false, true);
}

void JosekiTreeView::mouseMoveEvent(QMouseEvent *event)
{
    const JosekiTreeNodeItem *hit = nodeItemAt(event->pos());
    if (hit && !hit->isOmittedChip()) {
        updateTranspositionHover(hit->nodeId());
    } else {
        clearTranspositionHover();
    }
    QGraphicsView::mouseMoveEvent(event);
}

void JosekiTreeView::leaveEvent(QEvent *event)
{
    clearTranspositionHover();
    QGraphicsView::leaveEvent(event);
}

void JosekiTreeView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() & Qt::LeftButton) {
        if (const JosekiTreeNodeItem *hit = nodeItemAt(event->pos())) {
            event->accept();
            if (hit->isOmittedChip()) {
                emit showAllMovesRequested(hit->parentNodeId());
            } else {
                selectNode(hit->nodeId(), false, true);
            }
            return;
        }
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void JosekiTreeView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() & Qt::LeftButton) {
        if (const JosekiTreeNodeItem *hit = nodeItemAt(event->pos())) {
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
    QGraphicsView::mouseDoubleClickEvent(event);
}

void JosekiTreeView::contextMenuEvent(QContextMenuEvent *event)
{
    showContextMenu(event->pos(), event->globalPos());
    event->accept();
}

void JosekiTreeView::showContextMenu(const QPoint &viewportPos, const QPoint &globalPos)
{
    const JosekiTreeNodeItem *hit = nodeItemAt(viewportPos);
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
    QAction *zoomInAction = menu.addAction(tr("拡大"));
    zoomInAction->setEnabled(m_zoomPercent < JosekiSettings::josekiTreeZoomPercent.maximum());
    QAction *zoomOutAction = menu.addAction(tr("縮小"));
    zoomOutAction->setEnabled(m_zoomPercent > JosekiSettings::josekiTreeZoomPercent.minimum());
    QAction *zoomResetAction = menu.addAction(tr("標準の大きさ（100%）"));
    zoomResetAction->setEnabled(m_zoomPercent != JosekiSettings::josekiTreeZoomPercent.defaultValue());

    QAction *chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == collapseAction) setCollapsed(nodeId, !isCollapsed(nodeId));
    else if (chosen == expandAllAction) expandAllCollapsed();
    else if (chosen == compactAction) setCompactLayout(compactAction->isChecked());
    else if (chosen == edgeWeightAction) setEdgeWeightEnabled(edgeWeightAction->isChecked());
    else if (chosen == evalAccentAction) setEvalAccentEnabled(evalAccentAction->isChecked());
    else if (chosen == zoomInAction) setZoomPercent(m_zoomPercent + kZoomStep);
    else if (chosen == zoomOutAction) setZoomPercent(m_zoomPercent - kZoomStep);
    else if (chosen == zoomResetAction) setZoomPercent(100);
}

void JosekiTreeView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta != 0) setZoomPercent(m_zoomPercent + (delta > 0 ? kZoomStep : -kZoomStep));
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

bool JosekiTreeView::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::NativeGesture) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            setZoomPercent(m_zoomPercent + qRound(gesture->value() * 100.0));
            return true;
        }
    }
    return QGraphicsView::viewportEvent(event);
}

void JosekiTreeView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
    QTimer::singleShot(0, this, &JosekiTreeView::scrollToSelectedNode);
}

void JosekiTreeView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    QTimer::singleShot(0, this, &JosekiTreeView::scrollToSelectedNode);
}

void JosekiTreeView::changeEvent(QEvent *event)
{
    QGraphicsView::changeEvent(event);
    if (event->type() != QEvent::FontChange || !m_scene || m_rebuilding) return;
    const int x = horizontalScrollBar()->value();
    const int y = verticalScrollBar()->value();
    rebuild();
    horizontalScrollBar()->setValue(x);
    verticalScrollBar()->setValue(y);
}

void JosekiTreeView::scrollContentsBy(int dx, int dy)
{
    QGraphicsView::scrollContentsBy(dx, dy);
    updateStickyHeader();
}
