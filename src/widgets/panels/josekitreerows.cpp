/// @file josekitreerows.cpp
/// @brief 定跡ツリーの図の行（変化）の並びと折りたたみの実装

#include "josekitreerows.h"

#include <QPair>

#include <utility>

void JosekiTreeRows::rebuild(const JosekiTree::Snapshot &snapshot, bool compact)
{
    m_rows.clear();
    m_rowOf.clear();
    m_rows.append(Row());
    collectLines(snapshot, 0, 0);
    rebuildLayout(snapshot, compact);
}

void JosekiTreeRows::collectLines(const JosekiTree::Snapshot &snapshot, int nodeId, int row)
{
    int currentId = nodeId;
    QList<int> deferredBranches;
    QList<QPair<int, int>> deferredOmitted;

    while (const JosekiTree::Node *node = snapshot.nodeAt(currentId)) {
        m_rows[row].nodeIds.append(currentId);
        m_rowOf.insert(currentId, row);

        deferredBranches.append(node->children.mid(1));
        if (node->omittedChildCount > 0) deferredOmitted.append(qMakePair(currentId, node->omittedChildCount));
        currentId = node->children.isEmpty() ? -1 : node->children.constFirst();
    }

    for (const int headId : std::as_const(deferredBranches)) {
        const JosekiTree::Node &head = snapshot.nodes.at(headId);
        Row branch;
        branch.parentRow = row;
        branch.startDepth = head.depth;
        branch.headPathKey = head.pathKey;
        const int branchRow = static_cast<int>(m_rows.size());
        m_rows.append(std::move(branch));
        collectLines(snapshot, headId, branchRow);
    }

    for (const auto &[parentId, count] : std::as_const(deferredOmitted)) {
        Row chip;
        chip.parentRow = row;
        chip.startDepth = snapshot.nodes.at(parentId).depth + 1;
        chip.omittedParentId = parentId;
        chip.omittedCount = count;
        m_rows.append(std::move(chip));
    }
}

void JosekiTreeRows::rebuildLayout(const JosekiTree::Snapshot &snapshot, bool compact)
{
    m_layout.rows.clear();
    m_layout.collapsedHeads.clear();
    m_layout.rows.reserve(m_rows.size());

    QSet<QString> validCollapsedKeys;
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        const Row &source = m_rows.at(i);
        BranchTreeLayout::Row row;
        row.parent = source.parentRow;
        row.startPly = (i == 0) ? 1 : qMax(1, source.startDepth);
        if (source.omittedParentId >= 0) {
            row.length = source.startDepth + 1;
        } else {
            row.length = snapshot.nodes.at(source.nodeIds.constLast()).depth + 1;
            if (i > 0) {
                row.headNodeId = source.nodeIds.constFirst();
                if (m_collapsedPathKeys.contains(source.headPathKey)) {
                    m_layout.collapsedHeads.insert(row.headNodeId);
                    validCollapsedKeys.insert(source.headPathKey);
                }
            }
        }
        m_layout.rows.append(row);
    }
    m_collapsedPathKeys = validCollapsedKeys;
    m_layout.assignLanes(compact);
}

int JosekiTreeRows::setCollapsed(int nodeId, bool collapsed)
{
    const int row = rowOf(nodeId);
    if (!m_layout.setCollapsed(row, collapsed)) return -1;
    if (collapsed) m_collapsedPathKeys.insert(m_rows.at(row).headPathKey);
    else m_collapsedPathKeys.remove(m_rows.at(row).headPathKey);
    return m_layout.rows.at(row).headNodeId;
}

bool JosekiTreeRows::reveal(int nodeId, int depth)
{
    const int row = rowOf(nodeId);
    if (row < 0 || !m_layout.reveal(row, depth)) return false;
    m_collapsedPathKeys.clear();
    for (qsizetype i = 1; i < m_rows.size(); ++i) {
        if (m_layout.isCollapsed(static_cast<int>(i))) m_collapsedPathKeys.insert(m_rows.at(i).headPathKey);
    }
    return true;
}

bool JosekiTreeRows::expandAll()
{
    const bool remembered = !m_collapsedPathKeys.isEmpty() || hasCollapsed();
    m_collapsedPathKeys.clear();
    m_layout.expandAll();
    return remembered;
}
