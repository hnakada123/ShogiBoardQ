/// @file josekitreebuildcoordinator.cpp
/// @brief 定跡ツリーの非同期構築・デバウンス・ピン留め・オンデマンド展開状態の実装

#include "josekitreebuildcoordinator.h"

#include "josekibooksession.h"
#include "josekitreetextformatter.h"
#include "kifubranchnode.h"
#include "kifupresentation.h"
#include "sfenutils.h"

#include <QAction>

#include <utility>

namespace {

constexpr int kDebounceMs = 100;

QString makeExpansionAnchorKey(const JosekiTreeRootSpec &root)
{
    return SfenUtils::normalizeSfenKey(root.sfen) + QLatin1Char('#') + QString::number(root.ply);
}

} // namespace

JosekiTreeBuildCoordinator::JosekiTreeBuildCoordinator(const Deps &deps, QObject *parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.book && m_deps.kifu && m_deps.window);
    m_debounceTimer.setSingleShot(true);
    m_debounceTimer.setInterval(kDebounceMs);
    connect(&m_debounceTimer, &QTimer::timeout, this, &JosekiTreeBuildCoordinator::onRebuildTimerTimeout);
    m_runner.connectFinished(this, &JosekiTreeBuildCoordinator::onBuildFinished);
}

JosekiTreeBuildCoordinator::~JosekiTreeBuildCoordinator()
{
    cancel();
}

void JosekiTreeBuildCoordinator::scheduleDeferredRebuild()
{
    if (!isActive()) return;
    scheduleRebuild(false);
}

void JosekiTreeBuildCoordinator::scheduleRebuild(bool immediate)
{
    if (immediate) {
        m_debounceTimer.stop();
        startBuild();
    } else {
        m_debounceTimer.start();
    }
}

void JosekiTreeBuildCoordinator::cancel()
{
    m_debounceTimer.stop();
    m_runner.cancel();
}

void JosekiTreeBuildCoordinator::setPinned(bool pinned)
{
    if (pinned) {
        const JosekiTreeRootSpec current = m_browseState.isBrowsing()
            ? m_browseState.effectiveRoot()
            : resolveBaseRoot();
        m_pinnedRoot = current;
        m_browseState.clear();
        emit pinnedStateChanged(true, current.pinDescription());
    } else {
        m_pinnedRoot.reset();
        m_browseState.clear();
        emit pinnedStateChanged(false, QString());
    }
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::pinNodeAsRoot(int nodeId)
{
    if (!isActive()) return;
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node) return;

    JosekiTreeRootSpec pinned;
    pinned.sfen = node->afterSfen;
    pinned.ply = node->ply;
    pinned.prevMove = (node->id > 0) ? UsiMove::parse(node->bookMove.move) : m_activeRoot.prevMove;
    pinned.label = (node->id == 0) ? m_activeRoot.label : node->label;

    QList<JosekiTree::LineStep> combinedTrail = m_activeRoot.trailFromAnchor;
    const QList<int> pathIds = m_snapshot.pathNodeIds(nodeId);
    for (qsizetype i = 1; i < pathIds.size(); ++i) {
        const JosekiTree::Node &stepNode = m_snapshot.nodes.at(pathIds.at(i));
        JosekiTree::LineStep step;
        step.sfen = stepNode.afterSfen;
        step.positionKey = stepNode.positionKey;
        step.ply = stepNode.ply;
        step.move = UsiMove::parse(stepNode.bookMove.move);
        step.label = stepNode.label;
        step.comment = stepNode.bookMove.comment;
        combinedTrail.append(std::move(step));
    }

    KifuBranchNode *anchor = m_deps.kifu->resolveAnchorNode(m_activeRoot);
    QStringList allUsiMoves;
    allUsiMoves.reserve(combinedTrail.size());
    bool allValid = true;
    for (const JosekiTree::LineStep &step : std::as_const(combinedTrail)) {
        if (!step.move) {
            allValid = false;
            break;
        }
        allUsiMoves.append(step.move->toString());
    }
    KifuBranchNode *matched = (anchor && allValid) ? JosekiTreeKifuBridge::followUsiMoves(anchor, allUsiMoves) : nullptr;
    if (matched) {
        pinned.kifuNodeId = matched->nodeId();
        pinned.anchorKifuNodeId = matched->nodeId();
        pinned.anchorSfen = pinned.sfen;
        pinned.anchorPrevMove = pinned.prevMove;
    } else if (anchor && allValid) {
        pinned.kifuNodeId = -1;
        pinned.anchorKifuNodeId = anchor->nodeId();
        pinned.anchorSfen = anchor->sfen();
        pinned.anchorPrevMove = m_activeRoot.hasTrailFromAnchor() ? m_activeRoot.anchorPrevMove : m_activeRoot.prevMove;
        pinned.trailFromAnchor = std::move(combinedTrail);
    }

    m_pinnedRoot = pinned;
    m_browseState.clear();
    emit pinnedStateChanged(true, pinned.pinDescription());
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::resetExpansions()
{
    m_extraDepthByPath.clear();
    m_showAllMovesPaths.clear();
    m_expandTranspositionPaths.clear();
    emit clearCollapsedStateRequested();
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::expandBranch(int nodeId)
{
    if (!isActive()) return;
    const JosekiTree::Node *node = m_snapshot.nodeAt(nodeId);
    if (!node || !m_deps.window) return;
    const int currentLimit = qMax(m_deps.window->filterSettings().maxDepth,
                                  m_extraDepthByPath.value(node->pathKey, node->depth));
    const int nextLimit = qMin(JosekiTree::Options::kMaxDepth,
                               qMax(currentLimit, node->depth) + JosekiTree::Options::kExpandStepPlies);
    m_extraDepthByPath.insert(node->pathKey, nextLimit);
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::showAllMoves(int parentNodeId)
{
    if (!isActive()) return;
    const JosekiTree::Node *node = m_snapshot.nodeAt(parentNodeId);
    if (!node) return;
    m_showAllMovesPaths.insert(node->pathKey);
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::expandTransposition(const QString &pathKey)
{
    if (!isActive()) return;
    m_expandTranspositionPaths.insert(pathKey);
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::setSelectedNodeId(int nodeId)
{
    if (!m_browseState.setSelectedNodeId(nodeId)) return;
    if (m_bookAvailable) emit navigationStateChanged(currentNavigationState());
}

void JosekiTreeBuildCoordinator::navigateFirst()
{
    if (!canNavigate()) return;
    applyNavigationResult(m_browseState.planNavigateFirst());
}

void JosekiTreeBuildCoordinator::navigateStep(int delta)
{
    if (!canNavigate()) return;
    applyNavigationResult(m_browseState.planNavigateStep(m_snapshot, delta));
}

void JosekiTreeBuildCoordinator::navigateLast()
{
    if (!canNavigate()) return;
    applyNavigationResult(m_browseState.planNavigateLast(m_snapshot));
}

void JosekiTreeBuildCoordinator::navigatePrevBranch()
{
    if (!canNavigate()) return;
    applyNavigationResult(m_browseState.planNavigatePrevBranch());
}

void JosekiTreeBuildCoordinator::navigateNextBranch()
{
    if (!canNavigate()) return;
    applyNavigationResult(m_browseState.planNavigateNextBranch(m_snapshot));
}

void JosekiTreeBuildCoordinator::navigateToPly(int ply)
{
    if (!canNavigate()) return;
    applyNavigationResult(m_browseState.planNavigateToPly(m_snapshot, ply));
}

JosekiTreeWindow::NavigationState JosekiTreeBuildCoordinator::currentNavigationState() const
{
    return m_browseState.currentNavigationState(m_snapshot, m_bookAvailable);
}

void JosekiTreeBuildCoordinator::onRebuildTimerTimeout()
{
    startBuild();
}

bool JosekiTreeBuildCoordinator::isDisplayEnabled() const
{
    return !m_deps.josekiDisplay || m_deps.josekiDisplay->isChecked();
}

bool JosekiTreeBuildCoordinator::canNavigate() const
{
    return isActive() && m_bookAvailable && m_deps.window != nullptr;
}

JosekiTreeRootSpec JosekiTreeBuildCoordinator::resolveBaseRoot() const
{
    if (m_pinnedRoot && !m_pinnedRoot->sfen.isEmpty()) return *m_pinnedRoot;
    return m_deps.kifu->resolveCurrentRoot(m_deps.window->filterSettings().rootMode);
}

QList<JosekiTreeWindow::BreadcrumbItem> JosekiTreeBuildCoordinator::buildBreadcrumbs() const
{
    if (!m_deps.window) return {};
    if (!m_browseState.isBrowsing()) {
        return m_deps.kifu->buildBreadcrumbs(isPinned(), m_deps.window->filterSettings().rootMode);
    }
    return m_browseState.buildBreadcrumbs();
}

void JosekiTreeBuildCoordinator::applyNavigationResult(const JosekiTreeBrowseState::NavigationResult &result)
{
    switch (result.action) {
    case JosekiTreeBrowseState::NavigationResult::Action::None:
        return;
    case JosekiTreeBrowseState::NavigationResult::Action::LocalMove:
        m_runner.cancel();
        emit navigationStateChanged(currentNavigationState());
        emit breadcrumbsReady(buildBreadcrumbs(), !isBrowsing());
        scheduleRebuild(result.immediate);
        return;
    case JosekiTreeBrowseState::NavigationResult::Action::PendingJump:
        scheduleRebuild(true);
        return;
    }
}

void JosekiTreeBuildCoordinator::resetExpansionAnchor(const QString &anchorKey)
{
    m_expansionAnchorKey = anchorKey;
    m_extraDepthByPath.clear();
    m_showAllMovesPaths.clear();
    m_expandTranspositionPaths.clear();
    emit clearCollapsedStateRequested();
    emit resetSelectionKeyRequested();
}

void JosekiTreeBuildCoordinator::syncBookSourceChange()
{
    if (!m_deps.book) return;
    const bool readOnly = m_deps.book->isReadOnly();
    const QString sourceKey = m_deps.book->filePath() + (readOnly ? QStringLiteral("|ro") : QStringLiteral("|rw"));
    if (sourceKey == m_lastBookSourceKey) return;
    m_lastBookSourceKey = sourceKey;
    m_browseState.clear();
}

void JosekiTreeBuildCoordinator::enterEmptyState(const QString &message, const QString &status)
{
    m_runner.cancel();
    m_bookAvailable = false;
    m_browseState.clear();
    m_snapshot = {};
    emit navigationStateChanged(JosekiTreeWindow::NavigationState{});
    emit emptyStateReady(message, status);
}

JosekiTree::Options JosekiTreeBuildCoordinator::makeBuildOptions(
    const JosekiTreeRootSpec &root, bool bookReadOnly, bool ignoreExpansions) const
{
    const JosekiTreeWindow::FilterSettings fs = m_deps.window->filterSettings();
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
    options.checkLeafContinuation = !bookReadOnly;
    if (!ignoreExpansions) {
        options.extraDepthByPath = m_extraDepthByPath;
        options.showAllMovesPaths = m_showAllMovesPaths;
        options.expandTranspositionPaths = m_expandTranspositionPaths;
    }
    options.kifuHighlightMoves = root.kifuHighlightMoves;
    options.notationOptions = KifuPresentation::options();
    options.mainLineMaxSteps = JosekiTree::Options::kDefaultMainLineMaxSteps;
    options.mainLineVisitedKeys = m_browseState.visitedKeys();
    return options;
}

JosekiTreeBuildCoordinator::BuildTaskResult JosekiTreeBuildCoordinator::executeBuildTask(
    const JosekiBookView &book,
    JosekiTree::Options options,
    const JosekiTreeBrowseState::PendingJump &pendingJump,
    const JosekiTreeRootSpec &baseRoot,
    const CancelFlag &cancel)
{
    BuildTaskResult out;
    if (pendingJump.isActive()) {
        JosekiTreeBrowseState::JumpResolution resolved =
            JosekiTreeBrowseState::resolvePendingJump(book, options, pendingJump, baseRoot, cancel);
        if (resolved.canceled) {
            out.canceled = true;
            return out;
        }
        out.resolvedTrail = std::move(resolved.resolvedTrail);
        out.jumpApplied = resolved.jumpApplied;
    }

    out.snapshot = JosekiTree::build(book, options, cancel);
    out.canceled = out.snapshot.canceled;
    return out;
}

void JosekiTreeBuildCoordinator::startBuild()
{
    if (!m_deps.window) return;
    if (!m_deps.kifu->allowsAdvice()) {
        const auto empty = JosekiTreeTextFormatter::emptyStateText(JosekiTreeTextFormatter::EmptyReason::P2pRestricted);
        enterEmptyState(empty.message, empty.status);
        return;
    }
    if (!isDisplayEnabled()) {
        const auto empty = JosekiTreeTextFormatter::emptyStateText(JosekiTreeTextFormatter::EmptyReason::DisplayPaused);
        enterEmptyState(empty.message, empty.status);
        return;
    }
    if (m_deps.book->isBusy()) {
        m_runner.cancel();
        emit buildingChanged(true);
        return;
    }
    if (m_deps.book->isEmpty()) {
        m_lastBookSourceKey.clear();
        const auto empty = JosekiTreeTextFormatter::emptyStateText(JosekiTreeTextFormatter::EmptyReason::NoBookLoaded);
        enterEmptyState(empty.message, empty.status);
        return;
    }

    syncBookSourceChange();
    m_bookAvailable = true;

    m_browseState.syncBaseRoot(resolveBaseRoot());
    const JosekiTreeBrowseState::PendingJump pendingJump = m_browseState.takePendingJump();

    const JosekiTreeRootSpec root = m_browseState.effectiveRoot();
    const QString anchorKey = makeExpansionAnchorKey(root);
    if (!pendingJump.isActive() && anchorKey != m_expansionAnchorKey) {
        resetExpansionAnchor(anchorKey);
    }

    emit breadcrumbsReady(buildBreadcrumbs(), !isBrowsing());
    m_pendingRoot = root;

    const JosekiBookView snapshotBook = m_deps.book->snapshot();
    const JosekiTree::Options options = makeBuildOptions(root, snapshotBook.isReadOnly(), pendingJump.isActive());
    const JosekiTreeRootSpec capturedBaseRoot = m_browseState.baseRoot();
    emit buildingChanged(true);
    m_runner.start(
        [snapshotBook, options, pendingJump, capturedBaseRoot](const CancelFlag &cancel) {
            return executeBuildTask(snapshotBook, options, pendingJump, capturedBaseRoot, cancel);
        },
        []() { return BuildTaskResult{}; });
}

void JosekiTreeBuildCoordinator::onBuildFinished()
{
    std::optional<BuildTaskResult> result = m_runner.takeResult();
    if (!result || result->canceled) return;

    m_snapshot = std::move(result->snapshot);
    m_browseState.applyBuildResult(m_snapshot, result->jumpApplied, std::move(result->resolvedTrail));

    if (result->jumpApplied) {
        m_activeRoot = m_browseState.effectiveRoot();
        resetExpansionAnchor(makeExpansionAnchorKey(m_activeRoot));
    } else {
        m_activeRoot = m_pendingRoot;
    }

    emit navigationStateChanged(currentNavigationState());
    emit breadcrumbsReady(buildBreadcrumbs(), !isBrowsing());

    const QString status = JosekiTreeTextFormatter::buildStatusText(m_snapshot, m_deps.book->filePath());
    const QString emptyMsg = (m_snapshot.moveNodeCount() == 0)
        ? JosekiTreeTextFormatter::noMatchingMovesMessage()
        : QString();
    emit snapshotReady(m_snapshot, m_activeRoot.label, status, emptyMsg);
}
