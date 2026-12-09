/// @file kifubranchnode.cpp
/// @brief 分岐ツリーノードクラスの実装

#include "kifubranchnode.h"

#include <QVarLengthArray>
#include <algorithm>

KifuBranchNode::KifuBranchNode() = default;

KifuBranchNode::~KifuBranchNode()
{
    // 長い手順でも解放が深い再帰にならないよう、子孫を外してから1つずつ解放する
    std::vector<std::unique_ptr<KifuBranchNode>> pending = std::move(m_children);
    while (!pending.empty()) {
        std::unique_ptr<KifuBranchNode> node = std::move(pending.back());
        pending.pop_back();
        for (auto& child : node->m_children) pending.push_back(std::move(child));
        node->m_children.clear();
    }
}

// ============================================================
// 局面復元・スナップショット・注釈管理
// ============================================================

std::optional<Position> KifuBranchNode::position() const
{
    if (isTerminal()) {
        return m_parent ? m_parent->position() : std::nullopt;
    }
    if (m_checkpointPos) {
        return *m_checkpointPos;
    }

    QVarLengthArray<const KifuBranchNode*, kCheckpointInterval> chain;
    const KifuBranchNode* cur = this;
    while (cur != nullptr && !cur->m_checkpointPos) {
        if (!cur->m_move.move.isValid()
            || (cur->m_annotations && !cur->m_annotations->explicitSfen.isEmpty())) {
            return std::nullopt;
        }
        chain.append(cur);
        cur = cur->m_parent;
    }
    if (cur == nullptr || !cur->m_checkpointPos) {
        return std::nullopt;
    }

    Position pos = *cur->m_checkpointPos;
    for (qsizetype i = chain.size() - 1; i >= 0; --i) {
        const KifuBranchNode* step = chain.at(i);
        if (!pos.apply(step->m_move.move, Position::DropRule::Lenient)) {
            return std::nullopt;
        }
    }
    return pos;
}

QString KifuBranchNode::sfen() const
{
    if (m_annotations && !m_annotations->explicitSfen.isEmpty()) {
        return m_annotations->explicitSfen;
    }
    if (isTerminal()) {
        return m_parent ? m_parent->sfen() : QString();
    }
    if (m_checkpointPos) {
        return m_checkpointPos->toSfen();
    }
    if (const std::optional<Position> pos = position()) {
        return pos->toSfen();
    }
    return {};
}

RecordEntry KifuBranchNode::recordWithSfen(const QString& resolvedSfen) const
{
    RecordEntry entry;
    entry.move = m_move;
    entry.displayText = m_displayText;
    entry.sfen = resolvedSfen;
    entry.time = m_time;
    entry.terminal = m_terminal;
    entry.mover = m_mover;
    if (m_annotations) {
        entry.comment = m_annotations->comment;
        entry.bookmark = m_annotations->bookmark;
        entry.terminalText = m_annotations->terminalText;
    }
    return entry;
}

RecordEntry KifuBranchNode::record() const
{
    return recordWithSfen(sfen());
}

KifuBranchNode::NodeAnnotations& KifuBranchNode::ensureAnnotations()
{
    if (!m_annotations) {
        m_annotations = std::make_unique<NodeAnnotations>();
    }
    return *m_annotations;
}

void KifuBranchNode::compactAnnotations()
{
    if (!m_annotations) return;
    if (m_annotations->comment.isEmpty() && m_annotations->bookmark.isEmpty()
        && m_annotations->terminalText.isEmpty() && m_annotations->explicitSfen.isEmpty()) {
        m_annotations.reset();
    }
}

void KifuBranchNode::setComment(const QString& comment)
{
    if (comment.isEmpty()) {
        if (m_annotations) {
            m_annotations->comment.clear();
            compactAnnotations();
        }
        return;
    }
    ensureAnnotations().comment = comment;
}

void KifuBranchNode::setBookmark(const QString& bookmark)
{
    if (bookmark.isEmpty()) {
        if (m_annotations) {
            m_annotations->bookmark.clear();
            compactAnnotations();
        }
        return;
    }
    ensureAnnotations().bookmark = bookmark;
}

void KifuBranchNode::setTerminalText(const QString& text)
{
    if (text.isEmpty()) {
        if (m_annotations) {
            m_annotations->terminalText.clear();
            compactAnnotations();
        }
        return;
    }
    ensureAnnotations().terminalText = text;
}

void KifuBranchNode::setExplicitSfen(const QString& sfen)
{
    if (sfen.isEmpty()) {
        if (m_annotations) {
            m_annotations->explicitSfen.clear();
            compactAnnotations();
        }
        return;
    }
    ensureAnnotations().explicitSfen = sfen;
}

void KifuBranchNode::setCheckpointPosition(const Position& pos)
{
    m_checkpointPos = std::make_unique<Position>(pos);
}

// ============================================================
// ツリー構造
// ============================================================

QList<KifuBranchNode*> KifuBranchNode::children() const
{
    QList<KifuBranchNode*> result;
    result.reserve(static_cast<qsizetype>(m_children.size()));
    for (const auto& child : m_children) result.append(child.get());
    return result;
}

KifuBranchNode* KifuBranchNode::childAt(int index) const
{
    if (index < 0 || index >= childCount()) return nullptr;
    return m_children.at(static_cast<std::size_t>(index)).get();
}

int KifuBranchNode::indexOfChild(const KifuBranchNode* child) const
{
    const auto it = std::find_if(m_children.cbegin(), m_children.cend(),
                                 [child](const std::unique_ptr<KifuBranchNode>& c) { return c.get() == child; });
    return it == m_children.cend() ? -1 : static_cast<int>(it - m_children.cbegin());
}

KifuBranchNode* KifuBranchNode::appendChild(std::unique_ptr<KifuBranchNode> child)
{
    child->m_parent = this;
    child->m_ply = m_ply + 1;
    m_children.push_back(std::move(child));
    return m_children.back().get();
}

std::unique_ptr<KifuBranchNode> KifuBranchNode::takeChild(const KifuBranchNode* child)
{
    const int index = indexOfChild(child);
    if (index < 0) return nullptr;
    const auto it = m_children.begin() + index;
    std::unique_ptr<KifuBranchNode> taken = std::move(*it);
    m_children.erase(it);
    taken->m_parent = nullptr;
    return taken;
}

bool KifuBranchNode::moveChild(const KifuBranchNode* child, int index)
{
    const int from = indexOfChild(child);
    if (from < 0 || index < 0 || index >= childCount()) return false;
    const auto first = m_children.begin();
    if (from < index) std::rotate(first + from, first + from + 1, first + index + 1);
    else if (from > index) std::rotate(first + index, first + from, first + from + 1);
    return true;
}

// ============================================================
// クエリ
// ============================================================

bool KifuBranchNode::isMainLine() const
{
    // 親の最初の子が自分なら本譜
    return m_parent == nullptr || m_parent->childAt(0) == this;
}
