/// @file josekitreewindowcontroller.cpp
/// @brief 定跡ツリードックの非同期構築・ミニ盤面・棋譜連動・定跡編集コントローラの実装

#include "josekitreewindowcontroller.h"

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "boardmovecontroller.h"
#include "branchtreeeditcontroller.h"
#include "dialogutils.h"
#include "josekibooksession.h"
#include "josekimovedialog.h"
#include "josekisettings.h"
#include "josekitablemodel.h"
#include "josekitreeview.h"
#include "josekitreewindow.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "kifupresentation.h"
#include "notificationpresenter.h"
#include "operationpolicy.h"
#include "scaledboardpreviewwidget.h"
#include "sfenutils.h"
#include "shogiposition.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDockWidget>
#include <QFileInfo>
#include <QLocale>
#include <QMenu>

namespace {
constexpr int kDebounceMs = 100;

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
    if (!comment.isEmpty()) parts.append(comment);
    return parts.join(QStringLiteral("  |  "));
}

KifuBranchNode *followUsiMoves(KifuBranchNode *anchor, const QStringList &usiMoves)
{
    KifuBranchNode *cur = anchor;
    for (const QString &usi : usiMoves) {
        if (!cur) return nullptr;
        KifuBranchNode *matched = nullptr;
        for (int i = 0; i < cur->childCount(); ++i) {
            KifuBranchNode *child = cur->childAt(i);
            if (child && child->isActualMove() && child->move().move.toString() == usi) {
                matched = child;
                break;
            }
        }
        cur = matched;
    }
    return cur;
}

} // namespace

// ============================================================
// 生成・ドック接続
// ============================================================

JosekiTreeWindowController::JosekiTreeWindowController(const Deps &deps, QObject *parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.book && m_deps.navState && m_deps.activity && m_deps.boardMoves && m_deps.branchEdit
             && m_deps.navController);

    m_window = new JosekiTreeWindow(m_deps.parentWidget);
    m_previewBoard = new ScaledBoardPreviewWidget(m_window);
    m_previewBoard->setFlipped(JosekiSettings::josekiTreePreviewFlipped());
    m_window->setPreviewWidget(m_previewBoard);

    m_debounceTimer.setSingleShot(true);
    m_debounceTimer.setInterval(kDebounceMs);
    connect(&m_debounceTimer, &QTimer::timeout, this, &JosekiTreeWindowController::onRebuildTimerTimeout);
    m_runner.connectFinished(this, &JosekiTreeWindowController::onBuildFinished);

    JosekiTreeView *view = m_window->treeView();
    connect(m_window, &JosekiTreeWindow::filterSettingsChanged,
            this, &JosekiTreeWindowController::onFilterSettingsChanged);
    connect(m_window, &JosekiTreeWindow::pinToggled, this, &JosekiTreeWindowController::onPinToggled);
    connect(m_window, &JosekiTreeWindow::resetExpansionsRequested,
            this, &JosekiTreeWindowController::onResetExpansionsRequested);
    connect(m_window, &JosekiTreeWindow::breadcrumbPlyRequested,
            this, &JosekiTreeWindowController::onBreadcrumbPlyRequested);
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
    if (m_deps.josekiDisplay) {
        connect(m_deps.josekiDisplay, &QAction::toggled,
                this, &JosekiTreeWindowController::onNavigationOrActivityChanged);
    }
}

JosekiTreeWindowController::~JosekiTreeWindowController()
{
    m_debounceTimer.stop();
    m_runner.cancel();
}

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

bool JosekiTreeWindowController::isDockActive() const
{
    if (!m_window) return false;
    if (m_dock) return m_dockShown && m_window->isVisible();
    return m_window->isVisible();
}

bool JosekiTreeWindowController::allowsAdvice() const
{
    return m_deps.operationPolicy
        ? m_deps.operationPolicy->capabilities().allowsMoveAdvice
        : (!m_deps.activity || AppCapabilities::compute(m_deps.activity->activity()).allowsMoveAdvice);
}

bool JosekiTreeWindowController::isDisplayEnabled() const
{
    return !m_deps.josekiDisplay || m_deps.josekiDisplay->isChecked();
}

// ============================================================
// スケジュール・非同期構築
// ============================================================

void JosekiTreeWindowController::onDockVisibilityChanged(bool visible)
{
    m_dockShown = visible;
    if (visible) {
        m_deps.book->startDeferredLoad();
        scheduleRebuild(true);
    } else {
        m_debounceTimer.stop();
        m_runner.cancel();
        if (m_window) m_window->setBuilding(false);
    }
}

void JosekiTreeWindowController::onNavigationOrActivityChanged()
{
    if (!isDockActive()) return;
    scheduleRebuild(false);
}

void JosekiTreeWindowController::onBookContentChanged()
{
    if (!isDockActive()) return;
    scheduleRebuild(false);
}

void JosekiTreeWindowController::onFilterSettingsChanged()
{
    scheduleRebuild(false);
}

void JosekiTreeWindowController::onPinToggled(bool pinned)
{
    if (pinned) {
        const RootSpec current = resolveRootSpec();
        m_pinned = true;
        m_pinnedSfen = current.sfen;
        m_pinnedPly = current.ply;
        m_pinnedPrevMove = current.prevMove;
        m_pinnedLabel = current.label;
        m_pinnedKifuNodeId = current.kifuNodeId;
        const QString desc = (current.ply > 0)
            ? tr("%1手目 %2").arg(current.ply).arg(current.label)
            : current.label;
        m_window->setPinned(true, desc);
    } else {
        m_pinned = false;
        m_pinnedSfen.clear();
        m_pinnedLabel.clear();
        m_pinnedKifuNodeId = -1;
        m_window->setPinned(false);
    }
    scheduleRebuild(true);
}

void JosekiTreeWindowController::onResetExpansionsRequested()
{
    m_extraDepthByPath.clear();
    m_showAllMovesPaths.clear();
    m_expandTranspositionPaths.clear();
    if (m_window) m_window->treeView()->clearCollapsedState();
    scheduleRebuild(true);
}

void JosekiTreeWindowController::onBreadcrumbPlyRequested(int ply)
{
    if (m_deps.navController) m_deps.navController->selectPly(ply);
}

void JosekiTreeWindowController::scheduleRebuild(bool immediate)
{
    if (!isDockActive()) return;
    if (immediate) {
        m_debounceTimer.stop();
        startBuild();
    } else {
        m_debounceTimer.start();
    }
}

void JosekiTreeWindowController::onRebuildTimerTimeout()
{
    if (!isDockActive()) return;
    startBuild();
}

JosekiTreeWindowController::RootSpec JosekiTreeWindowController::resolveRootSpec() const
{
    RootSpec spec;
    if (m_pinned && !m_pinnedSfen.isEmpty()) {
        spec.sfen = m_pinnedSfen;
        spec.ply = m_pinnedPly;
        spec.prevMove = m_pinnedPrevMove;
        spec.label = m_pinnedLabel;
        spec.kifuNodeId = m_pinnedKifuNodeId;
        return spec;
    }

    const JosekiTreeWindow::FilterSettings fs = m_window->filterSettings();
    const KifuBranchTree *tree = m_deps.navState->tree();
    KifuBranchNode *current = m_deps.navState->currentNode();
    if (current && current->isTerminal()) current = current->parent();

    if (fs.rootMode == JosekiTreeWindow::RootMode::StartPosition) {
        KifuBranchNode *root = tree ? tree->root() : nullptr;
        spec.sfen = (root && !root->sfen().isEmpty()) ? root->sfen() : SfenUtils::hirateSfen();
        spec.ply = root ? root->ply() : 0;
        spec.label = tr("開始局面");
        spec.kifuNodeId = root ? root->nodeId() : -1;
        const QList<KifuBranchNode *> path = m_deps.navState->selectedPath();
        for (qsizetype i = 1; i < path.size(); ++i) {
            if (path.at(i)->isActualMove()) spec.kifuHighlightMoves.append(path.at(i)->move().move.toString());
        }
        return spec;
    }

    // 現在局面に追従
    if (current && !current->sfen().isEmpty()) {
        spec.sfen = current->sfen();
        spec.ply = current->ply();
        spec.kifuNodeId = current->nodeId();
        if (current->isActualMove()) {
            spec.prevMove = current->move().move;
            // 手数（「5手目」）はツリー上端の見出し行に出るため、起点ノード内は指し手表記に統一する
            spec.label = KifuPresentation::nodeLabel(*current);
        } else {
            spec.label = tr("開始局面");
        }
        const QList<KifuBranchNode *> path = m_deps.navState->selectedPath();
        bool afterCurrent = false;
        for (const KifuBranchNode *n : path) {
            if (afterCurrent && n->isActualMove()) spec.kifuHighlightMoves.append(n->move().move.toString());
            if (n == current) afterCurrent = true;
        }
    } else {
        spec.sfen = SfenUtils::hirateSfen();
        spec.ply = 0;
        spec.label = tr("開始局面");
    }
    return spec;
}

void JosekiTreeWindowController::updateBreadcrumbs()
{
    if (!m_window) return;
    if (m_pinned || m_window->filterSettings().rootMode == JosekiTreeWindow::RootMode::StartPosition) {
        m_window->setBreadcrumbs({});
        return;
    }
    KifuBranchNode *cur = m_deps.navState->currentNode();
    if (cur && cur->isTerminal()) cur = cur->parent();
    if (!cur || cur->ply() <= 0) {
        m_window->setBreadcrumbs({});
        return;
    }
    QList<JosekiTreeWindow::BreadcrumbItem> items;
    for (const KifuBranchNode *n = cur; n; n = n->parent()) {
        const QString text = n->isActualMove() ? KifuPresentation::nodeLabel(*n) : tr("開始");
        items.append(JosekiTreeWindow::BreadcrumbItem{n->ply(), text});
    }
    std::reverse(items.begin(), items.end());
    m_window->setBreadcrumbs(items);
}

void JosekiTreeWindowController::showEmptyState(const QString &message, const QString &status)
{
    m_runner.cancel();
    m_snapshot = {};
    m_window->setBreadcrumbs({});
    m_window->setSnapshot(m_snapshot, QString(), status, message);
    m_window->setSelectionDetail(QString(), tr("局面プレビュー"), false, tr("この局面へ移動"));
    if (m_previewBoard) m_previewBoard->clearPosition();
}

void JosekiTreeWindowController::syncAutoDepthForBook()
{
    if (!m_window || !m_deps.book) return;
    const bool readOnly = m_deps.book->isReadOnly();
    const QString sourceKey = m_deps.book->filePath() + (readOnly ? QStringLiteral("|ro") : QStringLiteral("|rw"));
    if (sourceKey == m_lastBookSourceKey) return;
    m_lastBookSourceKey = sourceKey;

    if (readOnly) {
        // 巨大定跡のオンザフライ参照では初回展開を浅め（4手）に抑え、保存済みの既定深さは上書きしない
        if (m_window->filterSettings().maxDepth > JosekiTree::Options::kDefaultOnTheFlyMaxDepth) {
            m_window->setMaxDepth(JosekiTree::Options::kDefaultOnTheFlyMaxDepth, true);
        }
    } else if (m_window->isDepthTemporarilyOverridden()) {
        // 通常のメモリ読込定跡へ戻したときは利用者の保存済み深さへ復帰する
        m_window->setMaxDepth(JosekiSettings::josekiTreeMaxDepth(), false);
    }
}

void JosekiTreeWindowController::startBuild()
{
    if (!m_window) return;
    if (!allowsAdvice()) {
        showEmptyState(tr("対局中は定跡ツリーを表示できません。"), tr("表示制限中"));
        return;
    }
    if (!isDisplayEnabled()) {
        showEmptyState(tr("定跡ウィンドウで表示が停止されています。"), tr("定跡表示停止中"));
        return;
    }
    if (m_deps.book->isBusy()) {
        m_window->setBuilding(true);
        return;
    }
    if (m_deps.book->isEmpty()) {
        m_lastBookSourceKey.clear();
        showEmptyState(tr("定跡ファイルが開かれていません。\n定跡ウィンドウから定跡ファイル(.db / .ybb / .sbk / .bin)を開いてください。"),
                       tr("定跡未読込"));
        return;
    }

    syncAutoDepthForBook();

    const RootSpec root = resolveRootSpec();
    const QString anchorKey = SfenUtils::normalizeSfenKey(root.sfen) + QLatin1Char('#') + QString::number(root.ply);
    if (anchorKey != m_expansionAnchorKey) {
        m_expansionAnchorKey = anchorKey;
        m_extraDepthByPath.clear();
        m_showAllMovesPaths.clear();
        m_expandTranspositionPaths.clear();
        m_window->treeView()->clearCollapsedState();
    }

    updateBreadcrumbs();
    m_pendingRoot = root;

    const JosekiTreeWindow::FilterSettings fs = m_window->filterSettings();
    const JosekiBookView snapshotBook = m_deps.book->snapshot();
    JosekiTree::Options options;
    options.rootSfen = root.sfen;
    options.rootPly = root.ply;
    options.rootPreviousMove = root.prevMove;
    options.maxDepth = fs.maxDepth;
    options.maxMovesPerPosition = fs.maxMovesPerPosition;
    options.minRatioPercent = fs.minRatioPercent;
    options.minFrequency = fs.minFrequency;
    options.maxNodes = fs.maxNodes;
    options.sortOrder = fs.sortOrder;
    // オンザフライ時は深さ上限葉での追加ディスク I/O を避け、クリック展開時に初めて参照する
    options.checkLeafContinuation = !snapshotBook.isReadOnly();
    options.extraDepthByPath = m_extraDepthByPath;
    options.showAllMovesPaths = m_showAllMovesPaths;
    options.expandTranspositionPaths = m_expandTranspositionPaths;
    options.kifuHighlightMoves = root.kifuHighlightMoves;
    options.notationOptions = KifuPresentation::options();

    m_window->setBuilding(true);
    m_runner.start(
        [snapshotBook, options](const CancelFlag &cancel) { return JosekiTree::build(snapshotBook, options, cancel); },
        []() { return JosekiTree::Snapshot{}; });
}

void JosekiTreeWindowController::onBuildFinished()
{
    std::optional<JosekiTree::Snapshot> result = m_runner.takeResult();
    if (!result || result->canceled || !m_window) return;

    m_snapshot = std::move(*result);
    m_activeRoot = m_pendingRoot;
    const QString status = buildStatusText(m_snapshot);
    const QString emptyMsg = m_snapshot.moveNodeCount() == 0
        ? tr("この局面（および現在の絞り込み条件）に該当する定跡手がありません。")
        : QString();
    m_window->setSnapshot(m_snapshot, m_activeRoot.label, status, emptyMsg);
}

QString JosekiTreeWindowController::buildStatusText(const JosekiTree::Snapshot &snapshot) const
{
    QStringList parts;
    const QString filePath = m_deps.book->filePath();
    if (!filePath.isEmpty()) parts.append(QFileInfo(filePath).fileName());
    if (snapshot.bookReadOnly) parts.append(tr("読取専用（オンザフライ）"));
    parts.append(tr("表示手数: %1ノード").arg(snapshot.moveNodeCount()));
    if (snapshot.transpositionCount > 0) parts.append(tr("合流: %1").arg(snapshot.transpositionCount));
    if (snapshot.truncated) parts.append(tr("上限到達のため一部省略"));
    parts.append(tr("%1 ms").arg(snapshot.elapsedMs));
    return parts.join(QStringLiteral("  |  "));
}

// ============================================================
// ノード選択・ミニ盤面プレビュー・棋譜連動
// ============================================================

void JosekiTreeWindowController::onNodeSelected(int nodeId)
{
    updateSelectionPresentation(nodeId);
}

void JosekiTreeWindowController::updateSelectionPresentation(int nodeId)
{
    if (!m_window) return;
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) {
        m_window->setSelectionDetail(QString(), tr("局面プレビュー"), false, tr("この局面へ移動"));
        return;
    }

    QString buttonText;
    const bool canAct = canActivateNode(node, &buttonText);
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
                                                           : m_activeRoot.prevMove;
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
    updatePreviewBoard(m_snapshot.nodeAt(m_window->treeView()->selectedNodeId()));
}

KifuBranchNode *JosekiTreeWindowController::resolveAnchorKifuNode() const
{
    if (m_activeRoot.kifuNodeId < 0 || !m_deps.navState->tree()) return nullptr;
    KifuBranchNode *node = m_deps.navState->tree()->nodeAt(m_activeRoot.kifuNodeId);
    if (!node) return nullptr;
    if (SfenUtils::normalizeSfenKey(node->sfen()) != SfenUtils::normalizeSfenKey(m_activeRoot.sfen)) return nullptr;
    return node;
}

bool JosekiTreeWindowController::canActivateNode(const JosekiTree::Node *node, QString *buttonText) const
{
    if (!node) return false;
    KifuBranchNode *anchor = resolveAnchorKifuNode();
    if (!anchor) {
        if (buttonText) *buttonText = tr("この局面へ移動");
        return false;
    }

    if (m_deps.branchEdit->canEdit()) {
        if (buttonText) *buttonText = tr("この局面へ移動");
        return true;
    }

    // 対局中の自分の手番: 現局面の直下（1手先）なら着手可能
    const bool humanTurn = m_deps.operationPolicy && m_deps.operationPolicy->isHumanTurnNow();
    if (humanTurn && node->parentId == 0 && anchor == m_deps.navState->currentNode()) {
        if (buttonText) *buttonText = tr("この手を指す");
        return true;
    }
    if (buttonText) *buttonText = tr("この局面へ移動");
    return false;
}

void JosekiTreeWindowController::onNodeActivated(int nodeId)
{
    activateNode(nodeId);
}

void JosekiTreeWindowController::onActivateSelectedRequested()
{
    if (!m_window) return;
    activateNode(m_window->treeView()->selectedNodeId());
}

void JosekiTreeWindowController::activateNode(int nodeId)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) return;

    KifuBranchNode *anchor = resolveAnchorKifuNode();
    if (!anchor) {
        NotificationPresenter::information(
            m_deps.parentWidget, tr("定跡ツリー"),
            tr("固定中の起点局面が現在の棋譜に無いため、この局面へ移動できません。"));
        return;
    }

    // 対局中の自分の手番で1手先を選んだ場合は、定跡ウィンドウと同じく着手する
    if (!m_deps.branchEdit->canEdit()) {
        const bool humanTurn = m_deps.operationPolicy && m_deps.operationPolicy->isHumanTurnNow();
        if (humanTurn && node->parentId == 0 && anchor == m_deps.navState->currentNode()) {
            const std::optional<UsiMove> move = UsiMove::parse(node->bookMove.move);
            if (!move || !m_deps.boardMoves->playUsiMove(*move)) {
                NotificationPresenter::warning(m_deps.parentWidget, tr("着手エラー"),
                                               tr("定跡手「%1」を指すことができませんでした。").arg(node->label));
            }
            return;
        }
        NotificationPresenter::information(
            m_deps.parentWidget, tr("定跡ツリー"),
            tr("対局中・棋譜解析中・局面編集中は局面移動できません（対局中の自分の手番では1手先の定跡手を指せます）。"));
        return;
    }

    if (!m_deps.navController->confirmLeave()) return;
    if (nodeId == 0) {
        m_deps.navController->goToNode(anchor);
        return;
    }

    const QStringList usiMoves = m_snapshot.usiMovesTo(nodeId);
    KifuBranchNode *existing = followUsiMoves(anchor, usiMoves);
    if (existing) {
        m_deps.navController->goToNode(existing);
        return;
    }

    const QList<KifuBranchTree::SubtreeEntry> entries = m_snapshot.toSubtreeEntries(nodeId, false);
    if (entries.isEmpty()) return;
    m_deps.branchEdit->addVariationSubtree(anchor, entries);
    if (KifuBranchNode *dest = followUsiMoves(anchor, usiMoves)) {
        m_deps.navController->goToNode(dest);
    }
}

void JosekiTreeWindowController::applyToKifu(int nodeId, bool includeDescendants)
{
    if (!m_deps.branchEdit->canEdit()) {
        NotificationPresenter::information(m_deps.parentWidget, tr("棋譜に展開"),
                                           tr("対局中・棋譜解析中・局面編集中は棋譜に展開できません。"));
        return;
    }
    KifuBranchNode *anchor = resolveAnchorKifuNode();
    if (!anchor) {
        NotificationPresenter::information(m_deps.parentWidget, tr("棋譜に展開"),
                                           tr("固定中の起点局面が現在の棋譜に無いため、棋譜に展開できません。"));
        return;
    }
    const QList<KifuBranchTree::SubtreeEntry> entries = m_snapshot.toSubtreeEntries(nodeId, includeDescendants);
    const int added = m_deps.branchEdit->addVariationSubtree(anchor, entries);
    const QString msg = (added > 0)
        ? tr("棋譜に %1 手を足しました。").arg(added)
        : tr("足せる定跡手がありませんでした（棋譜にすでにある手は足しません）。");
    NotificationPresenter::information(m_deps.parentWidget, tr("定跡ツリーを棋譜に展開"), msg);
}

void JosekiTreeWindowController::pinNodeAsRoot(int nodeId)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) return;
    m_pinned = true;
    m_pinnedSfen = node->afterSfen;
    m_pinnedPly = node->ply;
    m_pinnedPrevMove = (node->id > 0) ? UsiMove::parse(node->bookMove.move) : m_activeRoot.prevMove;
    m_pinnedLabel = (node->id == 0) ? m_activeRoot.label : node->label;
    KifuBranchNode *anchor = resolveAnchorKifuNode();
    KifuBranchNode *matched = anchor ? followUsiMoves(anchor, m_snapshot.usiMovesTo(nodeId)) : nullptr;
    m_pinnedKifuNodeId = matched ? matched->nodeId() : -1;
    const QString desc = (node->ply > 0)
        ? tr("%1手目 %2").arg(node->ply).arg(m_pinnedLabel)
        : m_pinnedLabel;
    m_window->setPinned(true, desc);
    scheduleRebuild(true);
}

// ============================================================
// オンデマンド展開・右クリックメニュー・定跡編集
// ============================================================

void JosekiTreeWindowController::onExpandBranchRequested(int nodeId)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) return;
    const int currentLimit = qMax(m_window->filterSettings().maxDepth,
                                  m_extraDepthByPath.value(node->pathKey, node->depth));
    const int nextLimit = qMin(JosekiTree::Options::kMaxDepth,
                               qMax(currentLimit, node->depth) + JosekiTree::Options::kExpandStepPlies);
    m_extraDepthByPath.insert(node->pathKey, nextLimit);
    scheduleRebuild(true);
}

void JosekiTreeWindowController::onShowAllMovesRequested(int parentNodeId)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(parentNodeId);
    if (!node) return;
    m_showAllMovesPaths.insert(node->pathKey);
    scheduleRebuild(true);
}

void JosekiTreeWindowController::onNodeContextMenuAboutToShow(int nodeId, QMenu *menu)
{
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node || !menu) return;
    m_contextNodeId = nodeId;

    const auto addItem = [menu](const QString &text, ContextAction act, bool enabled = true) {
        QAction *a = menu->addAction(text);
        a->setData(static_cast<int>(act));
        a->setEnabled(enabled);
        return a;
    };

    QString activateLabel;
    const bool canAct = canActivateNode(node, &activateLabel);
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
    const bool canApplyKifu = m_deps.branchEdit->canEdit() && resolveAnchorKifuNode() != nullptr;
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
    const JosekiTree::Node *node = m_snapshot.nodeAt(m_contextNodeId);
    if (!node) return;

    switch (static_cast<ContextAction>(code)) {
    case ContextAction::Activate:
        activateNode(node->id);
        break;
    case ContextAction::ExpandMore:
        onExpandBranchRequested(node->id);
        break;
    case ContextAction::ShowAllMoves:
        onShowAllMovesRequested(node->id);
        break;
    case ContextAction::ExpandTransposition:
        m_expandTranspositionPaths.insert(node->pathKey);
        scheduleRebuild(true);
        break;
    case ContextAction::JumpToTransposition:
        if (node->transpositionTargetId >= 0) m_window->treeView()->jumpToNode(node->transpositionTargetId);
        break;
    case ContextAction::PinThisPosition:
        pinNodeAsRoot(node->id);
        break;
    case ContextAction::ApplyLineToKifu:
        applyToKifu(node->id, false);
        break;
    case ContextAction::ApplySubtreeToKifu:
        applyToKifu(node->id, true);
        break;
    case ContextAction::CopySfen:
        QApplication::clipboard()->setText(node->afterSfen);
        break;
    case ContextAction::CopyMoves: {
        const QList<int> path = m_snapshot.pathNodeIds(node->id);
        QStringList labels;
        for (qsizetype i = 1; i < path.size(); ++i) labels.append(m_snapshot.nodes.at(path.at(i)).label);
        QApplication::clipboard()->setText(labels.join(QLatin1Char(' ')));
        break;
    }
    case ContextAction::AddBookMove:
        editAddBookMove(node->afterSfen);
        break;
    case ContextAction::EditBookMove:
        if (node->id > 0) editModifyBookMove(node->beforeSfen, node->bookMove);
        break;
    case ContextAction::DeleteBookMove:
        if (node->id > 0) editDeleteBookMove(node->beforeSfen, node->bookMove.move);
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

void JosekiTreeWindowController::editAddBookMove(const QString &targetSfen)
{
    const QString sfen = targetSfen;
    if (!m_deps.book->canEdit() || sfen.isEmpty()) return;
    JosekiMoveDialog dialog(m_window, false);
    dialog.setCurrentSfen(sfen);
    if (dialog.exec() != QDialog::Accepted || !m_deps.book->canEdit()) return;
    const JosekiMove added = dialog.entry();
    if (m_deps.book->hasMove(sfen, added.move)
        && !DialogUtils::confirmAction(m_window, tr("確認"),
                                       tr("指し手「%1」は既に登録されています。\n上書きしますか？")
                                           .arg(JosekiTableModel::moveText(added.move, sfen)),
                                       tr("上書きする"))) {
        return;
    }
    m_deps.book->addMove(sfen, added);
}

void JosekiTreeWindowController::editModifyBookMove(const QString &targetSfen, const JosekiMove &targetMove)
{
    const QString sfen = targetSfen;
    const JosekiMove move = targetMove;
    if (!m_deps.book->canEdit() || sfen.isEmpty()) return;
    JosekiMoveDialog dialog(m_window, true);
    dialog.setCurrentSfen(sfen);
    dialog.setEntry(move);
    dialog.setEditMoveDisplay(JosekiTableModel::moveText(move.move, sfen));
    if (dialog.exec() != QDialog::Accepted || !m_deps.book->canEdit()) return;
    m_deps.book->updateMove(sfen, dialog.entry());
}

void JosekiTreeWindowController::editDeleteBookMove(const QString &targetSfen, const QString &targetUsiMove)
{
    const QString sfen = targetSfen;
    const QString usiMove = targetUsiMove;
    if (!m_deps.book->canEdit() || sfen.isEmpty()) return;
    if (!DialogUtils::confirmAction(m_window, tr("削除確認"),
                                    tr("定跡手「%1」を削除しますか？")
                                        .arg(JosekiTableModel::moveText(usiMove, sfen)),
                                    tr("削除する"))
        || !m_deps.book->canEdit()) {
        return;
    }
    m_deps.book->removeMove(sfen, usiMove);
}
