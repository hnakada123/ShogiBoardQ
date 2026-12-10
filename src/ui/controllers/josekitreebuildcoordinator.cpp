/// @file josekitreebuildcoordinator.cpp
/// @brief 定跡ツリーの非同期構築・デバウンス・ピン留め・オンデマンド展開状態の実装

#include "josekitreebuildcoordinator.h"

#include "josekibooksession.h"
#include "josekisettings.h"
#include "kifubranchnode.h"
#include "kifupresentation.h"
#include "sfenutils.h"

#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>

namespace {

constexpr int kDebounceMs = 100;

/// 既存 4 言語翻訳カタログ（.ts）のコンテキスト名を維持する翻訳ヘルパ
QString trTree(const char *source)
{
    return QCoreApplication::translate("JosekiTreeWindowController", source);
}

QString makeBaseAnchorKey(const JosekiTreeRootSpec &root)
{
    return SfenUtils::normalizeSfenKey(root.sfen) + QLatin1Char('#') + QString::number(root.ply)
        + QLatin1Char('#') + QString::number(root.kifuNodeId);
}

QSet<QString> collectVisitedKeys(const JosekiTreeRootSpec &baseRoot, const QList<JosekiTree::LineStep> &trail)
{
    QSet<QString> keys;
    keys.reserve(trail.size() + 1);
    const QString baseKey = SfenUtils::normalizeSfenKey(baseRoot.sfen);
    if (!baseKey.isEmpty()) keys.insert(baseKey);
    for (const JosekiTree::LineStep &step : trail) {
        const QString key = step.positionKey.isEmpty() ? SfenUtils::normalizeSfenKey(step.sfen) : step.positionKey;
        if (!key.isEmpty()) keys.insert(key);
    }
    return keys;
}

QStringList remainingKifuHighlightMoves(const QStringList &baseHighlights, const QList<JosekiTree::LineStep> &trail)
{
    if (trail.isEmpty()) return baseHighlights;
    if (trail.size() > baseHighlights.size()) return {};
    for (qsizetype i = 0; i < trail.size(); ++i) {
        if (!trail.at(i).move || trail.at(i).move->toString() != baseHighlights.at(i)) return {};
    }
    return baseHighlights.mid(trail.size());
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
        const JosekiTreeRootSpec current = m_browseTrail.isEmpty()
            ? resolveBaseRoot()
            : buildEffectiveRoot(m_baseRoot, m_browseTrail);
        m_pinnedRoot = current;
        clearBrowseState();
        emit pinnedStateChanged(true, current.pinDescription());
    } else {
        m_pinnedRoot.reset();
        clearBrowseState();
        emit pinnedStateChanged(false, QString());
    }
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::pinNodeAsRoot(int nodeId)
{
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
    clearBrowseState();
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
    const JosekiTree::Node *node = m_snapshot.nodeAt(parentNodeId);
    if (!node) return;
    m_showAllMovesPaths.insert(node->pathKey);
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::expandTransposition(const QString &pathKey)
{
    m_expandTranspositionPaths.insert(pathKey);
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::setSelectedNodeId(int nodeId)
{
    if (m_selectedNodeId == nodeId) return;
    m_selectedNodeId = nodeId;
    if (m_bookAvailable) emit navigationStateChanged(currentNavigationState());
}

void JosekiTreeBuildCoordinator::navigateFirst()
{
    navigateToOffset(0, false, true);
}

void JosekiTreeBuildCoordinator::navigateStep(int delta)
{
    if (delta == 0) return;
    const int curOffset = static_cast<int>(m_browseTrail.size());
    navigateToOffset(qMax(0, curOffset + delta), false, false);
}

void JosekiTreeBuildCoordinator::navigateLast()
{
    navigateToOffset(0, true, true);
}

void JosekiTreeBuildCoordinator::navigatePrevBranch()
{
    if (!m_bookAvailable || !m_deps.window) return;
    const int curOffset = static_cast<int>(m_browseTrail.size());
    if (curOffset <= 0) return;

    int targetOffset = 0;
    for (int off = curOffset - 1; off >= 1; --off) {
        if (m_browseTrail.at(off - 1).isBranchPoint) {
            targetOffset = off;
            break;
        }
    }
    navigateToOffset(targetOffset, false, false);
}

void JosekiTreeBuildCoordinator::navigateNextBranch()
{
    if (!m_bookAvailable || !m_deps.window) return;
    const int curOffset = static_cast<int>(m_browseTrail.size());
    const QList<JosekiTree::LineStep> branchSteps = stepsFromRootToSelectedNode();
    const bool onCurrentForward = matchesForwardLinePrefix(branchSteps);

    if (onCurrentForward) {
        for (qsizetype j = 0; j < m_forwardLine.size(); ++j) {
            if (m_forwardLine.at(j).isBranchPoint) {
                navigateToOffset(curOffset + 1 + static_cast<int>(j), false, false);
                return;
            }
        }
        if (!m_forwardTruncated) {
            navigateToOffset(curOffset + static_cast<int>(m_forwardLine.size()), false, false);
            return;
        }
        QList<JosekiTree::LineStep> seedTrail = m_browseTrail;
        seedTrail.append(m_forwardLine);
        m_pendingJump = PendingJump{JumpMode::NextBranch, 0, std::move(seedTrail), false};
        m_selectedNodeId = 0;
        scheduleRebuild(true);
        return;
    }

    for (qsizetype j = 0; j < branchSteps.size(); ++j) {
        if (branchSteps.at(j).isBranchPoint) {
            navigateToOffset(curOffset + 1 + static_cast<int>(j), false, false);
            return;
        }
    }
    QList<JosekiTree::LineStep> seedTrail = m_browseTrail;
    seedTrail.append(branchSteps);
    m_pendingJump = PendingJump{JumpMode::NextBranch, 0, std::move(seedTrail), true};
    m_selectedNodeId = 0;
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::navigateToPly(int ply)
{
    const int targetOffset = qMax(0, ply - m_baseRoot.ply);
    navigateToOffset(targetOffset, false, true);
}

JosekiTreeWindow::NavigationState JosekiTreeBuildCoordinator::currentNavigationState() const
{
    JosekiTreeWindow::NavigationState state;
    if (!m_bookAvailable) return state;

    const int curOffset = static_cast<int>(m_browseTrail.size());
    const int forwardCount = static_cast<int>(m_forwardLine.size());
    const QList<JosekiTree::LineStep> branchSteps = stepsFromRootToSelectedNode();
    const bool selectedOnOtherBranch = !branchSteps.isEmpty() && !matchesForwardLinePrefix(branchSteps);

    state.minPly = m_baseRoot.ply;
    state.currentPly = m_baseRoot.ply + curOffset;
    state.maxPly = state.currentPly + forwardCount;
    state.maxPlyTruncated = m_forwardTruncated;
    state.canGoBack = (curOffset > 0);
    state.canGoForward = (forwardCount > 0) || !branchSteps.isEmpty();
    state.enabled = state.canGoBack || state.canGoForward;
    state.inputMaxPly = (selectedOnOtherBranch || m_forwardTruncated)
        ? qMax(state.maxPly, state.currentPly + JosekiTree::Options::kDefaultMainLineMaxSteps)
        : state.maxPly;
    return state;
}

void JosekiTreeBuildCoordinator::onRebuildTimerTimeout()
{
    startBuild();
}

bool JosekiTreeBuildCoordinator::isDisplayEnabled() const
{
    return !m_deps.josekiDisplay || m_deps.josekiDisplay->isChecked();
}

JosekiTreeRootSpec JosekiTreeBuildCoordinator::resolveBaseRoot() const
{
    if (m_pinnedRoot && !m_pinnedRoot->sfen.isEmpty()) return *m_pinnedRoot;
    return m_deps.kifu->resolveCurrentRoot(m_deps.window->filterSettings().rootMode);
}

JosekiTreeRootSpec JosekiTreeBuildCoordinator::buildEffectiveRoot(
    const JosekiTreeRootSpec &baseRoot, const QList<JosekiTree::LineStep> &trail) const
{
    if (trail.isEmpty()) return baseRoot;

    JosekiTreeRootSpec eff = baseRoot;
    const JosekiTree::LineStep &last = trail.constLast();
    eff.sfen = last.sfen;
    eff.ply = last.ply;
    eff.prevMove = last.move;
    eff.label = last.label;
    eff.kifuNodeId = -1;
    eff.anchorKifuNodeId = baseRoot.hasTrailFromAnchor() ? baseRoot.anchorKifuNodeId : baseRoot.kifuNodeId;
    eff.anchorSfen = baseRoot.hasTrailFromAnchor() ? baseRoot.anchorSfen : baseRoot.sfen;
    eff.anchorPrevMove = baseRoot.hasTrailFromAnchor() ? baseRoot.anchorPrevMove : baseRoot.prevMove;
    eff.trailFromAnchor = baseRoot.trailFromAnchor;
    eff.trailFromAnchor.append(trail);
    eff.kifuHighlightMoves = remainingKifuHighlightMoves(baseRoot.kifuHighlightMoves, trail);
    return eff;
}

QList<JosekiTreeWindow::BreadcrumbItem> JosekiTreeBuildCoordinator::buildBreadcrumbs() const
{
    if (!m_deps.window) return {};
    if (m_browseTrail.isEmpty()) {
        return m_deps.kifu->buildBreadcrumbs(isPinned(), m_deps.window->filterSettings().rootMode);
    }

    QList<JosekiTreeWindow::BreadcrumbItem> items;
    items.reserve(m_browseTrail.size() + 1);
    const QString baseLabel = (m_baseRoot.ply == 0)
        ? trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "開始"))
        : m_baseRoot.label;
    items.append(JosekiTreeWindow::BreadcrumbItem{m_baseRoot.ply, baseLabel});
    for (const JosekiTree::LineStep &step : m_browseTrail) {
        items.append(JosekiTreeWindow::BreadcrumbItem{step.ply, step.label});
    }
    return items;
}

QList<JosekiTree::LineStep> JosekiTreeBuildCoordinator::stepsFromRootToSelectedNode() const
{
    if (m_selectedNodeId <= 0 || m_snapshot.isEmpty()) return {};
    const QList<int> pathIds = m_snapshot.pathNodeIds(m_selectedNodeId);
    if (pathIds.size() <= 1) return {};

    QList<JosekiTree::LineStep> steps;
    steps.reserve(pathIds.size() - 1);
    for (qsizetype i = 1; i < pathIds.size(); ++i) {
        const JosekiTree::Node &node = m_snapshot.nodes.at(pathIds.at(i));
        const std::optional<UsiMove> move = UsiMove::parse(node.bookMove.move);
        if (!move) return {};
        JosekiTree::LineStep step;
        step.sfen = node.afterSfen;
        step.positionKey = node.positionKey;
        step.ply = node.ply;
        step.move = move;
        step.label = node.label;
        step.comment = node.bookMove.comment;
        step.isBranchPoint = !node.reachedDepthLimit
            && (static_cast<int>(node.children.size()) + node.omittedChildCount >= 2);
        steps.append(std::move(step));
    }
    return steps;
}

bool JosekiTreeBuildCoordinator::matchesForwardLinePrefix(const QList<JosekiTree::LineStep> &steps) const
{
    if (steps.isEmpty()) return true;
    if (steps.size() > m_forwardLine.size()) return false;
    for (qsizetype i = 0; i < steps.size(); ++i) {
        if (!steps.at(i).move || !m_forwardLine.at(i).move || *steps.at(i).move != *m_forwardLine.at(i).move) {
            return false;
        }
    }
    return true;
}

void JosekiTreeBuildCoordinator::navigateToOffset(int targetOffset, bool toEnd, bool immediate)
{
    if (!m_bookAvailable || !m_deps.window) return;

    const int curOffset = static_cast<int>(m_browseTrail.size());

    // 戻る操作: 現在の探索履歴を巻き戻し、戻した手順はそのまま前方本線の先頭へ残す
    if (!toEnd && targetOffset <= curOffset) {
        const int clamped = qMax(0, targetOffset);
        if (clamped == curOffset) return;
        QList<JosekiTree::LineStep> returned = m_browseTrail.mid(clamped);
        m_browseTrail.resize(clamped);
        returned.append(m_forwardLine);
        m_forwardLine = std::move(returned);
        m_pendingJump = {};
        m_selectedNodeId = 0;
        m_runner.cancel();
        emit navigationStateChanged(currentNavigationState());
        emit breadcrumbsReady(buildBreadcrumbs());
        scheduleRebuild(immediate);
        return;
    }

    // 進む操作: 選択中のノードを通るラインに沿って進む
    const QList<JosekiTree::LineStep> branchSteps = stepsFromRootToSelectedNode();
    const bool onCurrentForward = matchesForwardLinePrefix(branchSteps);
    const int maxKnownOffset = curOffset + static_cast<int>(m_forwardLine.size());

    if (onCurrentForward && (!m_forwardTruncated || (!toEnd && targetOffset <= maxKnownOffset))) {
        const int destOffset = toEnd ? maxKnownOffset : qMin(targetOffset, maxKnownOffset);
        const int advance = destOffset - curOffset;
        if (advance <= 0) return;
        m_browseTrail.reserve(m_browseTrail.size() + advance);
        for (int i = 0; i < advance; ++i) m_browseTrail.append(m_forwardLine.at(i));
        m_forwardLine.remove(0, advance);
        m_pendingJump = {};
        m_selectedNodeId = 0;
        m_runner.cancel();
        emit navigationStateChanged(currentNavigationState());
        emit breadcrumbsReady(buildBreadcrumbs());
        scheduleRebuild(immediate);
        return;
    }

    if (!onCurrentForward && !toEnd && targetOffset <= curOffset + static_cast<int>(branchSteps.size())) {
        const int advance = targetOffset - curOffset;
        if (advance <= 0) return;
        m_browseTrail.reserve(m_browseTrail.size() + advance);
        for (int i = 0; i < advance; ++i) m_browseTrail.append(branchSteps.at(i));
        m_forwardLine = branchSteps.mid(advance);
        m_forwardTruncated = false;
        m_pendingJump = {};
        m_selectedNodeId = 0;
        m_runner.cancel();
        emit navigationStateChanged(currentNavigationState());
        emit breadcrumbsReady(buildBreadcrumbs());
        scheduleRebuild(immediate);
        return;
    }

    // 別分岐の先、または 300 手打ち切りより先へ進む場合はワーカースレッドで本線を延長してからツリー構築する
    QList<JosekiTree::LineStep> seedTrail = m_browseTrail;
    if (onCurrentForward) seedTrail.append(m_forwardLine);
    else seedTrail.append(branchSteps);
    m_pendingJump = PendingJump{toEnd ? JumpMode::ToEnd : JumpMode::ToOffset, targetOffset, std::move(seedTrail), false};
    m_selectedNodeId = 0;
    scheduleRebuild(true);
}

void JosekiTreeBuildCoordinator::clearBrowseState()
{
    m_browseTrail.clear();
    m_forwardLine.clear();
    m_forwardTruncated = false;
    m_selectedNodeId = 0;
    m_pendingJump = {};
}

void JosekiTreeBuildCoordinator::syncAutoDepthForBook()
{
    if (!m_deps.window || !m_deps.book) return;
    const bool readOnly = m_deps.book->isReadOnly();
    const QString sourceKey = m_deps.book->filePath() + (readOnly ? QStringLiteral("|ro") : QStringLiteral("|rw"));
    if (sourceKey == m_lastBookSourceKey) return;
    m_lastBookSourceKey = sourceKey;
    clearBrowseState();

    if (readOnly) {
        // 巨大定跡のオンザフライ参照では初回展開を浅め（4手）に抑え、保存済みの既定深さは上書きしない
        if (m_deps.window->filterSettings().maxDepth > JosekiTree::Options::kDefaultOnTheFlyMaxDepth) {
            emit maxDepthAdjustmentRequested(JosekiTree::Options::kDefaultOnTheFlyMaxDepth, true);
        }
    } else if (m_deps.window->isDepthTemporarilyOverridden()) {
        // 通常のメモリ読込定跡へ戻したときは利用者の保存済み深さへ復帰する
        emit maxDepthAdjustmentRequested(JosekiSettings::josekiTreeMaxDepth(), false);
    }
}

void JosekiTreeBuildCoordinator::enterEmptyState(const QString &message, const QString &status)
{
    m_runner.cancel();
    m_bookAvailable = false;
    clearBrowseState();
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
    options.mainLineVisitedKeys = collectVisitedKeys(m_baseRoot, m_browseTrail);
    return options;
}

JosekiTreeBuildCoordinator::BuildTaskResult JosekiTreeBuildCoordinator::executeBuildTask(
    const JosekiBookView &book,
    JosekiTree::Options options,
    const PendingJump &pendingJump,
    const JosekiTreeRootSpec &baseRoot,
    const CancelFlag &cancel)
{
    BuildTaskResult out;
    if (pendingJump.isActive()) {
        QList<JosekiTree::LineStep> trail = pendingJump.seedTrail;
        const int seedOffset = static_cast<int>(trail.size());
        const bool wantExactOffset = (pendingJump.mode == JumpMode::ToOffset);
        const int stepsNeeded = wantExactOffset
            ? qMax(0, pendingJump.targetOffset - seedOffset)
            : JosekiTree::Options::kDefaultMainLineMaxSteps;
        if (stepsNeeded > 0) {
            JosekiTree::MainLineOptions lineOpt;
            lineOpt.startSfen = trail.isEmpty() ? baseRoot.sfen : trail.constLast().sfen;
            lineOpt.startPly = trail.isEmpty() ? baseRoot.ply : trail.constLast().ply;
            lineOpt.previousMove = trail.isEmpty() ? baseRoot.prevMove : trail.constLast().move;
            lineOpt.maxSteps = stepsNeeded;
            lineOpt.minRatioPercent = options.minRatioPercent;
            lineOpt.minFrequency = options.minFrequency;
            lineOpt.sortOrder = options.sortOrder;
            lineOpt.visitedPositionKeys = collectVisitedKeys(baseRoot, trail);
            lineOpt.notationOptions = options.notationOptions;
            JosekiTree::MainLineResult traced = JosekiTree::traceMainLine(book, lineOpt, cancel);
            if (traced.canceled) {
                out.canceled = true;
                return out;
            }
            if (!trail.isEmpty()) trail.last().isBranchPoint = traced.startIsBranchPoint;

            if (pendingJump.mode == JumpMode::NextBranch) {
                if (!pendingJump.checkSeedEndAsBranch || !traced.startIsBranchPoint) {
                    qsizetype takeCount = traced.steps.size();
                    for (qsizetype i = 0; i < traced.steps.size(); ++i) {
                        if (traced.steps.at(i).isBranchPoint) {
                            takeCount = i + 1;
                            break;
                        }
                    }
                    trail.reserve(trail.size() + takeCount);
                    for (qsizetype i = 0; i < takeCount; ++i) trail.append(traced.steps.at(i));
                }
            } else {
                trail.append(std::move(traced.steps));
            }
        }
        if (wantExactOffset && trail.size() > pendingJump.targetOffset) {
            trail.resize(pendingJump.targetOffset);
        }

        options.rootSfen = trail.isEmpty() ? baseRoot.sfen : trail.constLast().sfen;
        options.rootPly = trail.isEmpty() ? baseRoot.ply : trail.constLast().ply;
        options.rootPreviousMove = trail.isEmpty() ? baseRoot.prevMove : trail.constLast().move;
        options.kifuHighlightMoves = remainingKifuHighlightMoves(baseRoot.kifuHighlightMoves, trail);
        options.mainLineVisitedKeys = collectVisitedKeys(baseRoot, trail);
        out.resolvedTrail = std::move(trail);
        out.jumpApplied = true;
    }

    out.snapshot = JosekiTree::build(book, options, cancel);
    out.canceled = out.snapshot.canceled;
    return out;
}

void JosekiTreeBuildCoordinator::startBuild()
{
    if (!m_deps.window) return;
    if (!m_deps.kifu->allowsAdvice()) {
        enterEmptyState(
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "対局中は定跡ツリーを表示できません。")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "表示制限中")));
        return;
    }
    if (!isDisplayEnabled()) {
        enterEmptyState(
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡ウィンドウで表示が停止されています。")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡表示停止中")));
        return;
    }
    if (m_deps.book->isBusy()) {
        m_runner.cancel();
        emit buildingChanged(true);
        return;
    }
    if (m_deps.book->isEmpty()) {
        m_lastBookSourceKey.clear();
        enterEmptyState(
            trTree(QT_TRANSLATE_NOOP(
                "JosekiTreeWindowController",
                "定跡ファイルが開かれていません。\n定跡ウィンドウから定跡ファイル(.db / .ybb / .sbk / .bin)を開いてください。")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡未読込")));
        return;
    }

    syncAutoDepthForBook();
    m_bookAvailable = true;

    const JosekiTreeRootSpec baseRoot = resolveBaseRoot();
    const QString baseAnchorKey = makeBaseAnchorKey(baseRoot);
    if (baseAnchorKey != m_baseAnchorKey) {
        m_baseAnchorKey = baseAnchorKey;
        clearBrowseState();
    }
    m_baseRoot = baseRoot;

    const PendingJump pendingJump = m_pendingJump;
    m_pendingJump = {};

    const JosekiTreeRootSpec root = buildEffectiveRoot(m_baseRoot, m_browseTrail);
    const QString anchorKey = SfenUtils::normalizeSfenKey(root.sfen) + QLatin1Char('#') + QString::number(root.ply);
    if (!pendingJump.isActive() && anchorKey != m_expansionAnchorKey) {
        m_expansionAnchorKey = anchorKey;
        m_extraDepthByPath.clear();
        m_showAllMovesPaths.clear();
        m_expandTranspositionPaths.clear();
        emit clearCollapsedStateRequested();
        emit resetSelectionKeyRequested();
    }

    emit breadcrumbsReady(buildBreadcrumbs());
    m_pendingRoot = root;

    const JosekiBookView snapshotBook = m_deps.book->snapshot();
    const JosekiTree::Options options = makeBuildOptions(root, snapshotBook.isReadOnly(), pendingJump.isActive());
    const JosekiTreeRootSpec capturedBaseRoot = m_baseRoot;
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

    if (result->jumpApplied) {
        m_browseTrail = std::move(result->resolvedTrail);
        m_activeRoot = buildEffectiveRoot(m_baseRoot, m_browseTrail);
        m_expansionAnchorKey = SfenUtils::normalizeSfenKey(m_activeRoot.sfen) + QLatin1Char('#')
            + QString::number(m_activeRoot.ply);
        m_extraDepthByPath.clear();
        m_showAllMovesPaths.clear();
        m_expandTranspositionPaths.clear();
        m_selectedNodeId = 0;
        emit clearCollapsedStateRequested();
        emit resetSelectionKeyRequested();
    } else {
        m_activeRoot = m_pendingRoot;
    }

    m_snapshot = std::move(result->snapshot);
    m_forwardLine = m_snapshot.forwardMainLine;
    m_forwardTruncated = m_snapshot.forwardMainLineTruncated;
    if (!m_browseTrail.isEmpty()) m_browseTrail.last().isBranchPoint = m_snapshot.rootIsBranchPoint;

    emit navigationStateChanged(currentNavigationState());
    emit breadcrumbsReady(buildBreadcrumbs());

    const QString status = buildStatusText(m_snapshot);
    const QString emptyMsg = m_snapshot.moveNodeCount() == 0
        ? trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController",
                                   "この局面（および現在の絞り込み条件）に該当する定跡手がありません。"))
        : QString();
    emit snapshotReady(m_snapshot, m_activeRoot.label, status, emptyMsg);
}

QString JosekiTreeBuildCoordinator::buildStatusText(const JosekiTree::Snapshot &snapshot) const
{
    QStringList parts;
    const QString filePath = m_deps.book->filePath();
    if (!filePath.isEmpty()) parts.append(QFileInfo(filePath).fileName());
    if (snapshot.bookReadOnly) {
        parts.append(trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "読取専用（オンザフライ）")));
    }
    parts.append(trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "表示手数: %1ノード"))
                     .arg(snapshot.moveNodeCount()));
    if (snapshot.transpositionCount > 0) {
        parts.append(trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "合流: %1"))
                         .arg(snapshot.transpositionCount));
    }
    if (snapshot.truncated) {
        parts.append(trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "上限到達のため一部省略")));
    }
    parts.append(trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "%1 ms")).arg(snapshot.elapsedMs));
    return parts.join(QStringLiteral("  |  "));
}
