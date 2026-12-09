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
        const JosekiTreeRootSpec current = resolveEffectiveRoot();
        m_pinnedRoot = current;
        emit pinnedStateChanged(true, current.pinDescription());
    } else {
        m_pinnedRoot.reset();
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
    KifuBranchNode *anchor = m_deps.kifu->resolveAnchorNode(m_activeRoot);
    KifuBranchNode *matched = anchor ? JosekiTreeKifuBridge::followUsiMoves(anchor, m_snapshot.usiMovesTo(nodeId))
                                     : nullptr;
    pinned.kifuNodeId = matched ? matched->nodeId() : -1;

    m_pinnedRoot = pinned;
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

void JosekiTreeBuildCoordinator::onRebuildTimerTimeout()
{
    startBuild();
}

bool JosekiTreeBuildCoordinator::isDisplayEnabled() const
{
    return !m_deps.josekiDisplay || m_deps.josekiDisplay->isChecked();
}

JosekiTreeRootSpec JosekiTreeBuildCoordinator::resolveEffectiveRoot() const
{
    if (m_pinnedRoot && !m_pinnedRoot->sfen.isEmpty()) return *m_pinnedRoot;
    return m_deps.kifu->resolveCurrentRoot(m_deps.window->filterSettings().rootMode);
}

void JosekiTreeBuildCoordinator::syncAutoDepthForBook()
{
    if (!m_deps.window || !m_deps.book) return;
    const bool readOnly = m_deps.book->isReadOnly();
    const QString sourceKey = m_deps.book->filePath() + (readOnly ? QStringLiteral("|ro") : QStringLiteral("|rw"));
    if (sourceKey == m_lastBookSourceKey) return;
    m_lastBookSourceKey = sourceKey;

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

void JosekiTreeBuildCoordinator::startBuild()
{
    if (!m_deps.window) return;
    if (!m_deps.kifu->allowsAdvice()) {
        m_runner.cancel();
        m_snapshot = {};
        emit emptyStateReady(
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "対局中は定跡ツリーを表示できません。")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "表示制限中")));
        return;
    }
    if (!isDisplayEnabled()) {
        m_runner.cancel();
        m_snapshot = {};
        emit emptyStateReady(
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
        m_runner.cancel();
        m_snapshot = {};
        emit emptyStateReady(
            trTree(QT_TRANSLATE_NOOP(
                "JosekiTreeWindowController",
                "定跡ファイルが開かれていません。\n定跡ウィンドウから定跡ファイル(.db / .ybb / .sbk / .bin)を開いてください。")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡未読込")));
        return;
    }

    syncAutoDepthForBook();

    const JosekiTreeRootSpec root = resolveEffectiveRoot();
    const QString anchorKey = SfenUtils::normalizeSfenKey(root.sfen) + QLatin1Char('#') + QString::number(root.ply);
    if (anchorKey != m_expansionAnchorKey) {
        m_expansionAnchorKey = anchorKey;
        m_extraDepthByPath.clear();
        m_showAllMovesPaths.clear();
        m_expandTranspositionPaths.clear();
        emit clearCollapsedStateRequested();
    }

    const JosekiTreeWindow::FilterSettings fs = m_deps.window->filterSettings();
    emit breadcrumbsReady(m_deps.kifu->buildBreadcrumbs(isPinned(), fs.rootMode));
    m_pendingRoot = root;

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

    emit buildingChanged(true);
    m_runner.start(
        [snapshotBook, options](const CancelFlag &cancel) { return JosekiTree::build(snapshotBook, options, cancel); },
        []() { return JosekiTree::Snapshot{}; });
}

void JosekiTreeBuildCoordinator::onBuildFinished()
{
    std::optional<JosekiTree::Snapshot> result = m_runner.takeResult();
    if (!result || result->canceled) return;

    m_snapshot = std::move(*result);
    m_activeRoot = m_pendingRoot;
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
