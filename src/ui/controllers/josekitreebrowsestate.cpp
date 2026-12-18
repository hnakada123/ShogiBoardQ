/// @file josekitreebrowsestate.cpp
/// @brief 定跡ツリー内ブラウズ履歴・前方本線・保留ジャンプの状態機械実装

#include "josekitreebrowsestate.h"

#include "sfenutils.h"
#include "usimove.h"

#include <QCoreApplication>

#include <utility>

namespace {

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

bool JosekiTreeBrowseState::syncBaseRoot(const JosekiTreeRootSpec &baseRoot)
{
    const QString baseAnchorKey = makeBaseAnchorKey(baseRoot);
    const bool changed = (baseAnchorKey != m_baseAnchorKey);
    if (changed) {
        m_baseAnchorKey = baseAnchorKey;
        clear();
    }
    m_baseRoot = baseRoot;
    return changed;
}

void JosekiTreeBrowseState::clear()
{
    m_browseTrail.clear();
    m_forwardLine.clear();
    m_forwardTruncated = false;
    m_selectedNodeId = 0;
    m_pendingJump = {};
}

JosekiTreeRootSpec JosekiTreeBrowseState::effectiveRoot() const
{
    if (m_browseTrail.isEmpty()) return m_baseRoot;

    JosekiTreeRootSpec eff = m_baseRoot;
    const JosekiTree::LineStep &last = m_browseTrail.constLast();
    eff.sfen = last.sfen;
    eff.ply = last.ply;
    eff.prevMove = last.move;
    eff.label = last.label;
    eff.kifuNodeId = -1;
    eff.anchorKifuNodeId = m_baseRoot.hasTrailFromAnchor() ? m_baseRoot.anchorKifuNodeId : m_baseRoot.kifuNodeId;
    eff.anchorSfen = m_baseRoot.hasTrailFromAnchor() ? m_baseRoot.anchorSfen : m_baseRoot.sfen;
    eff.anchorPrevMove = m_baseRoot.hasTrailFromAnchor() ? m_baseRoot.anchorPrevMove : m_baseRoot.prevMove;
    eff.trailFromAnchor = m_baseRoot.trailFromAnchor;
    eff.trailFromAnchor.append(m_browseTrail);
    eff.kifuHighlightMoves = remainingKifuHighlightMoves(m_baseRoot.kifuHighlightMoves, m_browseTrail);
    return eff;
}

QSet<QString> JosekiTreeBrowseState::visitedKeys() const
{
    return collectVisitedKeys(m_baseRoot, m_browseTrail);
}

bool JosekiTreeBrowseState::setSelectedNodeId(int nodeId)
{
    if (m_selectedNodeId == nodeId) return false;
    m_selectedNodeId = nodeId;
    return true;
}

JosekiTreeBrowseState::PendingJump JosekiTreeBrowseState::takePendingJump()
{
    PendingJump jump = std::move(m_pendingJump);
    m_pendingJump = {};
    return jump;
}

JosekiTreeWindow::NavigationState JosekiTreeBrowseState::currentNavigationState(
    const JosekiTree::Snapshot &snapshot, bool bookAvailable) const
{
    JosekiTreeWindow::NavigationState state;
    if (!bookAvailable) return state;

    const int curOffset = static_cast<int>(m_browseTrail.size());
    const int forwardCount = static_cast<int>(m_forwardLine.size());
    const QList<JosekiTree::LineStep> branchSteps = stepsFromRootToSelectedNode(snapshot);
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

QList<JosekiTreeWindow::BreadcrumbItem> JosekiTreeBrowseState::buildBreadcrumbs() const
{
    if (m_browseTrail.isEmpty()) return {};

    QList<JosekiTreeWindow::BreadcrumbItem> items;
    items.reserve(m_browseTrail.size() + 1);
    const QString baseLabel = (m_baseRoot.ply == 0)
        ? QCoreApplication::translate("JosekiTreeWindowController", "開始")
        : m_baseRoot.label;
    items.append(JosekiTreeWindow::BreadcrumbItem{m_baseRoot.ply, baseLabel});
    for (const JosekiTree::LineStep &step : m_browseTrail) {
        items.append(JosekiTreeWindow::BreadcrumbItem{step.ply, step.label});
    }
    return items;
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::planNavigateFirst()
{
    return rewindToOffset(0, true);
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::planNavigateStep(
    const JosekiTree::Snapshot &snapshot, int delta)
{
    if (delta == 0) return {};
    const int curOffset = static_cast<int>(m_browseTrail.size());
    return navigateToOffset(snapshot, qMax(0, curOffset + delta), false, false);
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::planNavigateLast(
    const JosekiTree::Snapshot &snapshot)
{
    return navigateToOffset(snapshot, 0, true, true);
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::planNavigatePrevBranch()
{
    const int curOffset = static_cast<int>(m_browseTrail.size());
    if (curOffset <= 0) return {};

    int targetOffset = 0;
    for (int off = curOffset - 1; off >= 1; --off) {
        if (m_browseTrail.at(off - 1).isBranchPoint) {
            targetOffset = off;
            break;
        }
    }
    return rewindToOffset(targetOffset, false);
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::planNavigateNextBranch(
    const JosekiTree::Snapshot &snapshot)
{
    const QList<JosekiTree::LineStep> branchSteps = stepsFromRootToSelectedNode(snapshot);
    const bool onCurrentForward = matchesForwardLinePrefix(branchSteps);

    if (onCurrentForward) {
        for (qsizetype j = 0; j < m_forwardLine.size(); ++j) {
            if (m_forwardLine.at(j).isBranchPoint) {
                return advanceAlongForwardLine(1 + static_cast<int>(j), false);
            }
        }
        if (!m_forwardTruncated) {
            return advanceAlongForwardLine(static_cast<int>(m_forwardLine.size()), false);
        }
        QList<JosekiTree::LineStep> seedTrail = m_browseTrail;
        seedTrail.append(m_forwardLine);
        m_pendingJump = PendingJump{JumpMode::NextBranch, 0, std::move(seedTrail), false};
        m_selectedNodeId = 0;
        return {NavigationResult::Action::PendingJump, true};
    }

    for (qsizetype j = 0; j < branchSteps.size(); ++j) {
        if (branchSteps.at(j).isBranchPoint) {
            return advanceAlongBranchSteps(branchSteps, 1 + static_cast<int>(j), false);
        }
    }
    QList<JosekiTree::LineStep> seedTrail = m_browseTrail;
    seedTrail.append(branchSteps);
    m_pendingJump = PendingJump{JumpMode::NextBranch, 0, std::move(seedTrail), true};
    m_selectedNodeId = 0;
    return {NavigationResult::Action::PendingJump, true};
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::planNavigateToPly(
    const JosekiTree::Snapshot &snapshot, int ply)
{
    const int targetOffset = qMax(0, ply - m_baseRoot.ply);
    return navigateToOffset(snapshot, targetOffset, false, true);
}

void JosekiTreeBrowseState::applyBuildResult(const JosekiTree::Snapshot &snapshot,
                                             bool jumpApplied,
                                             QList<JosekiTree::LineStep> resolvedTrail)
{
    if (jumpApplied) {
        m_browseTrail = std::move(resolvedTrail);
        m_selectedNodeId = 0;
    }
    m_forwardLine = snapshot.forwardMainLine;
    m_forwardTruncated = snapshot.forwardMainLineTruncated;
    if (!m_browseTrail.isEmpty()) m_browseTrail.last().isBranchPoint = snapshot.rootIsBranchPoint;
}

JosekiTreeBrowseState::JumpResolution JosekiTreeBrowseState::resolvePendingJump(
    const JosekiBookView &book,
    JosekiTree::Options &options,
    const PendingJump &pendingJump,
    const JosekiTreeRootSpec &baseRoot,
    const CancelFlag &cancel)
{
    JumpResolution out;
    if (!pendingJump.isActive()) return out;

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
    return out;
}

QList<JosekiTree::LineStep> JosekiTreeBrowseState::stepsFromRootToSelectedNode(
    const JosekiTree::Snapshot &snapshot) const
{
    if (m_selectedNodeId <= 0 || snapshot.isEmpty()) return {};
    const QList<int> pathIds = snapshot.pathNodeIds(m_selectedNodeId);
    if (pathIds.size() <= 1) return {};

    QList<JosekiTree::LineStep> steps;
    steps.reserve(pathIds.size() - 1);
    for (qsizetype i = 1; i < pathIds.size(); ++i) {
        const JosekiTree::Node &node = snapshot.nodes.at(pathIds.at(i));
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

bool JosekiTreeBrowseState::matchesForwardLinePrefix(const QList<JosekiTree::LineStep> &steps) const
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

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::rewindToOffset(int targetOffset, bool immediate)
{
    const int curOffset = static_cast<int>(m_browseTrail.size());
    const int clamped = qMax(0, targetOffset);
    if (clamped >= curOffset) return {};

    QList<JosekiTree::LineStep> returned = m_browseTrail.mid(clamped);
    m_browseTrail.resize(clamped);
    returned.append(m_forwardLine);
    m_forwardLine = std::move(returned);
    m_pendingJump = {};
    m_selectedNodeId = 0;
    return {NavigationResult::Action::LocalMove, immediate};
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::advanceAlongForwardLine(int advance, bool immediate)
{
    if (advance <= 0) return {};

    m_browseTrail.reserve(m_browseTrail.size() + advance);
    for (int i = 0; i < advance; ++i) m_browseTrail.append(m_forwardLine.at(i));
    m_forwardLine.remove(0, advance);
    m_pendingJump = {};
    m_selectedNodeId = 0;
    return {NavigationResult::Action::LocalMove, immediate};
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::advanceAlongBranchSteps(
    const QList<JosekiTree::LineStep> &branchSteps, int advance, bool immediate)
{
    if (advance <= 0) return {};

    m_browseTrail.reserve(m_browseTrail.size() + advance);
    for (int i = 0; i < advance; ++i) m_browseTrail.append(branchSteps.at(i));
    m_forwardLine = branchSteps.mid(advance);
    m_forwardTruncated = false;
    m_pendingJump = {};
    m_selectedNodeId = 0;
    return {NavigationResult::Action::LocalMove, immediate};
}

JosekiTreeBrowseState::NavigationResult JosekiTreeBrowseState::navigateToOffset(
    const JosekiTree::Snapshot &snapshot, int targetOffset, bool toEnd, bool immediate)
{
    const int curOffset = static_cast<int>(m_browseTrail.size());

    // 戻る操作: 現在の探索履歴を巻き戻し、戻した手順はそのまま前方本線の先頭へ残す
    if (!toEnd && targetOffset <= curOffset) {
        return rewindToOffset(targetOffset, immediate);
    }

    // 進む操作: 選択中のノードを通るラインに沿って進む
    const QList<JosekiTree::LineStep> branchSteps = stepsFromRootToSelectedNode(snapshot);
    const bool onCurrentForward = matchesForwardLinePrefix(branchSteps);
    const int maxKnownOffset = curOffset + static_cast<int>(m_forwardLine.size());

    if (onCurrentForward && (!m_forwardTruncated || (!toEnd && targetOffset <= maxKnownOffset))) {
        const int destOffset = toEnd ? maxKnownOffset : qMin(targetOffset, maxKnownOffset);
        return advanceAlongForwardLine(destOffset - curOffset, immediate);
    }

    if (!onCurrentForward && !toEnd && targetOffset <= curOffset + static_cast<int>(branchSteps.size())) {
        return advanceAlongBranchSteps(branchSteps, targetOffset - curOffset, immediate);
    }

    // 別分岐の先、または 300 手打ち切りより先へ進む場合はワーカースレッドで本線を延長してからツリー構築する
    QList<JosekiTree::LineStep> seedTrail = m_browseTrail;
    if (onCurrentForward) seedTrail.append(m_forwardLine);
    else seedTrail.append(branchSteps);
    m_pendingJump = PendingJump{toEnd ? JumpMode::ToEnd : JumpMode::ToOffset, targetOffset, std::move(seedTrail), false};
    m_selectedNodeId = 0;
    return {NavigationResult::Action::PendingJump, true};
}
