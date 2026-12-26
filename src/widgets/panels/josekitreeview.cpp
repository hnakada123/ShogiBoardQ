/// @file josekitreeview.cpp
/// @brief 定跡ツリーの図の実装（作り直し・選択・表示の設定・キー／マウス操作）

#include "josekitreeview.h"

#include "josekisettings.h"
#include "treenodedrawing.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QGraphicsSimpleTextItem>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QShowEvent>
#include <QStyle>
#include <QToolTip>

// ============================================================
// 生成・データ設定
// ============================================================

JosekiTreeView::JosekiTreeView(QWidget *parent)
    : ShogiTreeGraphicsView(parent)
    , m_diagram(scene())
    , m_compactLayout(JosekiSettings::josekiTreeCompactLayout())
{
    setObjectName(QStringLiteral("josekiTreeView"));
    setMouseTracking(true);

    m_style.subLabelMode = static_cast<SubLabelMode>(JosekiSettings::josekiTreeSubLabelMode());
    m_style.edgeWeightEnabled = JosekiSettings::josekiTreeEdgeWeightEnabled();
    m_style.evalAccentEnabled = JosekiSettings::josekiTreeEvalAccentEnabled();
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
// 作り直し・見出し
// ============================================================

void JosekiTreeView::rebuild()
{
    if (m_rebuilding) return;
    const QScopedValueRollback<bool> guard(m_rebuilding, true);

    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
    m_scene->clear();
    resetStickyHeader();
    m_diagram.clear();
    m_hoveredNodeId = -1;
    m_selectedItem = nullptr;

    if (m_snapshot.isEmpty()) {
        showEmptyMessage();
        return;
    }

    m_rows.rebuild(m_snapshot, m_compactLayout);
    const QString rootText = m_rootLabel.isEmpty() ? tr("開始局面") : m_rootLabel;
    m_diagram.measure(m_snapshot, rootText, m_style.subLabelMode);
    setStickyHeaderHeight(m_diagram.headerHeight());
    m_diagram.draw(m_snapshot, m_rows, rootText, m_style, palette().color(QPalette::Text));
    m_scene->setItemIndexMethod(QGraphicsScene::BspTreeIndex);

    const QSizeF size = m_diagram.sceneSize(m_snapshot.nodes.constFirst().ply, m_rows.layout().laneCount());
    updateSceneRectAndHeader(size.width(), size.height(), m_diagram.headerHeight());
    m_search.apply(m_snapshot, m_diagram);
    applySelection(false);
}

void JosekiTreeView::showEmptyMessage()
{
    setStickyHeaderHeight(0.0);
    const QString msg = m_emptyMessage.isEmpty()
        ? tr("定跡ファイルを開くと、ここに定跡ツリーが表示されます。")
        : m_emptyMessage;
    auto *placeholder = m_scene->addSimpleText(msg, TreeNodeDrawing::baseFont(10));
    placeholder->setBrush(palette().color(QPalette::PlaceholderText));
    placeholder->setPos(24.0, 24.0);
    m_scene->setItemIndexMethod(QGraphicsScene::BspTreeIndex);
    m_scene->setSceneRect(QRectF(0, 0, qMax<qreal>(360.0, placeholder->boundingRect().width() + 48.0), 120.0));
    m_search.clearMatches();
}

void JosekiTreeView::drawStickyHeaderLabels(QPainter *painter, const QRectF &visibleRect, qreal headerTop)
{
    if (m_snapshot.isEmpty()) return;
    m_diagram.drawHeaderLabels(painter, visibleRect, headerTop, m_snapshot.nodes.constFirst().ply,
                               palette().color(QPalette::Text));
}

// ============================================================
// 選択・スクロール・検索
// ============================================================

void JosekiTreeView::selectNode(int nodeId, bool center, bool emitSignal)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) return;

    m_selectedNodeId = nodeId;
    m_selectedPathKey = node->pathKey;

    if (m_rows.reveal(nodeId, node->depth)) {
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
    JosekiTreeNodeItem *item = m_diagram.itemFor(m_selectedNodeId);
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

void JosekiTreeView::setSearchFilter(const QString &query)
{
    if (!m_search.setQuery(query)) return;
    m_search.apply(m_snapshot, m_diagram);
    jumpToNextSearchMatch();
}

void JosekiTreeView::jumpToNextSearchMatch()
{
    const int nodeId = m_search.next();
    if (nodeId >= 0) selectNode(nodeId, true, true);
}

// ============================================================
// 表示設定・折りたたみ
// ============================================================

void JosekiTreeView::setSubLabelMode(SubLabelMode mode)
{
    if (m_style.subLabelMode == mode) return;
    m_style.subLabelMode = mode;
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
    if (m_style.edgeWeightEnabled == enabled) return;
    m_style.edgeWeightEnabled = enabled;
    JosekiSettings::josekiTreeEdgeWeightEnabled.set(enabled);
    rebuild();
}

void JosekiTreeView::setEvalAccentEnabled(bool enabled)
{
    if (m_style.evalAccentEnabled == enabled) return;
    m_style.evalAccentEnabled = enabled;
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
    return JosekiTreeDiagram::fittingMaxDepth(usableW / scale, m_style.subLabelMode);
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

void JosekiTreeView::setCollapsed(int nodeId, bool collapsed)
{
    const int headId = m_rows.setCollapsed(nodeId, collapsed);
    if (headId < 0) return;
    rebuild();
    if (!m_selectedItem) selectNode(headId, false, true);
}

void JosekiTreeView::expandAllCollapsed()
{
    if (m_rows.expandAll()) rebuild();
}

void JosekiTreeView::clearCollapsedState()
{
    m_rows.expandAll();
}

// ============================================================
// キー・マウス・コンテキストメニュー
// ============================================================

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
    const JosekiTreeNodeItem *target = m_diagram.neighbor(m_selectedItem, event->key(), m_snapshot, m_rows);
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
        m_diagram.highlightTranspositions(m_snapshot, hoveredId);
    }
    ShogiTreeGraphicsView::mouseMoveEvent(event);
}

void JosekiTreeView::leaveEvent(QEvent *event)
{
    m_hoveredNodeId = -1;
    m_diagram.clearTranspositionHighlight();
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
    if (nodeId >= 0 && isCollapsible(nodeId)) {
        collapseAction = menu.addAction(isCollapsed(nodeId) ? tr("この変化を展開する") : tr("この変化を折りたたむ"));
    }
    QAction *expandAllAction = nullptr;
    if (m_rows.hasCollapsed()) expandAllAction = menu.addAction(tr("折りたたんだ変化をすべて展開"));

    QAction *autoDepthAction = menu.addAction(tr("深さを横幅に合わせる"));
    autoDepthAction->setCheckable(true);
    autoDepthAction->setChecked(m_autoDepthEnabled);

    QAction *compactAction = menu.addAction(tr("変化を詰めて表示する"));
    compactAction->setCheckable(true);
    compactAction->setChecked(m_compactLayout);

    QAction *edgeWeightAction = menu.addAction(tr("出現比率を枝の太さに反映"));
    edgeWeightAction->setCheckable(true);
    edgeWeightAction->setChecked(m_style.edgeWeightEnabled);

    QAction *evalAccentAction = menu.addAction(tr("評価値の色バーを表示"));
    evalAccentAction->setCheckable(true);
    evalAccentAction->setChecked(m_style.evalAccentEnabled);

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
