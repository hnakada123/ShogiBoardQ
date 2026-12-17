/// @file branchtreeview.cpp
/// @brief 分岐ツリーの図の実装（ツリーの変更・描画・強調・操作）

#include "branchtreeview.h"

#include "analysissettings.h"
#include "automationmeta.h"
#include "branchnodeitem.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifupresentation.h"
#include "logcategories.h"
#include "treenodedrawing.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QGraphicsPathItem>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>

#include <climits>
#include <cmath>

namespace {
constexpr qreal kBaseX  = 40.0;
constexpr qreal kShiftX = 40.0;
constexpr qreal kBaseY  = 40.0;
constexpr qreal kStepY  = 56.0;
constexpr qreal kHeaderHeight = 22.0;
// 細工された長大棋譜・長大終局テキストによる GUI フリーズ / メモリ枯渇を防ぐ上限（M-8）
constexpr qsizetype kMaxNodeLabelChars = 64;
constexpr qsizetype kMaxNodeTooltipChars = 256;
constexpr qreal kMaxColumnSpacing = 320.0;
constexpr int kMaxDrawnNodes = 10000;
constexpr int kMaxDrawnPlies = 2000;

QString clipText(QString text, qsizetype maxChars)
{
    if (text.size() <= maxChars) return text;
    qsizetype end = maxChars;
    if (end > 0 && text.at(end - 1).isHighSurrogate()) --end;
    return text.left(end) + QChar(u'…');
}

QFont labelFont(const KifuBranchNode* node)
{
    return TreeNodeDrawing::moveLabelFont(node->isActualMove());
}

QString labelOf(const KifuBranchNode* node, bool fullOrigin = false)
{
    return clipText(KifuPresentation::nodeLabel(*node, fullOrigin),
                    fullOrigin ? kMaxNodeTooltipChars : kMaxNodeLabelChars);
}

qreal requiredColumnSpacing(const KifuBranchNode* node, const QFontMetrics& fm)
{
    const qreal spacing = fm.horizontalAdvance(labelOf(node)) + 48;
    return qMin(spacing, kMaxColumnSpacing);
}

qreal requiredColumnSpacing(const KifuBranchNode* node)
{
    return requiredColumnSpacing(node, QFontMetrics(labelFont(node)));
}

BranchNodeItem::Content moveContent(const KifuBranchNode* node)
{
    BranchNodeItem::Content content;
    content.label = labelOf(node);
    content.tooltip = labelOf(node, true);
    content.font = labelFont(node);
    content.fill = TreeNodeDrawing::moverFillColor(node->mover());
    return content;
}

QPen edgePen() { return QPen(QColor(90, 90, 90), 1.0); }
QPen pathEdgePen() { return QPen(QColor(40, 110, 210), 2.6); }
} // namespace

// ============================================================
// 生成・ツリー
// ============================================================

BranchTreeView::BranchTreeView(QWidget* parent)
    : ShogiTreeGraphicsView(parent)
{
    setObjectName(QStringLiteral("branchTreeView"));
    AutomationMeta::markBranchTreeView(this);

    m_compactLayout = AnalysisSettings::branchTreeCompactLayout();
    configureZoom(AnalysisSettings::branchTreeZoomPercent.minimum(),
                  AnalysisSettings::branchTreeZoomPercent.maximum(),
                  AnalysisSettings::branchTreeZoomPercent.defaultValue(),
                  AnalysisSettings::branchTreeZoomPercent());
    rebuild();
}

BranchTreeView::~BranchTreeView() = default;

void BranchTreeView::setTree(KifuBranchTree* tree)
{
    if (m_tree != tree) {
        if (m_tree) disconnect(m_tree, nullptr, this, nullptr);
        m_tree = tree;
        if (tree) {
            connect(tree, &KifuBranchTree::nodeAppended, this, &BranchTreeView::onNodeAppended);
            connect(tree, &KifuBranchTree::childrenReordered, this, &BranchTreeView::onStructureChanged);
            connect(tree, &KifuBranchTree::subtreeRemoved, this, &BranchTreeView::onStructureChanged);
            connect(tree, &KifuBranchTree::reset, this, &BranchTreeView::onStructureChanged);
        }
    }
    rebuild();
}

KifuBranchTree* BranchTreeView::tree() const { return m_tree; }

void BranchTreeView::onNodeAppended(int parentId, int nodeId)
{
    Q_UNUSED(parentId)
    const KifuBranchNode* node = m_tree ? m_tree->nodeAt(nodeId) : nullptr;
    if (!node || !appendNode(node)) {
        rebuild();
        return;
    }
    applyCurrent(false);
}

void BranchTreeView::onStructureChanged() { rebuild(); }

void BranchTreeView::refreshNode(int nodeId)
{
    BranchNodeItem* item = m_items.value(nodeId, nullptr);
    const KifuBranchNode* node = m_tree ? m_tree->nodeAt(nodeId) : nullptr;
    if (item && node) item->setComment(node->comment());
}

void BranchTreeView::syncRowsFromTree(const QList<BranchLine>& lines)
{
    m_layout.rows.clear();
    m_rowOf.clear();
    m_layout.rows.reserve(lines.size());
    QSet<int> heads;
    for (qsizetype lineIdx = 0; lineIdx < lines.size(); ++lineIdx) {
        const BranchLine& line = lines.at(lineIdx);
        BranchTreeLayout::Row row;
        row.startPly = line.branchPly > 0 ? line.branchPly : 1;
        row.length = line.length();
        const QList<KifuBranchNode*> added = line.nodesFrom(lineIdx > 0 ? row.startPly : 0);
        if (lineIdx > 0 && !added.isEmpty()) {
            row.headNodeId = added.first()->nodeId();
            heads.insert(row.headNodeId);
        }
        if (line.branchPoint != nullptr) row.parent = rowOf(line.branchPoint->nodeId());
        for (const KifuBranchNode* node : added) {
            if (!m_rowOf.contains(node->nodeId())) m_rowOf.insert(node->nodeId(), static_cast<int>(lineIdx));
        }
        m_layout.rows.append(row);
    }
    m_layout.collapsedHeads.intersect(heads);
}

// ============================================================
// 描画
// ============================================================

void BranchTreeView::rebuild()
{
    ++m_rebuildCount;
    // 大量ノード追加中の BSP ツリー逐次更新を抑止し、一括追加後に再構築する
    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
    m_scene->clear();
    resetStickyHeader();
    m_items.clear();
    m_edgeInto.clear();
    m_highlightedEdges.clear();
    m_maxDrawnPly = 0;
    m_currentItem = nullptr;

    const QList<BranchLine> lines = m_tree ? m_tree->allLines() : QList<BranchLine>();
    syncRowsFromTree(lines);
    m_layout.assignLanes(m_compactLayout);
    const QList<int> hiddenCounts = m_layout.computeHiddenNodeCounts();

    m_columnSpacing = 110.0;
    const QFontMetrics moveFm(TreeNodeDrawing::moveLabelFont(true));
    const QFontMetrics nonMoveFm(TreeNodeDrawing::moveLabelFont(false));
    int scannedForSpacing = 0;
    for (qsizetype row = 0; row < lines.size() && scannedForSpacing < kMaxDrawnNodes; ++row) {
        const QList<KifuBranchNode*> nodes = lines.at(row).nodesFrom(qMax(1, m_layout.rows.at(row).startPly));
        for (const KifuBranchNode* node : nodes) {
            const QFontMetrics& fm = node->isActualMove() ? moveFm : nonMoveFm;
            m_columnSpacing = qMax(m_columnSpacing, requiredColumnSpacing(node, fm));
            if (m_columnSpacing >= kMaxColumnSpacing || ++scannedForSpacing >= kMaxDrawnNodes) break;
        }
        if (m_columnSpacing >= kMaxColumnSpacing) break;
    }

    setStickyHeaderHeight(kHeaderHeight);

    const KifuBranchNode* root = m_tree ? m_tree->root() : nullptr;
    BranchNodeItem::Content start;
    start.label = tr("開始局面");
    start.font = TreeNodeDrawing::baseFont(10);
    start.fill = TreeNodeDrawing::rootFillColor();
    start.start = true;
    auto* startItem = new BranchNodeItem(root ? root->nodeId() : -1, 0, 0, start, QPointF(kBaseX + kShiftX, laneY(0)));
    m_scene->addItem(startItem);
    if (root) {
        startItem->setComment(root->comment());
        m_items.insert(root->nodeId(), startItem);
    }

    for (qsizetype row = 0; row < lines.size() && m_items.size() < kMaxDrawnNodes; ++row) {
        const int r = static_cast<int>(row);
        if (m_layout.laneForRow(r) < 0) continue;
        const QList<KifuBranchNode*> nodes = lines.at(row).nodesFrom(qMax(1, m_layout.rows.at(row).startPly));
        const int lastPly = m_layout.lastVisiblePly(r);
        const int rowHidden = (row < hiddenCounts.size()) ? hiddenCounts.at(row) : 0;
        for (const KifuBranchNode* node : nodes) {
            if (node->ply() > lastPly || m_items.size() >= kMaxDrawnNodes) break;
            const BranchNodeItem* prev = m_items.value(node->parent()->nodeId(), startItem);
            addEdge(prev, addNode(r, node, rowHidden));
        }
    }
    m_scene->setItemIndexMethod(QGraphicsScene::BspTreeIndex);
    qCDebug(lcUi).noquote() << "[BranchTreeView] rebuild: rows=" << m_layout.rows.size()
                            << "lanes=" << m_layout.laneCount() << "compact=" << m_compactLayout;

    updateSceneRect();
    applyCurrent(false);
}

BranchNodeItem* BranchTreeView::addNode(int row, const KifuBranchNode* node, int collapsedHiddenCount)
{
    const QPointF center(kBaseX + kShiftX + node->ply() * m_columnSpacing, laneY(m_layout.laneForRow(row)));
    auto* item = new BranchNodeItem(node->nodeId(), row, node->ply(), moveContent(node), center);
    m_scene->addItem(item);
    item->setComment(node->comment());
    if (row >= 1 && m_layout.isCollapsed(row) && node->ply() == qMax(1, m_layout.rows.at(row).startPly)) {
        const int hidden = (collapsedHiddenCount >= 0) ? collapsedHiddenCount : m_layout.hiddenNodeCount(row);
        item->setCollapsedBadge(hidden, palette().color(QPalette::Text));
    }
    m_items.insert(node->nodeId(), item);
    if (node->ply() > m_maxDrawnPly) m_maxDrawnPly = node->ply();
    return item;
}

void BranchTreeView::addEdge(const BranchNodeItem* from, const BranchNodeItem* to)
{
    if (!from || !to) return;
    auto* edge = m_scene->addPath(TreeNodeDrawing::buildElbowEdgePath(from->frame(), to->frame(), true), edgePen());
    edge->setZValue(0);
    m_edgeInto.insert(to->nodeId(), edge);
}

bool BranchTreeView::appendNode(const KifuBranchNode* node)
{
    const KifuBranchNode* parent = node->parent();
    if (!parent || node->childCount() != 0 || parent->childCount() != 1) return false;
    const BranchNodeItem* prev = m_items.value(parent->nodeId(), nullptr);
    if (!prev) return false;
    const int row = prev->row();
    const int ply = node->ply();
    if (row < 0 || row >= m_layout.rows.size()) return false;
    BranchTreeLayout::Row& rv = m_layout.rows[row];
    if (rv.length != ply) return false;
    const int lane = m_layout.laneForRow(row);
    if (lane < 0 || m_layout.isCollapsed(row)) return false;

    if (m_compactLayout) {
        for (qsizetype other = 0; other < m_layout.rows.size(); ++other) {
            if (other == row || m_layout.laneForRow(static_cast<int>(other)) != lane) continue;
            const int otherStart = qMax(1, m_layout.rows.at(other).startPly);
            if (otherStart > rv.startPly && otherStart <= ply + 1) return false;
        }
    }
    if (m_items.size() >= kMaxDrawnNodes) return true;
    if (requiredColumnSpacing(node) > m_columnSpacing) return false;

    ++rv.length;
    m_rowOf.insert(node->nodeId(), row);
    addEdge(prev, addNode(row, node));
    updateSceneRect();
    return true;
}

void BranchTreeView::drawStickyHeaderLabels(QPainter* painter, const QRectF& visibleRect, qreal headerTop)
{
    const int maxPly = qMin(m_maxDrawnPly, kMaxDrawnPlies);
    if (maxPly < 1 || m_columnSpacing <= 0.0) return;

    const qreal originX = kBaseX + kShiftX;
    const int firstPly = qMax(1, static_cast<int>(std::floor((visibleRect.left() - originX) / m_columnSpacing)) - 1);
    const int lastPly = qMin(maxPly, static_cast<int>(std::ceil((visibleRect.right() - originX) / m_columnSpacing)) + 1);
    if (firstPly > lastPly) return;

    const QFont headerFont = TreeNodeDrawing::baseFont(9);
    painter->setFont(headerFont);
    painter->setPen(palette().color(QPalette::Text));
    const QFontMetricsF fm(headerFont);
    const qreal baselineY = headerTop + kHeaderHeight - fm.descent() - 1.0;

    for (int ply = firstPly; ply <= lastPly; ++ply) {
        const QString text = tr("%1手目").arg(ply);
        const qreal x = originX + static_cast<qreal>(ply) * m_columnSpacing;
        painter->drawText(QPointF(x - fm.horizontalAdvance(text) / 2.0, baselineY), text);
    }
}

void BranchTreeView::updateSceneRect()
{
    const int mainLen = m_layout.rows.isEmpty() ? 0 : qMax(0, m_layout.rows.at(0).length - 1);
    const int spanLen = qMax(mainLen, maxDrawnPly());
    const qreal width  = (kBaseX + kShiftX) + m_columnSpacing * qMax(40, spanLen + 6) + 40.0;
    const qreal height = 30 + kStepY * static_cast<qreal>(qMax(2, m_layout.laneCount() + 1));
    updateSceneRectAndHeader(width, height, kHeaderHeight);
}

qreal BranchTreeView::laneY(int lane) const
{
    return kBaseY + qMax(0, lane) * kStepY;
}

// ============================================================
// 表示中の手・表示設定・折りたたみ
// ============================================================

void BranchTreeView::setCurrentNode(int nodeId, bool center)
{
    m_currentNodeId = nodeId;
    const KifuBranchNode* node = m_tree ? m_tree->nodeAt(nodeId) : nullptr;
    const int row = rowOf(nodeId);
    if (node && row >= 0 && m_layout.reveal(row, node->ply())) {
        rebuild();
        if (center) applyCurrent(true);
        return;
    }
    applyCurrent(center);
}

int BranchTreeView::currentNodeId() const
{
    return m_currentItem ? m_currentItem->nodeId() : -1;
}

void BranchTreeView::applyCurrent(bool center)
{
    BranchNodeItem* item = m_items.value(m_currentNodeId, nullptr);
    if (m_currentItem && m_currentItem != item) m_currentItem->setCurrent(false);
    m_currentItem = item;
    if (!item) {
        highlightPathTo(nullptr);
        return;
    }
    item->setCurrent(true);
    highlightPathTo(m_tree ? m_tree->nodeAt(item->nodeId()) : nullptr);
    scrollToGraphicsItem(item, center, false);
}

void BranchTreeView::highlightPathTo(const KifuBranchNode* node)
{
    QList<QGraphicsPathItem*> path;
    for (const KifuBranchNode* current = node; current; current = current->parent()) {
        if (QGraphicsPathItem* edge = m_edgeInto.value(current->nodeId(), nullptr)) path.append(edge);
    }

    qsizetype common = 0;
    while (common < path.size() && common < m_highlightedEdges.size()
           && path.at(path.size() - 1 - common) == m_highlightedEdges.at(m_highlightedEdges.size() - 1 - common)) {
        ++common;
    }
    for (qsizetype i = 0; i < m_highlightedEdges.size() - common; ++i) {
        QGraphicsPathItem* edge = m_highlightedEdges.at(i);
        edge->setPen(edgePen());
        edge->setZValue(0);
    }
    for (qsizetype i = 0; i < path.size() - common; ++i) {
        QGraphicsPathItem* edge = path.at(i);
        edge->setPen(pathEdgePen());
        edge->setZValue(1);
    }
    m_highlightedEdges = path;
}

void BranchTreeView::scrollToFocusItem()
{
    scrollToGraphicsItem(m_currentItem, false, false);
}

void BranchTreeView::rebuildForFontChange()
{
    rebuild();
}

void BranchTreeView::setCompactLayout(bool compact)
{
    if (m_compactLayout == compact) return;
    m_compactLayout = compact;
    AnalysisSettings::branchTreeCompactLayout.set(compact);
    rebuild();
    applyCurrent(true);
}

void BranchTreeView::setZoomPercent(int percent)
{
    if (!setZoomClamped(percent)) return;
    AnalysisSettings::branchTreeZoomPercent.set(m_zoomPercent);
    scrollToFocusItem();
}

int BranchTreeView::laneOf(int nodeId) const
{
    const BranchNodeItem* item = m_items.value(nodeId, nullptr);
    return item ? m_layout.laneForRow(item->row()) : -1;
}

bool BranchTreeView::isCollapsed(int nodeId) const { return m_layout.isCollapsed(rowOf(nodeId)); }
bool BranchTreeView::isCollapsible(int nodeId) const { return m_layout.isCollapsible(rowOf(nodeId)); }

void BranchTreeView::setCollapsed(int nodeId, bool collapsed)
{
    const int row = rowOf(nodeId);
    if (!m_layout.setCollapsed(row, collapsed)) return;
    rebuild();
    if (!m_currentItem) {
        if (BranchNodeItem* head = m_items.value(m_layout.rows.at(row).headNodeId, nullptr)) {
            head->setCurrent(true);
            m_currentItem = head;
        }
    }
}

void BranchTreeView::expandAll()
{
    if (!m_layout.expandAll()) return;
    rebuild();
}

// ============================================================
// キー・マウス・右クリックメニュー
// ============================================================

const BranchNodeItem* BranchTreeView::keyTarget(int key) const
{
    const BranchNodeItem* current = m_currentItem;
    const KifuBranchNode* node = (current && m_tree) ? m_tree->nodeAt(current->nodeId()) : nullptr;
    if (!node) return nullptr;
    const auto itemOf = [this](const KifuBranchNode* n) { return n ? m_items.value(n->nodeId(), nullptr) : nullptr; };

    switch (key) {
    case Qt::Key_Right: return itemOf(node->childAt(0));
    case Qt::Key_Left: return itemOf(node->parent());
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int lane = m_layout.laneForRow(current->row());
        const bool up = key == Qt::Key_Up;
        const BranchNodeItem* best = nullptr;
        int bestLane = up ? -1 : INT_MAX;
        for (const BranchNodeItem* item : std::as_const(m_items)) {
            if (item->ply() != current->ply()) continue;
            const int candidate = m_layout.laneForRow(item->row());
            if (candidate < 0) continue;
            if ((up && candidate < lane && candidate > bestLane) || (!up && candidate > lane && candidate < bestLane)) {
                bestLane = candidate;
                best = item;
            }
        }
        return best;
    }
    case Qt::Key_Home: return itemOf(m_tree->root());
    case Qt::Key_End: {
        const BranchNodeItem* last = current;
        for (const BranchNodeItem* next = itemOf(node->childAt(0)); next;) {
            last = next;
            node = node->childAt(0);
            next = itemOf(node->childAt(0));
        }
        return last;
    }
    default: return nullptr;
    }
}

void BranchTreeView::keyPressEvent(QKeyEvent* event)
{
    if (!m_clickEnabled || !m_currentItem || !isNavigationKey(event->key())) {
        ShogiTreeGraphicsView::keyPressEvent(event);
        return;
    }
    event->accept();
    const BranchNodeItem* target = keyTarget(event->key());
    if (target && target != m_currentItem) activate(target->nodeId());
}

void BranchTreeView::activate(int nodeId)
{
    setCurrentNode(nodeId);
    emit nodeActivated(nodeId);
}

void BranchTreeView::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_clickEnabled && (event->button() & Qt::LeftButton)) {
        if (const BranchNodeItem* hit = itemAtViewport<BranchNodeItem>(event->pos())) {
            activate(hit->nodeId());
            event->accept();
            return;
        }
    }
    ShogiTreeGraphicsView::mouseReleaseEvent(event);
}

void BranchTreeView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() & Qt::LeftButton) {
        const BranchNodeItem* hit = itemAtViewport<BranchNodeItem>(event->pos());
        if (hit && isCollapsed(hit->nodeId())) {
            setCollapsed(hit->nodeId(), false);
            event->accept();
            return;
        }
    }
    ShogiTreeGraphicsView::mouseDoubleClickEvent(event);
}

void BranchTreeView::contextMenuEvent(QContextMenuEvent* event)
{
    showContextMenu(event->pos(), event->globalPos());
    event->accept();
}

void BranchTreeView::showContextMenu(const QPoint& viewportPos, const QPoint& globalPos)
{
    const BranchNodeItem* hit = itemAtViewport<BranchNodeItem>(viewportPos);
    const int nodeId = hit ? hit->nodeId() : -1;

    QMenu menu(this);
    if (hit && m_clickEnabled) emit nodeContextMenuAboutToShow(nodeId, &menu);
    if (!menu.isEmpty()) menu.addSeparator();

    QAction* collapseAction = nullptr;
    if (hit && hit->row() >= 1 && isCollapsible(nodeId)) {
        collapseAction = menu.addAction(isCollapsed(nodeId) ? tr("この変化を展開する") : tr("この変化を折りたたむ"));
    }
    QAction* expandAllAction = nullptr;
    if (!m_layout.collapsedHeads.isEmpty()) expandAllAction = menu.addAction(tr("すべての変化を展開する"));
    QAction* compactAction = menu.addAction(tr("変化を詰めて表示する"));
    compactAction->setCheckable(true);
    compactAction->setChecked(m_compactLayout);
    menu.addSeparator();
    const ZoomMenuActions zoomActions = appendZoomMenuActions(menu);

    QAction* chosen = menu.exec(globalPos);
    if (chosen == nullptr) return;
    if (chosen == collapseAction) setCollapsed(nodeId, !isCollapsed(nodeId));
    else if (chosen == expandAllAction) expandAll();
    else if (chosen == compactAction) setCompactLayout(compactAction->isChecked());
    else (void)handleZoomMenuAction(chosen, zoomActions);
}
