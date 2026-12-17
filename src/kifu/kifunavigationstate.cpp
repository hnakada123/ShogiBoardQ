/// @file kifunavigationstate.cpp
/// @brief 表示中の手と分岐の選択をノードIDで持つ

#include "kifunavigationstate.h"
#include "kifubranchtree.h"
#include "kifubranchnode.h"

#include <algorithm>
#include <utility>

KifuNavigationState::KifuNavigationState(KifuBranchTree* tree, QObject* parent)
    : QObject(parent)
    , m_tree(tree)
{
    Q_ASSERT(m_tree);
    connect(m_tree, &KifuBranchTree::nodeAppended, this, &KifuNavigationState::onTreeChanged);
    connect(m_tree, &KifuBranchTree::childrenReordered, this, &KifuNavigationState::onTreeChanged);
    connect(m_tree, &KifuBranchTree::subtreeRemoved, this, &KifuNavigationState::onTreeChanged);
    connect(m_tree, &KifuBranchTree::reset, this, &KifuNavigationState::onTreeChanged);
    m_currentNodeId = m_tree->root() ? m_tree->root()->nodeId() : -1;
    m_notifiedRevision = m_tree->revision();
}

void KifuNavigationState::onTreeChanged()
{
    pruneRemovedSelections();
    // ノード ID は再利用されないので、消えた手を指したままにはならない。消えていたら開始局面へ
    if (currentNode() == nullptr) {
        goToRoot();
        return;
    }
    // 手順の分岐が増えた・並びが変わったときも表示を合わせる（その構造をもう知らせていれば繰り返さない）
    if (m_tree->revision() == m_notifiedRevision) return;
    m_notifiedRevision = m_tree->revision();
    emit changed();
}

void KifuNavigationState::pruneRemovedSelections()
{
    for (auto it = m_selectedChildIds.begin(); it != m_selectedChildIds.end();) {
        if (!m_tree->nodeAt(it.key()) || !m_tree->nodeAt(it.value())) it = m_selectedChildIds.erase(it);
        else ++it;
    }
}

KifuBranchNode* KifuNavigationState::currentNode() const
{
    return m_tree->nodeAt(m_currentNodeId);
}

int KifuNavigationState::currentPly() const
{
    const auto* node = currentNode();
    return node ? node->ply() : 0;
}

QString KifuNavigationState::currentSfen() const
{
    const auto* node = currentNode();
    return node ? node->sfen() : QString();
}

QList<KifuBranchNode*> KifuNavigationState::selectedPath() const
{
    QList<KifuBranchNode*> path;
    for (auto* node = m_tree->root(); node; node = nextNode(node)) path.append(node);
    return path;
}

int KifuNavigationState::currentLineIndex() const
{
    const auto path = selectedPath();
    return path.isEmpty() ? 0 : m_tree->findLineIndexForNode(path.last()).value_or(0);
}

bool KifuNavigationState::isOnMainLine() const
{
    return currentLineIndex() == 0;
}

RecordLine KifuNavigationState::currentRecordLine() const
{
    return KifuBranchTree::toRecordLine(selectedPath(), currentPly());
}

std::optional<UsiPosition> KifuNavigationState::currentUsiPosition() const
{
    const KifuBranchNode* root = m_tree->root();
    if (!root) return UsiPosition(Position::hirate());
    const KifuBranchNode* node = currentNode();
    if (!node) return UsiPosition::fromMoves(root->sfen(), {});

    QList<UsiMove> played;
    played.reserve(node->ply());
    for (const KifuBranchNode* cur = node; cur && cur->ply() > 0; cur = cur->parent()) {
        if (!cur->isTerminal()) played.append(cur->move().move);
    }
    std::reverse(played.begin(), played.end());
    return UsiPosition::fromMoves(root->sfen(), played);
}

KifuBranchNode* KifuNavigationState::nextNode(const KifuBranchNode* node) const
{
    if (!node) return nullptr;
    if (node->childCount() <= 1) return node->childAt(0);
    const int selectedId = m_selectedChildIds.value(node->nodeId(), -1);
    for (int i = 0; i < node->childCount(); ++i) {
        if (node->childAt(i)->nodeId() == selectedId) return node->childAt(i);
    }
    return node->childAt(0);
}

QList<KifuBranchNode*> KifuNavigationState::branchCandidatesAtCurrent() const
{
    const auto* node = currentNode();
    const auto* parent = node ? node->parent() : nullptr;
    return parent && parent->childCount() > 1 ? parent->children() : QList<KifuBranchNode*>{};
}

bool KifuNavigationState::offersBackToMainLine() const
{
    return !branchCandidatesAtCurrent().isEmpty() && !isOnMainLine();
}

bool KifuNavigationState::rememberPath(KifuBranchNode* node)
{
    bool updated = false;
    for (auto* child = node; child && child->parent(); child = child->parent()) {
        const int parentId = child->parent()->nodeId();
        const int childId = child->nodeId();
        const auto it = m_selectedChildIds.find(parentId);
        if (it == m_selectedChildIds.end() || *it != childId) {
            m_selectedChildIds.insert(parentId, childId);
            updated = true;
        }
    }
    return updated;
}

void KifuNavigationState::setCurrentNode(KifuBranchNode* node)
{
    setCurrentNode(node, node);
}

void KifuNavigationState::setCurrentNode(KifuBranchNode* node, KifuBranchNode* lineEnd)
{
    const int nextId = node ? node->nodeId() : -1;
    const bool selectionChanged = rememberPath(lineEnd ? lineEnd : node);
    if (nextId == m_currentNodeId && !selectionChanged && m_tree->revision() == m_notifiedRevision) return;
    m_currentNodeId = nextId;
    m_notifiedRevision = m_tree->revision();
    emit changed();
}

void KifuNavigationState::resetToNode(KifuBranchNode* node)
{
    const int nextId = node ? node->nodeId() : -1;
    QHash<int, int> nextSelections;
    for (auto* child = node; child && child->parent(); child = child->parent())
        nextSelections.insert(child->parent()->nodeId(), child->nodeId());
    if (nextId == m_currentNodeId && nextSelections == m_selectedChildIds && m_tree->revision() == m_notifiedRevision)
        return;
    m_currentNodeId = nextId;
    m_selectedChildIds = std::move(nextSelections);
    m_notifiedRevision = m_tree->revision();
    emit changed();
}

void KifuNavigationState::goToRoot()
{
    resetToNode(m_tree->root());
}
