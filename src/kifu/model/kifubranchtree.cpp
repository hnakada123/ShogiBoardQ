/// @file kifubranchtree.cpp
/// @brief 分岐ツリーデータモデルクラスの実装

#include "kifubranchtree.h"
#include "sfenutils.h"
#include <algorithm>
#include <memory>
#include <utility>
#include "kifubranchnode.h"
#include <QMap>
#include <QStringList>

KifuBranchTree::KifuBranchTree(QObject* parent)
    : QObject(parent)
{
}

// 破棄中は受け手が無効なことがあるので知らせない（ノードはルートとともに解放される）
KifuBranchTree::~KifuBranchTree() = default;

void KifuBranchTree::clear()
{
    m_linesCache.clear();  // ダングリングポインタ防止
    m_lineIndexByLeaf.clear();
    m_lastPosNode = nullptr;
    invalidateLineCache();
    m_nodeById.clear();
    m_root.reset();
    // 同じツリーの寿命中はIDを再利用しない。古いカーソルが新しいノードを指すのを防ぐ。
    notify({Change::Kind::Reset});
}

void KifuBranchTree::setRootSfen(const QString& sfen)
{
    beginBatchUpdate();
    clear();
    m_root = createNode();
    if (const std::optional<Position> parsed = Position::fromSfen(sfen)) {
        m_root->setCheckpointPosition(*parsed);
        m_lastPosNode = m_root.get();
        m_lastPos = *parsed;
        if (parsed->toSfen() != sfen) {
            m_root->setExplicitSfen(sfen);
        }
    } else {
        m_root->setExplicitSfen(sfen);
    }
    endBatchUpdate();
}

std::unique_ptr<KifuBranchNode> KifuBranchTree::createNode()
{
    auto node = std::make_unique<KifuBranchNode>();
    node->m_nodeId = m_nextNodeId++;
    m_nodeById.insert(node->m_nodeId, node.get());
    return node;
}

KifuBranchNode* KifuBranchTree::addRecord(KifuBranchNode* parent, const RecordEntry& entry)
{
    if (!parent || parent->isTerminal() || nodeAt(parent->nodeId()) != parent) return nullptr;
    std::unique_ptr<KifuBranchNode> created = createNode();
    created->m_move = entry.move;
    created->m_displayText = entry.displayText;
    created->m_time = entry.time;
    created->m_terminal = entry.terminal;
    created->m_mover = entry.mover;
    created->setComment(entry.comment);
    created->setBookmark(entry.bookmark);
    created->setTerminalText(entry.terminalText);

    if (entry.isTerminal()) {
        // 終局の行は盤を変えない。局面は親ノードから継承し、指し手は持たない
        created->m_move = ShogiMove{};
    } else {
        const int nextPly = parent->ply() + 1;
        bool reconstructed = false;
        if (entry.move.move.isValid()) {
            const std::optional<Position> parentPos =
                (m_lastPosNode == parent) ? std::optional<Position>(m_lastPos) : parent->position();
            if (parentPos) {
                Position next = *parentPos;
                if (next.apply(entry.move.move, Position::DropRule::Lenient)) {
                    if (entry.sfen.isEmpty() || entry.sfen == next.toSfen()) {
                        reconstructed = true;
                        if (nextPly % KifuBranchNode::kCheckpointInterval == 0) {
                            created->setCheckpointPosition(next);
                        }
                        m_lastPosNode = created.get();
                        m_lastPos = next;
                    }
                }
            }
        }
        if (!reconstructed) {
            created->setExplicitSfen(entry.sfen);
            if (!entry.sfen.isEmpty()) {
                if (const std::optional<Position> parsed = Position::fromSfen(entry.sfen)) {
                    created->setCheckpointPosition(*parsed);
                    m_lastPosNode = created.get();
                    m_lastPos = *parsed;
                }
            }
        }
    }
    KifuBranchNode* node = parent->appendChild(std::move(created));
    invalidateLineCache();
    notify({Change::Kind::Appended, parent->nodeId(), node->nodeId()});
    return node;
}

int KifuBranchTree::mergeSubtree(KifuBranchNode* parent, const QList<SubtreeEntry>& entries)
{
    if (!parent || parent->isTerminal() || nodeAt(parent->nodeId()) != parent || entries.isEmpty()) return 0;

    int created = 0;
    QList<KifuBranchNode*> mapped(entries.size(), nullptr);
    QList<bool> isNew(entries.size(), false);
    beginBatchUpdate();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const SubtreeEntry& item = entries.at(i);
        if (item.entry.isTerminal()) continue;
        KifuBranchNode* targetParent =
            item.parentIndex < 0 ? parent : (item.parentIndex < i ? mapped.at(item.parentIndex) : nullptr);
        if (!targetParent || targetParent->isTerminal()) continue;
        const bool parentWasNew = (item.parentIndex >= 0 && item.parentIndex < i) && isNew.at(item.parentIndex);
        KifuBranchNode* child = parentWasNew ? nullptr : findMatchingChild(targetParent, item.entry);
        if (!child) {
            child = addRecord(targetParent, item.entry);
            if (child) {
                ++created;
                isNew[i] = true;
            }
        }
        mapped[i] = child;
    }
    endBatchUpdate();
    return created;
}

void KifuBranchTree::beginBatchUpdate()
{
    ++m_batchDepth;
}

void KifuBranchTree::endBatchUpdate()
{
    if (m_batchDepth <= 0) {
        // begin と対応しない end は無視する
        m_batchDepth = 0;
        return;
    }
    if (--m_batchDepth > 0) return;

    const QList<Change> changes = std::exchange(m_pendingChanges, {});
    if (changes.isEmpty()) return;
    if (changes.size() == 1) {
        emitChange(changes.constFirst());
        return;
    }
    emitChange({Change::Kind::Reset});
}

void KifuBranchTree::notify(const Change& change)
{
    if (m_batchDepth > 0) {
        m_pendingChanges.append(change);
        return;
    }
    emitChange(change);
}

void KifuBranchTree::emitChange(const Change& change)
{
    switch (change.kind) {
    case Change::Kind::Appended:
        emit nodeAppended(change.parentId, change.nodeId);
        break;
    case Change::Kind::Reordered:
        emit childrenReordered(change.parentId);
        break;
    case Change::Kind::Removed:
        emit subtreeRemoved(change.parentId, change.nodeId);
        break;
    case Change::Kind::Reset:
        emit reset();
        break;
    }
}

KifuBranchNode* KifuBranchTree::nodeAt(int nodeId) const
{
    return m_nodeById.value(nodeId, nullptr);
}

KifuBranchNode* KifuBranchTree::nodeOnLine(int lineEndNodeId, int ply) const
{
    KifuBranchNode* node = nodeAt(lineEndNodeId);
    while (node && node->ply() > ply && node->parent()) node = node->parent();
    return node;
}

RecordLine KifuBranchTree::toRecordLine(const QList<KifuBranchNode*>& nodes, int currentPly)
{
    RecordLine line;
    std::optional<Position> runningPos;
    for (const KifuBranchNode* node : std::as_const(nodes)) {
        if (node == nullptr || node->isTerminal()) continue;
        if (node->ply() == 0) {
            line.startSfen = node->sfen();
            runningPos = node->position();
        } else {
            QString resolvedSfen;
            if (node->m_annotations && !node->m_annotations->explicitSfen.isEmpty()) {
                resolvedSfen = node->m_annotations->explicitSfen;
                runningPos = node->m_checkpointPos ? std::optional<Position>(*node->m_checkpointPos) : std::nullopt;
            } else if (runningPos && node->move().move.isValid()
                       && runningPos->apply(node->move().move, Position::DropRule::Lenient)) {
                resolvedSfen = runningPos->toSfen();
            } else {
                runningPos = node->position();
                resolvedSfen = runningPos ? runningPos->toSfen() : node->sfen();
            }
            line.entries << node->recordWithSfen(resolvedSfen);
        }
    }
    line.currentPly = qBound(0, currentPly, line.moveCount());
    return line;
}

QList<KifuBranchNode*> KifuBranchTree::mainLine() const
{
    QList<KifuBranchNode*> result;
    if (m_root == nullptr) {
        return result;
    }

    KifuBranchNode* node = m_root.get();
    while (node != nullptr) {
        result.append(node);
        if (node->childCount() == 0) {
            break;
        }
        // 最初の子が本譜
        node = node->childAt(0);
    }
    return result;
}

QList<KifuBranchNode*> KifuBranchTree::pathToNode(KifuBranchNode* node) const
{
    QList<KifuBranchNode*> path;
    while (node != nullptr) {
        path.append(node);
        node = node->parent();
    }
    std::reverse(path.begin(), path.end());
    return path;
}

QList<KifuBranchNode*> BranchLine::nodesFrom(int fromPly) const
{
    QList<KifuBranchNode*> nodes;
    if (leaf == nullptr || fromPly > leaf->ply()) return nodes;
    nodes.resize(leaf->ply() - qMax(fromPly, 0) + 1);
    qsizetype i = nodes.size();
    for (KifuBranchNode* node = leaf; node != nullptr && i > 0; node = node->parent()) nodes[--i] = node;
    return nodes;
}

int BranchLine::length() const
{
    return leaf != nullptr ? leaf->ply() + 1 : 0;
}

QList<BranchLine> KifuBranchTree::allLines() const
{
    if (m_linesCacheDirty) collectLines();
    return m_linesCache;
}

void KifuBranchTree::invalidateLineCache()
{
    m_linesCacheDirty = true;
    ++m_revision;
}

void KifuBranchTree::collectLines() const
{
    m_linesCache.clear();
    m_lineIndexByLeaf.clear();
    m_linesCacheDirty = false;
    if (m_root == nullptr) return;

    // 深さ優先で、最初の子（本譜）の手順を先に並べる。長い手順でもスタックを使い切らないよう、
    // 再帰せずに明示のスタックでたどる（セキュリティ監査 S5）。
    // 分岐点は、ルートからの経路で最後の「親の最初の子でない」ノードの親
    // （例: 3手目で本譜から分かれ、5手目でさらに分かれた変化の分岐点は4手目の手）
    struct Frame {
        KifuBranchNode* node;
        int branchPly;
        KifuBranchNode* branchPoint;
    };
    QList<Frame> stack{{m_root.get(), 0, nullptr}};
    while (!stack.isEmpty()) {
        const Frame frame = stack.takeLast();
        KifuBranchNode* node = frame.node;
        if (node->childCount() == 0) {
            BranchLine line;
            line.lineIndex = static_cast<int>(m_linesCache.size());
            line.leaf = node;
            line.branchPly = frame.branchPly;
            line.branchPoint = frame.branchPoint;
            m_lineIndexByLeaf.insert(node, line.lineIndex);
            m_linesCache.append(line);
            continue;
        }
        for (int i = node->childCount() - 1; i >= 0; --i) {
            KifuBranchNode* child = node->childAt(i);
            stack.append(i == 0 ? Frame{child, frame.branchPly, frame.branchPoint} : Frame{child, child->ply(), node});
        }
    }
}

int KifuBranchTree::lineCount() const
{
    return static_cast<int>(allLines().size());
}

std::optional<int> KifuBranchTree::findLineIndexForNode(KifuBranchNode* node) const
{
    if (node == nullptr) {
        return std::nullopt;
    }
    if (m_linesCacheDirty) collectLines();

    // ノードを含む最初の手順は、ノードから最初の子をたどった終端の手順
    const KifuBranchNode* leaf = node;
    while (leaf->childCount() > 0) leaf = leaf->childAt(0);
    const auto it = m_lineIndexByLeaf.constFind(leaf);
    if (it == m_lineIndexByLeaf.constEnd()) return std::nullopt;
    return *it;
}

// === 手順の取り出し ===

RecordLine KifuBranchTree::exportLine(int lineIndex) const
{
    RecordLine result;
    const QList<BranchLine> lines = allLines();
    if (lineIndex < 0 || lineIndex >= lines.size()) return result;

    const QList<KifuBranchNode*> nodes = lines.at(lineIndex).nodes();
    std::optional<Position> runningPos;
    QString lastSfen;
    for (const KifuBranchNode* node : nodes) {
        if (node->ply() == 0) {
            result.startSfen = node->sfen();
            lastSfen = result.startSfen;
            runningPos = node->position();
            result.openingComment = node->comment();
            result.openingBookmark = node->bookmark();
        } else if (node->isTerminal()) {
            result.entries << node->recordWithSfen(lastSfen);
        } else {
            QString resolvedSfen;
            if (node->m_annotations && !node->m_annotations->explicitSfen.isEmpty()) {
                resolvedSfen = node->m_annotations->explicitSfen;
                runningPos = node->m_checkpointPos ? std::optional<Position>(*node->m_checkpointPos) : std::nullopt;
            } else if (runningPos && node->move().move.isValid()
                       && runningPos->apply(node->move().move, Position::DropRule::Lenient)) {
                resolvedSfen = runningPos->toSfen();
            } else {
                runningPos = node->position();
                resolvedSfen = runningPos ? runningPos->toSfen() : node->sfen();
            }
            lastSfen = resolvedSfen;
            result.entries << node->recordWithSfen(resolvedSfen);
        }
    }
    result.currentPly = result.moveCount();
    return result;
}

std::optional<Position> KifuBranchTree::positionAt(const KifuBranchNode* node) const
{
    return node ? node->position() : std::nullopt;
}

QString KifuBranchTree::sfenAt(const KifuBranchNode* node) const
{
    return node ? node->sfen() : QString();
}

QStringList KifuBranchTree::sfenListForLine(int lineIndex) const
{
    QStringList result;

    const QList<BranchLine> lines = allLines();
    if (lineIndex < 0 || lineIndex >= lines.size()) {
        return result;
    }

    const QList<KifuBranchNode*> nodes = lines.at(lineIndex).nodes();
    result.reserve(nodes.size());
    std::optional<Position> runningPos;
    QString lastSfen;
    for (const KifuBranchNode* node : nodes) {
        if (node->ply() == 0) {
            lastSfen = node->sfen();
            runningPos = node->position();
        } else if (node->isTerminal()) {
            // 終局行は直前の局面を引き継ぐ
        } else if (node->m_annotations && !node->m_annotations->explicitSfen.isEmpty()) {
            lastSfen = node->m_annotations->explicitSfen;
            runningPos = node->m_checkpointPos ? std::optional<Position>(*node->m_checkpointPos) : std::nullopt;
        } else if (runningPos && node->move().move.isValid()
                   && runningPos->apply(node->move().move, Position::DropRule::Lenient)) {
            lastSfen = runningPos->toSfen();
        } else {
            runningPos = node->position();
            lastSfen = runningPos ? runningPos->toSfen() : node->sfen();
        }
        result.append(lastSfen);
    }

    return result;
}

bool KifuBranchTree::removeLeaf(KifuBranchNode* node)
{
    return node != nullptr && node->childCount() == 0 && removeSubtree(node);
}

// ============================================================
// 分岐の編集
// ============================================================

bool KifuBranchTree::moveChildSilently(KifuBranchNode* child, int index)
{
    if (child == nullptr || child->parent() == nullptr || nodeAt(child->nodeId()) != child) return false;
    KifuBranchNode* parent = child->parent();
    if (parent->indexOfChild(child) == index || !parent->moveChild(child, index)) return false;
    invalidateLineCache();
    return true;
}

bool KifuBranchTree::moveChild(KifuBranchNode* child, int index)
{
    if (!moveChildSilently(child, index)) return false;
    notify({Change::Kind::Reordered, child->parent()->nodeId()});
    return true;
}

bool KifuBranchTree::promoteToMainLine(KifuBranchNode* node)
{
    if (node == nullptr || nodeAt(node->nodeId()) != node) return false;
    // 経路上で並びを変えた親のうち、最もルートに近いもの（その先の並びの変更も含む）
    KifuBranchNode* topmost = nullptr;
    const QList<KifuBranchNode*> path = pathToNode(node);
    for (KifuBranchNode* n : path) {
        if (n->parent() != nullptr && !n->isMainLine() && moveChildSilently(n, 0) && topmost == nullptr)
            topmost = n->parent();
    }
    if (topmost == nullptr) return false;
    notify({Change::Kind::Reordered, topmost->nodeId()});
    return true;
}

void KifuBranchTree::forgetSubtree(const KifuBranchNode* node)
{
    QList<const KifuBranchNode*> pending{node};
    while (!pending.isEmpty()) {
        const KifuBranchNode* current = pending.takeLast();
        if (current == m_lastPosNode) {
            m_lastPosNode = nullptr;
        }
        m_nodeById.remove(current->nodeId());
        for (int i = 0; i < current->childCount(); ++i) pending.append(current->childAt(i));
    }
}

bool KifuBranchTree::removeSubtree(KifuBranchNode* node)
{
    if (node == nullptr || node == m_root.get() || node->parent() == nullptr || nodeAt(node->nodeId()) != node) {
        return false;
    }
    KifuBranchNode* parent = node->parent();
    const int nodeId = node->nodeId();
    forgetSubtree(node);
    m_linesCache.clear();  // ダングリングポインタ防止
    m_lineIndexByLeaf.clear();
    parent->takeChild(node);
    invalidateLineCache();
    notify({Change::Kind::Removed, parent->nodeId(), nodeId});
    return true;
}

int KifuBranchTree::subtreeSize(const KifuBranchNode* node)
{
    if (node == nullptr) return 0;
    int count = 0;
    QList<const KifuBranchNode*> pending{node};
    while (!pending.isEmpty()) {
        const KifuBranchNode* current = pending.takeLast();
        ++count;
        for (int i = 0; i < current->childCount(); ++i) pending.append(current->childAt(i));
    }
    return count;
}

KifuBranchNode* KifuBranchTree::variationHead(KifuBranchNode* node)
{
    for (KifuBranchNode* n = node; n != nullptr && n->parent() != nullptr; n = n->parent()) {
        if (n->parent()->childCount() > 1) return n;
    }
    return nullptr;
}

// ============================================================
// 分岐ツリーデータモデル - 局面SFEN・指し手によるノード検索
// ============================================================

namespace {

/// 手数を除いた局面（盤面・手番・持ち駒。持ち駒の並びは問わない）を比較用キーにする。
/// 盤面・手番・持ち駒の3つの欄が揃っていなければ空文字を返す。
QString positionKey(const QString& sfen)
{
    if (sfen.split(QLatin1Char(' '), Qt::SkipEmptyParts).size() < 3) return QString();
    return SfenUtils::normalizeSfenKey(sfen);
}

/// デフォルト構築された（駒種未設定の）ShogiMove でないか
bool isValidMove(const ShogiMove& move)
{
    return move.isValid();
}

} // namespace

KifuBranchNode* KifuBranchTree::findMatchingChild(KifuBranchNode* parent, const RecordEntry& entry) const
{
    if (parent == nullptr) {
        return nullptr;
    }

    const TerminalType termType = entry.terminal;
    const auto& move = entry.move;
    // 指し手を持たない行（KIF 本譜由来のノードなど）だけ局面で比べる。キーは1回だけ作る
    QString key;
    bool keyMade = false;

    for (int i = 0; i < parent->childCount(); ++i) {
        KifuBranchNode* child = parent->childAt(i);
        if (termType != TerminalType::None) {
            // 終局を宣言する側は必ずしも手番側ではない（反則勝ちなど）。
            if (child->terminalType() == termType && child->terminalSide() == entry.mover
                && child->terminalText() == entry.terminalText) {
                return child;
            }
            continue;
        }

        if (child->isTerminal()) {
            continue;
        }

        // 同じ親から同じ手を指せば同じ局面、違う手なら違う局面なので、両方に指し手があれば手で比べる
        if (isValidMove(move) && isValidMove(child->move())) {
            if (child->move() == move) return child;
            continue;
        }

        // 指し手が欠けていれば、手数を除いた局面で比べる
        if (!keyMade) {
            key = positionKey(entry.sfen);
            keyMade = true;
        }
        if (!key.isEmpty() && key == positionKey(child->sfen())) return child;
    }

    return nullptr;
}
