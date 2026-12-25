/// @file josekitreesearch.cpp
/// @brief 定跡ツリーの図の検索の実装

#include "josekitreesearch.h"

#include "josekitreediagram.h"

#include <utility>

bool JosekiTreeSearch::setQuery(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (m_query == trimmed) return false;
    m_query = trimmed;
    m_cursor = -1;
    return true;
}

void JosekiTreeSearch::apply(const JosekiTree::Snapshot &snapshot, const JosekiTreeDiagram &diagram)
{
    for (JosekiTreeNodeItem *item : diagram.items()) item->setSearchMatch(false);
    m_matches.clear();
    if (m_query.isEmpty()) {
        m_cursor = -1;
        return;
    }
    for (const JosekiTree::Node &node : std::as_const(snapshot.nodes)) {
        if (node.id == 0) continue;
        const bool match = node.label.contains(m_query, Qt::CaseInsensitive)
            || node.tooltipMove.contains(m_query, Qt::CaseInsensitive)
            || node.bookMove.comment.contains(m_query, Qt::CaseInsensitive)
            || node.bookMove.move.contains(m_query, Qt::CaseInsensitive);
        if (!match) continue;
        if (JosekiTreeNodeItem *item = diagram.itemFor(node.id)) {
            item->setSearchMatch(true);
            m_matches.append(node.id);
        }
    }
    if (m_cursor >= m_matches.size()) m_cursor = -1;
}

void JosekiTreeSearch::clearMatches()
{
    m_matches.clear();
    m_cursor = -1;
}

int JosekiTreeSearch::next()
{
    if (m_matches.isEmpty()) return -1;
    m_cursor = (m_cursor + 1) % static_cast<int>(m_matches.size());
    return m_matches.at(m_cursor);
}
