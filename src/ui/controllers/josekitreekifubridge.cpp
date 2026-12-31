/// @file josekitreekifubridge.cpp
/// @brief 定跡ツリーと棋譜ナビゲーション・着手・変化追加の橋渡し実装

#include "josekitreekifubridge.h"

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "boardmovecontroller.h"
#include "branchtreeeditcontroller.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "kifupresentation.h"
#include "notificationpresenter.h"
#include "operationpolicy.h"
#include "sfenutils.h"

#include <QCoreApplication>

#include <algorithm>

namespace {

/// 既存 4 言語翻訳カタログ（.ts）のコンテキスト名を維持する翻訳ヘルパ
QString trTree(const char *source)
{
    return QCoreApplication::translate("JosekiTreeWindowController", source);
}

} // namespace

QString JosekiTreeRootSpec::pinDescription() const
{
    return (ply > 0)
        ? trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "%1手目 %2")).arg(ply).arg(label)
        : label;
}

JosekiTreeKifuBridge::JosekiTreeKifuBridge(const Deps &deps)
    : m_deps(deps)
{
    Q_ASSERT(m_deps.navState && m_deps.activity && m_deps.boardMoves && m_deps.branchEdit && m_deps.navController);
}

bool JosekiTreeKifuBridge::allowsAdvice() const
{
    return OperationPolicy::resolveCapabilities(
        m_deps.operationPolicy, m_deps.activity,
        AppCapabilities::compute(AppActivityState::Activity::Idle)).allowsMoveAdvice;
}

bool JosekiTreeKifuBridge::canEditKifu() const
{
    return m_deps.branchEdit && m_deps.branchEdit->canEdit();
}

JosekiTreeRootSpec JosekiTreeKifuBridge::resolveCurrentRoot(JosekiTreeWindow::RootMode mode) const
{
    JosekiTreeRootSpec spec;
    const KifuBranchTree *tree = m_deps.navState->tree();
    KifuBranchNode *current = m_deps.navState->currentNode();
    if (current && current->isTerminal()) current = current->parent();

    if (mode == JosekiTreeWindow::RootMode::StartPosition) {
        KifuBranchNode *root = tree ? tree->root() : nullptr;
        spec.sfen = (root && !root->sfen().isEmpty()) ? root->sfen() : SfenUtils::hirateSfen();
        spec.ply = root ? root->ply() : 0;
        spec.label = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "開始局面"));
        spec.kifuNodeId = root ? root->nodeId() : -1;
        spec.anchorKifuNodeId = spec.kifuNodeId;
        spec.anchorSfen = spec.sfen;
        spec.anchorPrevMove = spec.prevMove;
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
            spec.label = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "開始局面"));
        }
        spec.anchorKifuNodeId = spec.kifuNodeId;
        spec.anchorSfen = spec.sfen;
        spec.anchorPrevMove = spec.prevMove;
        const QList<KifuBranchNode *> path = m_deps.navState->selectedPath();
        bool afterCurrent = false;
        for (const KifuBranchNode *n : path) {
            if (afterCurrent && n->isActualMove()) spec.kifuHighlightMoves.append(n->move().move.toString());
            if (n == current) afterCurrent = true;
        }
    } else {
        spec.sfen = SfenUtils::hirateSfen();
        spec.ply = 0;
        spec.label = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "開始局面"));
        spec.anchorSfen = spec.sfen;
    }
    return spec;
}

QList<JosekiTreeWindow::BreadcrumbItem> JosekiTreeKifuBridge::buildBreadcrumbs(
    bool pinned, JosekiTreeWindow::RootMode mode) const
{
    if (pinned || mode == JosekiTreeWindow::RootMode::StartPosition) return {};
    KifuBranchNode *cur = m_deps.navState->currentNode();
    if (cur && cur->isTerminal()) cur = cur->parent();
    if (!cur || cur->ply() <= 0) return {};

    QList<JosekiTreeWindow::BreadcrumbItem> items;
    for (const KifuBranchNode *n = cur; n; n = n->parent()) {
        const QString text = n->isActualMove()
            ? KifuPresentation::nodeLabel(*n)
            : trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "開始"));
        items.append(JosekiTreeWindow::BreadcrumbItem{n->ply(), text});
    }
    std::reverse(items.begin(), items.end());
    return items;
}

KifuBranchNode *JosekiTreeKifuBridge::resolveAnchorNode(const JosekiTreeRootSpec &root) const
{
    if (!m_deps.navState->tree()) return nullptr;
    const int nodeId = root.hasTrailFromAnchor() ? root.anchorKifuNodeId : root.kifuNodeId;
    const QString &sfen = root.hasTrailFromAnchor() ? root.anchorSfen : root.sfen;
    if (nodeId < 0) return nullptr;
    KifuBranchNode *node = m_deps.navState->tree()->nodeAt(nodeId);
    if (!node) return nullptr;
    if (SfenUtils::normalizeSfenKey(node->sfen()) != SfenUtils::normalizeSfenKey(sfen)) return nullptr;
    return node;
}

bool JosekiTreeKifuBridge::canActivateNode(const JosekiTreeRootSpec &activeRoot,
                                           const JosekiTree::Node *node,
                                           QString *buttonText) const
{
    if (!node) return false;
    KifuBranchNode *anchor = resolveAnchorNode(activeRoot);
    if (!anchor) {
        if (buttonText) *buttonText = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "この局面へ移動"));
        return false;
    }

    if (m_deps.branchEdit->canEdit()) {
        if (buttonText) *buttonText = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "この局面へ移動"));
        return true;
    }

    // 対局中の自分の手番: 現局面の直下（1手先・ツリー内探索なし）なら着手可能
    const bool humanTurn = m_deps.operationPolicy && m_deps.operationPolicy->isHumanTurnNow();
    if (!activeRoot.hasTrailFromAnchor() && humanTurn && node->parentId == 0
        && anchor == m_deps.navState->currentNode()) {
        if (buttonText) *buttonText = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "この手を指す"));
        return true;
    }
    if (buttonText) *buttonText = trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "この局面へ移動"));
    return false;
}

void JosekiTreeKifuBridge::activateNode(const JosekiTreeRootSpec &activeRoot,
                                        const JosekiTree::Snapshot &snapshot,
                                        int nodeId) const
{
    const JosekiTree::Node *node = snapshot.nodeAt(nodeId);
    if (!node) return;

    KifuBranchNode *anchor = resolveAnchorNode(activeRoot);
    if (!anchor) {
        NotificationPresenter::information(
            m_deps.parentWidget,
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡ツリー")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController",
                                     "固定中の起点局面が現在の棋譜に無いため、この局面へ移動できません。")));
        return;
    }

    // 対局中の自分の手番で1手先を選んだ場合は、定跡ウィンドウと同じく着手する
    if (!m_deps.branchEdit->canEdit()) {
        const bool humanTurn = m_deps.operationPolicy && m_deps.operationPolicy->isHumanTurnNow();
        if (!activeRoot.hasTrailFromAnchor() && humanTurn && node->parentId == 0
            && anchor == m_deps.navState->currentNode()) {
            const std::optional<UsiMove> move = UsiMove::parse(node->bookMove.move);
            const QString label = node->label;
            if (!move || !m_deps.boardMoves->playUsiMove(*move)) {
                NotificationPresenter::warning(
                    m_deps.parentWidget,
                    trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "着手エラー")),
                    trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController",
                                             "定跡手「%1」を指すことができませんでした。")).arg(label));
            }
            return;
        }
        NotificationPresenter::information(
            m_deps.parentWidget,
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡ツリー")),
            trTree(QT_TRANSLATE_NOOP(
                "JosekiTreeWindowController",
                "対局中・棋譜解析中・局面編集中は局面移動できません（対局中の自分の手番では1手先の定跡手を指せます）。")));
        return;
    }

    // 移る先の手順と足す変化は、確認のダイアログを出す前に値で作る。ダイアログの間はイベントループが回り、定跡ツリーの
    // 構築が終わって、activeRoot・snapshot（どちらも構築する側の持ち物への参照）が差し替わることがある
    QStringList allUsiMoves;
    allUsiMoves.reserve(activeRoot.trailFromAnchor.size() + node->depth);
    for (const JosekiTree::LineStep &step : activeRoot.trailFromAnchor) {
        if (!step.move) return;
        allUsiMoves.append(step.move->toString());
    }
    allUsiMoves.append(snapshot.usiMovesTo(nodeId));
    const std::optional<UsiMove> anchorPrev =
        activeRoot.hasTrailFromAnchor() ? activeRoot.anchorPrevMove : activeRoot.prevMove;
    const QList<KifuBranchTree::SubtreeEntry> entries = JosekiTree::buildSubtreeEntries(
        anchor->sfen(), anchorPrev, activeRoot.trailFromAnchor, snapshot, nodeId, false);

    // 棋譜も作り直されることがあるので、起点のノードは番号で持ち、閉じた後に、変えてよい状態かを確かめ直して引き直す
    const int anchorId = anchor->nodeId();
    if (!m_deps.navController->confirmLeave()) return;
    if (!m_deps.branchEdit->canEdit()) return;
    anchor = m_deps.navState->tree() ? m_deps.navState->tree()->nodeAt(anchorId) : nullptr;
    if (!anchor) return;

    if (allUsiMoves.isEmpty()) {
        m_deps.navController->goToNode(anchor);
        return;
    }

    if (KifuBranchNode *existing = followUsiMoves(anchor, allUsiMoves)) {
        m_deps.navController->goToNode(existing);
        return;
    }

    if (entries.isEmpty()) return;
    m_deps.branchEdit->addVariationSubtree(anchor, entries);
    if (KifuBranchNode *dest = followUsiMoves(anchor, allUsiMoves)) {
        m_deps.navController->goToNode(dest);
    }
}

void JosekiTreeKifuBridge::applyToKifu(const JosekiTreeRootSpec &activeRoot,
                                       const JosekiTree::Snapshot &snapshot,
                                       int nodeId,
                                       bool includeDescendants) const
{
    if (!m_deps.branchEdit->canEdit()) {
        NotificationPresenter::information(
            m_deps.parentWidget,
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "棋譜に展開")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController",
                                     "対局中・棋譜解析中・局面編集中は棋譜に展開できません。")));
        return;
    }
    KifuBranchNode *anchor = resolveAnchorNode(activeRoot);
    if (!anchor) {
        NotificationPresenter::information(
            m_deps.parentWidget,
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "棋譜に展開")),
            trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController",
                                     "固定中の起点局面が現在の棋譜に無いため、棋譜に展開できません。")));
        return;
    }
    const std::optional<UsiMove> anchorPrev =
        activeRoot.hasTrailFromAnchor() ? activeRoot.anchorPrevMove : activeRoot.prevMove;
    const QList<KifuBranchTree::SubtreeEntry> entries = JosekiTree::buildSubtreeEntries(
        anchor->sfen(), anchorPrev, activeRoot.trailFromAnchor, snapshot, nodeId, includeDescendants);
    const int added = m_deps.branchEdit->addVariationSubtree(anchor, entries);
    const QString msg = (added > 0)
        ? trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "棋譜に %1 手を足しました。")).arg(added)
        : trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController",
                                   "足せる定跡手がありませんでした（棋譜にすでにある手は足しません）。"));
    NotificationPresenter::information(
        m_deps.parentWidget,
        trTree(QT_TRANSLATE_NOOP("JosekiTreeWindowController", "定跡ツリーを棋譜に展開")),
        msg);
}

void JosekiTreeKifuBridge::selectPly(int ply) const
{
    if (m_deps.navController) m_deps.navController->selectPly(ply);
}

KifuBranchNode *JosekiTreeKifuBridge::followUsiMoves(KifuBranchNode *anchor, const QStringList &usiMoves)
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
