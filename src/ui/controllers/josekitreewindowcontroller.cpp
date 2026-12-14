/// @file josekitreewindowcontroller.cpp
/// @brief 定跡ツリードックの UI 連携・盤面プレビュー・右クリックメニュー制御の実装

#include "josekitreewindowcontroller.h"

#include "appactivitystate.h"
#include "josekibooksession.h"
#include "josekimoveeditservice.h"
#include "josekisettings.h"
#include "josekitreebuildcoordinator.h"
#include "josekitreeview.h"
#include "kifunavigationstate.h"
#include "scaledboardpreviewwidget.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDockWidget>
#include <QLocale>
#include <QMenu>
#include <QStatusBar>

namespace {

QString formatSignedScore(int value)
{
    return value > 0 ? QStringLiteral("+%1").arg(value) : QString::number(value);
}

QString formatDetailLine(const JosekiTree::Node &node)
{
    if (node.id == 0) {
        return QCoreApplication::translate("JosekiTreeWindowController", "起点局面（%1手目） | %2")
            .arg(node.ply)
            .arg(node.afterSfen);
    }
    QStringList parts;
    parts.append(QCoreApplication::translate("JosekiTreeWindowController", "%1手目 %2")
                     .arg(node.ply)
                     .arg(node.tooltipMove));
    if (!node.nextMoveLabel.isEmpty()) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "応手:%1").arg(node.nextMoveLabel));
    }
    if (node.bookMove.value != 0 || node.bookMove.depth > 0) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "評価:%1(d%2)")
                         .arg(formatSignedScore(node.bookMove.value))
                         .arg(node.bookMove.depth));
    }
    if (node.bookMove.frequency > 0 || node.ratioPercent) {
        QString freq = QCoreApplication::translate("JosekiTreeWindowController", "頻度:%1")
                           .arg(QLocale().toString(node.bookMove.frequency));
        if (node.ratioPercent) freq += QStringLiteral("(%1%)").arg(QString::number(*node.ratioPercent, 'f', 1));
        parts.append(freq);
    }
    const QString comment = node.bookMove.comment.trimmed();
    if (!comment.isEmpty()) {
        constexpr qsizetype kMaxDetailCommentChars = 500;
        parts.append(comment.size() > kMaxDetailCommentChars
                         ? comment.left(kMaxDetailCommentChars) + QStringLiteral("…")
                         : comment);
    }
    return parts.join(QStringLiteral("  |  "));
}

} // namespace

// ============================================================
// 生成・ドック接続
// ============================================================

JosekiTreeWindowController::JosekiTreeWindowController(const Deps &deps, QObject *parent)
    : QObject(parent)
    , m_deps(deps)
    , m_kifuBridge({deps.parentWidget, deps.navState, deps.operationPolicy, deps.activity,
                    deps.boardMoves, deps.branchEdit, deps.navController})
{
    Q_ASSERT(m_deps.book && m_deps.navState && m_deps.activity && m_deps.boardMoves && m_deps.branchEdit
             && m_deps.navController);

    m_window = new JosekiTreeWindow(m_deps.parentWidget);
    m_previewBoard = new ScaledBoardPreviewWidget(m_window);
    m_previewBoard->setFlipped(JosekiSettings::josekiTreePreviewFlipped());
    m_window->setPreviewWidget(m_previewBoard);

    m_builder = std::make_unique<JosekiTreeBuildCoordinator>(
        JosekiTreeBuildCoordinator::Deps{m_deps.book, m_deps.josekiDisplay, &m_kifuBridge, m_window});

    connect(m_builder.get(), &JosekiTreeBuildCoordinator::buildingChanged,
            this, &JosekiTreeWindowController::onBuildingChanged);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::clearCollapsedStateRequested,
            this, &JosekiTreeWindowController::onClearCollapsedStateRequested);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::resetSelectionKeyRequested,
            this, &JosekiTreeWindowController::onResetSelectionKeyRequested);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::breadcrumbsReady,
            this, &JosekiTreeWindowController::onBreadcrumbsReady);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::navigationStateChanged,
            this, &JosekiTreeWindowController::onNavigationStateChanged);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::pinnedStateChanged,
            this, &JosekiTreeWindowController::onPinnedStateChanged);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::emptyStateReady,
            this, &JosekiTreeWindowController::onEmptyStateReady);
    connect(m_builder.get(), &JosekiTreeBuildCoordinator::snapshotReady,
            this, &JosekiTreeWindowController::onSnapshotReady);

    JosekiTreeView *view = m_window->treeView();
    connect(m_window, &JosekiTreeWindow::filterSettingsChanged,
            this, &JosekiTreeWindowController::onFilterSettingsChanged);
    connect(m_window, &JosekiTreeWindow::pinToggled, this, &JosekiTreeWindowController::onPinToggled);
    connect(m_window, &JosekiTreeWindow::resetExpansionsRequested,
            this, &JosekiTreeWindowController::onResetExpansionsRequested);
    connect(m_window, &JosekiTreeWindow::undoRequested,
            this, &JosekiTreeWindowController::onUndoRequested);
    connect(m_window, &JosekiTreeWindow::breadcrumbPlyRequested,
            this, &JosekiTreeWindowController::onBreadcrumbPlyRequested);
    connect(m_window, &JosekiTreeWindow::navigateFirstRequested,
            this, &JosekiTreeWindowController::onNavigateFirstRequested);
    connect(m_window, &JosekiTreeWindow::navigateBack10Requested,
            this, &JosekiTreeWindowController::onNavigateBack10Requested);
    connect(m_window, &JosekiTreeWindow::navigatePrevRequested,
            this, &JosekiTreeWindowController::onNavigatePrevRequested);
    connect(m_window, &JosekiTreeWindow::navigateNextRequested,
            this, &JosekiTreeWindowController::onNavigateNextRequested);
    connect(m_window, &JosekiTreeWindow::navigateFwd10Requested,
            this, &JosekiTreeWindowController::onNavigateFwd10Requested);
    connect(m_window, &JosekiTreeWindow::navigateLastRequested,
            this, &JosekiTreeWindowController::onNavigateLastRequested);
    connect(m_window, &JosekiTreeWindow::navigatePrevBranchRequested,
            this, &JosekiTreeWindowController::onNavigatePrevBranchRequested);
    connect(m_window, &JosekiTreeWindow::navigateNextBranchRequested,
            this, &JosekiTreeWindowController::onNavigateNextBranchRequested);
    connect(m_window, &JosekiTreeWindow::navigateToPlyRequested,
            this, &JosekiTreeWindowController::onNavigateToPlyRequested);
    connect(m_window, &JosekiTreeWindow::activateSelectedRequested,
            this, &JosekiTreeWindowController::onActivateSelectedRequested);
    connect(m_window, &JosekiTreeWindow::previewFlipRequested,
            m_previewBoard, &ScaledBoardPreviewWidget::toggleFlip);
    connect(m_window, &JosekiTreeWindow::previewVisibilityChanged,
            this, &JosekiTreeWindowController::onPreviewVisibilityChanged);

    connect(view, &JosekiTreeView::nodeSelected, this, &JosekiTreeWindowController::onNodeSelected);
    connect(view, &JosekiTreeView::nodeActivated, this, &JosekiTreeWindowController::onNodeActivated);
    connect(view, &JosekiTreeView::expandBranchRequested,
            this, &JosekiTreeWindowController::onExpandBranchRequested);
    connect(view, &JosekiTreeView::showAllMovesRequested,
            this, &JosekiTreeWindowController::onShowAllMovesRequested);
    connect(view, &JosekiTreeView::nodeContextMenuAboutToShow,
            this, &JosekiTreeWindowController::onNodeContextMenuAboutToShow);

    connect(m_previewBoard, &ScaledBoardPreviewWidget::flipToggled,
            this, &JosekiTreeWindowController::onPreviewFlipToggled);
    connect(m_previewBoard, &ScaledBoardPreviewWidget::doubleClicked,
            this, &JosekiTreeWindowController::onActivateSelectedRequested);

    connect(m_deps.navState, &KifuNavigationState::changed,
            this, &JosekiTreeWindowController::onNavigationOrActivityChanged);
    connect(m_deps.activity, &AppActivityState::changed,
            this, &JosekiTreeWindowController::onNavigationOrActivityChanged);
    connect(m_deps.book, &JosekiBookSession::contentChanged,
            this, &JosekiTreeWindowController::onBookContentChanged);
    connect(m_deps.book, &JosekiBookSession::busyChanged,
            this, &JosekiTreeWindowController::onBookContentChanged);
    connect(m_deps.book, &JosekiBookSession::undoAvailabilityChanged,
            this, &JosekiTreeWindowController::onUndoAvailabilityChanged);
    if (m_deps.josekiDisplay) {
        connect(m_deps.josekiDisplay, &QAction::toggled,
                this, &JosekiTreeWindowController::onNavigationOrActivityChanged);
    }
    onUndoAvailabilityChanged();
}

JosekiTreeWindowController::~JosekiTreeWindowController() = default;

JosekiTreeWindow *JosekiTreeWindowController::treeWindow() const
{
    return m_window;
}

void JosekiTreeWindowController::attachDock(QDockWidget *dock)
{
    m_dock = dock;
    m_dockShown = dock && dock->isVisible();
    if (dock) {
        connect(dock, &QDockWidget::visibilityChanged,
                this, &JosekiTreeWindowController::onDockVisibilityChanged);
    }
    if (m_dockShown) {
        if (m_window) (void)m_window->syncAutoDepth();
        m_deps.book->startDeferredLoad();
        scheduleRebuild(true);
    }
}

void JosekiTreeWindowController::showAndRaiseDock()
{
    if (!m_dock) return;
    m_dock->setVisible(true);
    m_dock->raise();
}

void JosekiTreeWindowController::scheduleRebuild(bool immediate)
{
    if (!isDockActive()) return;
    m_builder->scheduleRebuild(immediate);
}

bool JosekiTreeWindowController::isDockActive() const
{
    if (!m_window) return false;
    if (m_dock) return m_dockShown && m_window->isVisible();
    return m_window->isVisible();
}

// ============================================================
// ドック・設定・構築結果スロット
// ============================================================

void JosekiTreeWindowController::onDockVisibilityChanged(bool visible)
{
    m_dockShown = visible;
    if (visible) {
        if (m_window) (void)m_window->syncAutoDepth();
        m_deps.book->startDeferredLoad();
        scheduleRebuild(true);
    } else {
        m_builder->cancel();
        if (m_window) m_window->setBuilding(false);
    }
}

void JosekiTreeWindowController::onNavigationOrActivityChanged()
{
    scheduleRebuild(false);
}

void JosekiTreeWindowController::onBookContentChanged()
{
    scheduleRebuild(false);
}

void JosekiTreeWindowController::onFilterSettingsChanged()
{
    scheduleRebuild(false);
}

void JosekiTreeWindowController::onPinToggled(bool pinned)
{
    m_builder->setPinned(pinned);
}

void JosekiTreeWindowController::onResetExpansionsRequested()
{
    m_builder->resetExpansions();
}

void JosekiTreeWindowController::onUndoRequested()
{
    if (!m_deps.book->canUndo()) return;
    const QString desc = m_deps.book->undoText();
    if (!m_deps.book->undo()) return;
    if (m_deps.statusBar) {
        const QString msg = desc.isEmpty()
            ? QCoreApplication::translate("JosekiFileController", "直前の定跡の変更を元に戻しました")
            : QCoreApplication::translate("JosekiFileController", "元に戻しました: %1").arg(desc);
        m_deps.statusBar->showMessage(msg, 3000);
    }
}

void JosekiTreeWindowController::onUndoAvailabilityChanged()
{
    if (m_window) m_window->setUndoState(m_deps.book->canUndo(), m_deps.book->undoText());
}

void JosekiTreeWindowController::onBreadcrumbPlyRequested(int ply)
{
    if (m_builder->isBrowsing()) {
        if (isDockActive()) m_builder->navigateToPly(ply);
        return;
    }
    m_kifuBridge.selectPly(ply);
}

void JosekiTreeWindowController::onNavigateFirstRequested()
{
    if (!isDockActive()) return;
    m_builder->navigateFirst();
}

void JosekiTreeWindowController::onNavigateBack10Requested()
{
    if (!isDockActive()) return;
    m_builder->navigateStep(-10);
}

void JosekiTreeWindowController::onNavigatePrevRequested()
{
    if (!isDockActive()) return;
    m_builder->navigateStep(-1);
}

void JosekiTreeWindowController::onNavigateNextRequested()
{
    if (!isDockActive()) return;
    m_builder->navigateStep(1);
}

void JosekiTreeWindowController::onNavigateFwd10Requested()
{
    if (!isDockActive()) return;
    m_builder->navigateStep(10);
}

void JosekiTreeWindowController::onNavigateLastRequested()
{
    if (!isDockActive()) return;
    m_builder->navigateLast();
}

void JosekiTreeWindowController::onNavigatePrevBranchRequested()
{
    if (!isDockActive()) return;
    m_builder->navigatePrevBranch();
}

void JosekiTreeWindowController::onNavigateNextBranchRequested()
{
    if (!isDockActive()) return;
    m_builder->navigateNextBranch();
}

void JosekiTreeWindowController::onNavigateToPlyRequested(int ply)
{
    if (!isDockActive()) return;
    m_builder->navigateToPly(ply);
}

void JosekiTreeWindowController::onBuildingChanged(bool building)
{
    if (m_window) m_window->setBuilding(building);
}

void JosekiTreeWindowController::onClearCollapsedStateRequested()
{
    if (m_window) m_window->treeView()->clearCollapsedState();
}

void JosekiTreeWindowController::onResetSelectionKeyRequested()
{
    if (m_window) m_window->treeView()->resetSelectionKey();
}

void JosekiTreeWindowController::onBreadcrumbsReady(const QList<JosekiTreeWindow::BreadcrumbItem> &items)
{
    if (m_window) m_window->setBreadcrumbs(items, !m_builder->isBrowsing());
}

void JosekiTreeWindowController::onNavigationStateChanged(const JosekiTreeWindow::NavigationState &state)
{
    if (m_window) m_window->setNavigationState(state);
}

void JosekiTreeWindowController::onPinnedStateChanged(bool pinned, const QString &description)
{
    if (m_window) m_window->setPinned(pinned, description);
}

void JosekiTreeWindowController::onEmptyStateReady(const QString &message, const QString &status)
{
    if (!m_window) return;
    m_window->setBreadcrumbs({});
    m_window->setNavigationState(JosekiTreeWindow::NavigationState{});
    m_window->setSnapshot(m_builder->snapshot(), QString(), status, message);
    m_window->setSelectionDetail(QString(), tr("局面プレビュー"), false, tr("この局面へ移動"));
    if (m_previewBoard) m_previewBoard->clearPosition();
}

void JosekiTreeWindowController::onSnapshotReady(const JosekiTree::Snapshot &snapshot,
                                                 const QString &rootLabel,
                                                 const QString &status,
                                                 const QString &emptyMessage)
{
    if (!m_window) return;
    m_window->setSnapshot(snapshot, rootLabel, status, emptyMessage);
}

// ============================================================
// ノード選択・ミニ盤面プレビュー・棋譜連動
// ============================================================

void JosekiTreeWindowController::onNodeSelected(int nodeId)
{
    m_builder->setSelectedNodeId(nodeId);
    updateSelectionPresentation(nodeId);
}

void JosekiTreeWindowController::updateSelectionPresentation(int nodeId)
{
    if (!m_window) return;
    const JosekiTree::Node *node = m_builder->snapshot().nodeAt(nodeId);
    if (!node) {
        m_window->setSelectionDetail(QString(), tr("局面プレビュー"), false, tr("この局面へ移動"));
        return;
    }

    QString buttonText;
    const bool canAct = m_kifuBridge.canActivateNode(m_builder->activeRoot(), node, &buttonText);
    const QString heading = (node->id == 0)
        ? tr("起点局面（%1手目）").arg(node->ply)
        : tr("%1手目 %2").arg(node->ply).arg(node->tooltipMove);
    m_window->setSelectionDetail(formatDetailLine(*node), heading, canAct, buttonText);
    if (m_window->isPreviewVisible()) updatePreviewBoard(node);
}

void JosekiTreeWindowController::updatePreviewBoard(const JosekiTree::Node *node)
{
    if (!m_previewBoard || !node || node->afterSfen.isEmpty()) return;
    const std::optional<UsiMove> lastMove = (node->id > 0) ? UsiMove::parse(node->bookMove.move)
                                                           : m_builder->activeRoot().prevMove;
    const Turn mover = (node->id > 0) ? node->mover
                                      : (node->mover == Turn::Black ? Turn::White : Turn::Black);
    m_previewBoard->setPosition(node->afterSfen, lastMove, mover);
}

void JosekiTreeWindowController::onPreviewFlipToggled(bool flipped)
{
    JosekiSettings::josekiTreePreviewFlipped.set(flipped);
}

void JosekiTreeWindowController::onPreviewVisibilityChanged(bool visible)
{
    if (!visible || !m_window) return;
    updatePreviewBoard(m_builder->snapshot().nodeAt(m_window->treeView()->selectedNodeId()));
}

void JosekiTreeWindowController::onNodeActivated(int nodeId)
{
    m_kifuBridge.activateNode(m_builder->activeRoot(), m_builder->snapshot(), nodeId);
}

void JosekiTreeWindowController::onActivateSelectedRequested()
{
    if (!m_window) return;
    m_kifuBridge.activateNode(m_builder->activeRoot(), m_builder->snapshot(),
                              m_window->treeView()->selectedNodeId());
}

void JosekiTreeWindowController::onExpandBranchRequested(int nodeId)
{
    if (!isDockActive()) return;
    m_builder->expandBranch(nodeId);
}

void JosekiTreeWindowController::onShowAllMovesRequested(int parentNodeId)
{
    if (!isDockActive()) return;
    m_builder->showAllMoves(parentNodeId);
}

// ============================================================
// 右クリックメニュー・定跡編集
// ============================================================

void JosekiTreeWindowController::onNodeContextMenuAboutToShow(int nodeId, QMenu *menu)
{
    const JosekiTree::Node *node = m_builder->snapshot().nodeAt(nodeId);
    if (!node || !menu) return;
    m_contextNodeId = nodeId;
    m_contextPathKey = node->pathKey;

    const auto addItem = [menu](const QString &text, ContextAction act, bool enabled = true) {
        QAction *a = menu->addAction(text);
        a->setData(static_cast<int>(act));
        a->setEnabled(enabled);
        return a;
    };

    QString activateLabel;
    const bool canAct = m_kifuBridge.canActivateNode(m_builder->activeRoot(), node, &activateLabel);
    addItem(activateLabel, ContextAction::Activate, canAct);

    if (node->hasUnexpandedChildren && !node->isTransposition && !node->isCycle) {
        addItem(tr("ここからさらに展開（+%1手）").arg(JosekiTree::Options::kExpandStepPlies),
                ContextAction::ExpandMore);
    }
    if (node->omittedChildCount > 0) {
        addItem(tr("省略された %1 手をすべて表示").arg(node->omittedChildCount), ContextAction::ShowAllMoves);
    }
    if (node->isTransposition && node->transpositionTargetId >= 0) {
        addItem(tr("合流先の局面へジャンプ"), ContextAction::JumpToTransposition);
        addItem(tr("合流先をこの枝にも展開"), ContextAction::ExpandTransposition);
    }
    if (node->id > 0) addItem(tr("この局面を起点に固定"), ContextAction::PinThisPosition);

    menu->addSeparator();
    const bool canApplyKifu = m_kifuBridge.canEditKifu()
        && m_kifuBridge.resolveAnchorNode(m_builder->activeRoot()) != nullptr;
    if (node->id > 0) addItem(tr("この手順を棋譜に展開"), ContextAction::ApplyLineToKifu, canApplyKifu);
    if (!node->children.isEmpty()) {
        addItem(tr("この配下の表示中手順を棋譜に展開"), ContextAction::ApplySubtreeToKifu, canApplyKifu);
    }
    addItem(tr("この局面のSFENをコピー"), ContextAction::CopySfen);
    if (node->id > 0) addItem(tr("起点からの手順をコピー"), ContextAction::CopyMoves);

    menu->addSeparator();
    const bool editable = m_deps.book->canEdit();
    addItem(tr("この局面に定跡手を追加..."), ContextAction::AddBookMove, editable);
    if (node->id > 0) {
        addItem(tr("この定跡手を編集..."), ContextAction::EditBookMove, editable);
        addItem(tr("この定跡手を削除"), ContextAction::DeleteBookMove, editable);
        menu->addSeparator();
        addItem(tr("この手を先頭へ移動"), ContextAction::MoveBookMoveToTop, editable);
        addItem(tr("親局面を出現頻度順に並べる"), ContextAction::SortByFrequency, editable);
        addItem(tr("親局面を評価値順に並べる"), ContextAction::SortByValue, editable);
    }

    connect(menu, &QMenu::triggered, this, &JosekiTreeWindowController::onContextActionTriggered, Qt::UniqueConnection);
}

void JosekiTreeWindowController::onContextActionTriggered(QAction *action)
{
    if (!action || !action->data().isValid()) return;
    bool ok = false;
    const int code = action->data().toInt(&ok);
    if (!ok || code < static_cast<int>(ContextAction::Activate)
        || code > static_cast<int>(ContextAction::SortByValue)) {
        return;
    }
    const JosekiTree::Snapshot &snapshot = m_builder->snapshot();
    const int resolvedId = m_contextPathKey.isEmpty() ? m_contextNodeId : snapshot.findByPathKey(m_contextPathKey);
    const JosekiTree::Node *node = snapshot.nodeAt(resolvedId);
    if (!node) return;

    switch (static_cast<ContextAction>(code)) {
    case ContextAction::Activate:
        m_kifuBridge.activateNode(m_builder->activeRoot(), snapshot, node->id);
        break;
    case ContextAction::ExpandMore:
        onExpandBranchRequested(node->id);
        break;
    case ContextAction::ShowAllMoves:
        onShowAllMovesRequested(node->id);
        break;
    case ContextAction::ExpandTransposition:
        if (isDockActive()) m_builder->expandTransposition(node->pathKey);
        break;
    case ContextAction::JumpToTransposition:
        if (node->transpositionTargetId >= 0) m_window->treeView()->jumpToNode(node->transpositionTargetId);
        break;
    case ContextAction::PinThisPosition:
        if (isDockActive()) m_builder->pinNodeAsRoot(node->id);
        break;
    case ContextAction::ApplyLineToKifu:
        m_kifuBridge.applyToKifu(m_builder->activeRoot(), snapshot, node->id, false);
        break;
    case ContextAction::ApplySubtreeToKifu:
        m_kifuBridge.applyToKifu(m_builder->activeRoot(), snapshot, node->id, true);
        break;
    case ContextAction::CopySfen:
        QApplication::clipboard()->setText(node->afterSfen);
        break;
    case ContextAction::CopyMoves: {
        const QList<int> path = snapshot.pathNodeIds(node->id);
        QStringList labels;
        for (qsizetype i = 1; i < path.size(); ++i) labels.append(snapshot.nodes.at(path.at(i)).label);
        QApplication::clipboard()->setText(labels.join(QLatin1Char(' ')));
        break;
    }
    case ContextAction::AddBookMove:
        JosekiMoveEditService::addMove(m_deps.book, m_window, node->afterSfen, false);
        break;
    case ContextAction::EditBookMove:
        if (node->id > 0) JosekiMoveEditService::editMove(m_deps.book, m_window, node->beforeSfen, node->bookMove);
        break;
    case ContextAction::DeleteBookMove:
        if (node->id > 0) {
            JosekiMoveEditService::deleteMove(m_deps.book, m_window, node->beforeSfen, node->bookMove.move);
        }
        break;
    case ContextAction::MoveBookMoveToTop:
        if (node->id > 0) m_deps.book->moveMoveTo(node->beforeSfen, node->bookMove.move, 0);
        break;
    case ContextAction::SortByFrequency:
        if (node->id > 0) m_deps.book->sortMoves(node->beforeSfen, JosekiBook::SortKey::Frequency);
        break;
    case ContextAction::SortByValue:
        if (node->id > 0) m_deps.book->sortMoves(node->beforeSfen, JosekiBook::SortKey::Value);
        break;
    }
}
