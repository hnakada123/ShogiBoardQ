/// @file kifunavigationcontroller.cpp
/// @brief 棋譜を移る利用者の操作の実装

#include "kifunavigationcontroller.h"
#include "kifubranchtree.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "stepbuttons.h"

#include <QAction>
#include <QKeySequence>
#include <QPushButton>
#include <QWidget>
#include <utility>

KifuNavigationController::KifuNavigationController(KifuNavigationState* state, QObject* parent)
    : KifuNavigationController(state, Guards{}, parent)
{
}

KifuNavigationController::KifuNavigationController(KifuNavigationState* state, Guards guards, QObject* parent)
    : QObject(parent)
    , m_state(state)
    , m_leaveGuards(std::move(guards.leaveGuards))
    , m_canBrowse(std::move(guards.canBrowse))
{
    struct Spec {
        QString text;
        void (KifuNavigationController::*slot)();
        QKeySequence shortcut;
    };
    const Spec specs[StepCount] = {
        {tr("最初に戻る"), &KifuNavigationController::onFirstClicked, Qt::Key_Home},
        {tr("10手戻る"), &KifuNavigationController::onBack10Clicked, Qt::CTRL | Qt::Key_Left},
        {tr("1手戻る"), &KifuNavigationController::onPrevClicked, Qt::Key_Left},
        {tr("1手進む"), &KifuNavigationController::onNextClicked, Qt::Key_Right},
        {tr("10手進む"), &KifuNavigationController::onFwd10Clicked, Qt::CTRL | Qt::Key_Right},
        {tr("最後に進む"), &KifuNavigationController::onLastClicked, Qt::Key_End},
    };
    for (std::size_t i = 0; i < m_actions.size(); ++i) {
        const Spec& spec = specs[i];
        auto* action = new QAction(spec.text, this);
        action->setShortcut(spec.shortcut);
        connect(action, &QAction::triggered, this, spec.slot);
        m_actions[i] = action;
    }
}

void KifuNavigationController::bindButtons(const StepButtons* buttons)
{
    static_assert(static_cast<int>(StepButtons::Count) == static_cast<int>(StepCount), "same steps");
    for (std::size_t i = 0; i < m_actions.size(); ++i) {
        QPushButton* button = buttons->button(static_cast<StepButtons::Step>(i));
        QAction* stepAction = m_actions[i];
        // ボタンは記号だけなので、説明は QAction の文（「1手進む」など）とショートカットにする
        button->setToolTip(tr("%1 (%2)").arg(stepAction->text(),
                                             stepAction->shortcut().toString(QKeySequence::NativeText)));
        button->setAccessibleName(stepAction->text());
        connect(button, &QAbstractButton::clicked, stepAction, &QAction::trigger);
        connect(stepAction, &QAction::enabledChanged, button, &QWidget::setEnabled);
        button->setEnabled(stepAction->isEnabled());
    }
}

void KifuNavigationController::addStepShortcuts(QWidget* window) const
{
    for (QAction* const stepAction : m_actions) window->addAction(stepAction);
}

void KifuNavigationController::setStepActionsEnabled(bool on)
{
    for (QAction* const stepAction : m_actions) stepAction->setEnabled(on);
}

// ============================================================
// 移動
// ============================================================

// 分岐点での選択は足していくだけなので、戻ったり進んだりしても選んでいる手順は変わらない

void KifuNavigationController::goToFirst()
{
    goToNode(m_state->tree()->root());
}

void KifuNavigationController::goToLast()
{
    const auto path = m_state->selectedPath();
    if (!path.isEmpty()) m_state->setCurrentNode(path.constLast());
}

void KifuNavigationController::goBack(int count)
{
    KifuBranchNode* node = m_state->currentNode();
    if (!node || count <= 0) return;
    for (int i = 0; i < count && node->parent(); ++i) node = node->parent();
    m_state->setCurrentNode(node);
}

void KifuNavigationController::goForward(int count)
{
    KifuBranchNode* node = m_state->currentNode();
    if (!node || count <= 0) return;
    for (int i = 0; i < count; ++i) {
        KifuBranchNode* next = m_state->nextNode(node);
        if (!next) break;
        node = next;
    }
    m_state->setCurrentNode(node);
}

void KifuNavigationController::goToPly(int ply)
{
    const auto path = m_state->selectedPath();
    if (path.isEmpty()) return;
    m_state->setCurrentNode(path.at(qBound(0, ply, static_cast<int>(path.size()) - 1)));
}

void KifuNavigationController::goToNode(KifuBranchNode* node)
{
    if (node) m_state->setCurrentNode(node);
}

void KifuNavigationController::goToPlyOnLine(int lineEndNodeId, int ply)
{
    const KifuBranchTree* tree = m_state->tree();
    KifuBranchNode* node = tree->nodeOnLine(lineEndNodeId, ply);
    if (!node) return;
    // 手順を選んだので、その手順の終わりまでを以降の「進む」でたどる
    m_state->setCurrentNode(node, tree->nodeAt(lineEndNodeId));
}

void KifuNavigationController::goToMainLineAtCurrentPly()
{
    const QList<KifuBranchNode*> mainNodes = m_state->tree()->mainLine();
    if (mainNodes.isEmpty()) return;
    const int ply = qBound(0, m_state->currentPly(), static_cast<int>(mainNodes.size()) - 1);
    m_state->resetToNode(mainNodes.at(ply));
}

// ============================================================
// 利用者の操作
// ============================================================

bool KifuNavigationController::confirmLeave()
{
    bool allowed = !m_canBrowse || m_canBrowse();
    for (const std::function<bool()>& guard : std::as_const(m_leaveGuards)) {
        if (!allowed) break;
        if (guard && !guard()) allowed = false;
    }
    // 確認のダイアログの間にイベントループが回り、通信対局の次の局が始まるなどして移れない状態に変わることがある。
    // 答えを受けた後にもう一度確かめる（セキュリティ監査 V2）
    if (allowed && m_canBrowse && !m_canBrowse()) allowed = false;
    if (allowed) return true;
    emit navigationRejected();
    return false;
}

void KifuNavigationController::selectRecordRow(int row)
{
    const auto path = m_state->selectedPath();
    if (row < 0 || row >= path.size() || path.at(row) == m_state->currentNode()) return;
    // 確認のダイアログの間に棋譜が作り直されることがあるので、ノードは番号で持つ（セキュリティ監査 V2）
    const int nodeId = path.at(row)->nodeId();
    if (!confirmLeave()) return;
    if (KifuBranchNode* node = m_state->tree()->nodeAt(nodeId)) m_state->setCurrentNode(node);
}

void KifuNavigationController::selectBranchCandidateRow(int row)
{
    const QList<KifuBranchNode*> candidates = m_state->branchCandidatesAtCurrent();
    const bool backToMain = row == candidates.size() && m_state->offersBackToMainLine();
    if (!backToMain && (row < 0 || row >= candidates.size())) return;
    const int candidateId = backToMain ? -1 : candidates.at(row)->nodeId();
    if (!confirmLeave()) return;
    if (backToMain) {
        goToMainLineAtCurrentPly();
        return;
    }
    // 候補の手順の終わりまでを選ぶ（その先も同じ分岐をたどる）
    KifuBranchNode* candidate = m_state->tree()->nodeAt(candidateId);
    if (!candidate) return;
    KifuBranchNode* end = candidate;
    while (KifuBranchNode* next = end->childAt(0)) end = next;
    m_state->setCurrentNode(candidate, end);
}

void KifuNavigationController::selectBranchTreeNode(int nodeId)
{
    if (!m_state->tree()->nodeAt(nodeId) || !confirmLeave()) return;
    KifuBranchNode* node = m_state->tree()->nodeAt(nodeId);   // 確認の間に作り直されていれば移らない
    if (!node) return;

    if (node->parent() == nullptr) {
        m_state->goToRoot();
        return;
    }
    // 分岐前の共有の手は親の手順の行に描いてあるので、表示中の手順にあればその手順のまま移る
    const QList<KifuBranchNode*> path = m_state->selectedPath();
    if (path.contains(node)) {
        m_state->setCurrentNode(node, path.constLast());
        return;
    }
    KifuBranchNode* lineEnd = node;
    while (lineEnd->childCount() > 0) lineEnd = lineEnd->childAt(0);
    m_state->setCurrentNode(node, lineEnd);
}

void KifuNavigationController::selectPly(int ply)
{
    if (ply == m_state->currentPly() || !confirmLeave()) return;
    goToPly(ply);
}

void KifuNavigationController::selectPlyOnLine(int lineEndNodeId, int ply)
{
    const KifuBranchTree* tree = m_state->tree();
    const KifuBranchNode* node = tree->nodeOnLine(lineEndNodeId, ply);
    if (!node) return;
    // 表示中の手で、手順もその手順なら何も変わらない
    if (node == m_state->currentNode() && m_state->selectedPath().contains(tree->nodeAt(lineEndNodeId))) return;
    if (!confirmLeave()) return;
    goToPlyOnLine(lineEndNodeId, ply);
}

void KifuNavigationController::onFirstClicked() { if (confirmLeave()) goToFirst(); }
void KifuNavigationController::onBack10Clicked() { if (confirmLeave()) goBack(10); }
void KifuNavigationController::onPrevClicked() { if (confirmLeave()) goBack(1); }
void KifuNavigationController::onNextClicked() { if (confirmLeave()) goForward(1); }
void KifuNavigationController::onFwd10Clicked() { if (confirmLeave()) goForward(10); }
void KifuNavigationController::onLastClicked() { if (confirmLeave()) goToLast(); }
