/// @file branchtreelayout.cpp
/// @brief 分岐ツリーの行（変化）の折りたたみと段の割り当ての実装

#include "branchtreelayout.h"

#include <QPair>
#include <QtGlobal>

#include <algorithm>

bool BranchTreeLayout::isCollapsed(int row) const
{
    if (row < 1 || row >= rows.size()) return false;
    const int head = rows.at(row).headNodeId;
    return head >= 0 && collapsedHeads.contains(head);
}

bool BranchTreeLayout::isCollapsible(int row) const
{
    if (row < 1 || row >= rows.size()) return false;
    const Row& rv = rows.at(row);
    if (rv.headNodeId < 0) return false;
    if (rv.length - 1 > qMax(1, rv.startPly)) return true;
    for (qsizetype r = 1; r < rows.size(); ++r) {
        if (rows.at(r).parent == row) return true;
    }
    return false;
}

bool BranchTreeLayout::setCollapsed(int row, bool collapsed)
{
    if (row < 1 || row >= rows.size()) return false;
    const int head = rows.at(row).headNodeId;
    if (head < 0 || collapsed == collapsedHeads.contains(head)) return false;
    if (collapsed) collapsedHeads.insert(head);
    else collapsedHeads.remove(head);
    return true;
}

bool BranchTreeLayout::expandAll()
{
    if (collapsedHeads.isEmpty()) return false;
    collapsedHeads.clear();
    return true;
}

bool BranchTreeLayout::isHidden(int row) const
{
    // 祖先の変化が折りたたまれていれば隠す（循環に備えて回数を制限する）
    int current = (row >= 0 && row < rows.size()) ? rows.at(row).parent : -1;
    for (int guard = 0; current >= 1 && current < rows.size() && guard < rows.size(); ++guard) {
        if (isCollapsed(current)) return true;
        current = rows.at(current).parent;
    }
    return false;
}

int BranchTreeLayout::lastVisiblePly(int row) const
{
    if (row < 0 || row >= rows.size()) return -1;
    const Row& rv = rows.at(row);
    const int last = rv.length - 1;
    if (row >= 1 && isCollapsed(row)) return qMin(last, qMax(1, rv.startPly));
    return last;
}

int BranchTreeLayout::hiddenNodeCount(int row) const
{
    if (!isCollapsed(row)) return 0;
    const auto ownMoves = [this](int r) {
        const Row& rv = rows.at(r);
        return qMax(0, rv.length - qMax(1, rv.startPly));
    };
    int count = qMax(0, ownMoves(row) - 1);
    // 先の変化（この行を祖先に持つ行）の手も数える
    for (qsizetype r = 1; r < rows.size(); ++r) {
        int p = rows.at(r).parent;
        for (int guard = 0; p >= 1 && guard < rows.size(); ++guard) {
            if (p == row) {
                count += ownMoves(static_cast<int>(r));
                break;
            }
            p = rows.at(p).parent;
        }
    }
    return count;
}

QList<int> BranchTreeLayout::computeHiddenNodeCounts() const
{
    const qsizetype n = rows.size();
    QList<int> result(n, 0);
    if (n <= 1 || collapsedHeads.isEmpty()) return result;

    // 各行の配下（自身を除く子孫行）の合計手数をボトムアップで集計する
    QList<int> descendantMoves(n, 0);
    bool allParentsBefore = true;
    for (qsizetype r = 1; r < n; ++r) {
        if (rows.at(r).parent >= r) {
            allParentsBefore = false;
            break;
        }
    }
    if (!allParentsBefore) {
        for (qsizetype r = 1; r < n; ++r) {
            const int row = static_cast<int>(r);
            if (isCollapsed(row)) result[r] = hiddenNodeCount(row);
        }
        return result;
    }

    const auto ownMoves = [this](qsizetype r) {
        const Row& rv = rows.at(r);
        return qMax(0, rv.length - qMax(1, rv.startPly));
    };
    for (qsizetype r = n - 1; r >= 1; --r) {
        const int row = static_cast<int>(r);
        const int own = ownMoves(r);
        if (isCollapsed(row)) {
            result[r] = qMax(0, own - 1) + descendantMoves.at(r);
        }
        const int parent = rows.at(r).parent;
        if (parent >= 1 && parent < r) {
            descendantMoves[parent] += own + descendantMoves.at(r);
        }
    }
    return result;
}

bool BranchTreeLayout::reveal(int row, int ply)
{
    if (row < 1 || row >= rows.size()) return false;
    bool changed = false;
    // 自身が折りたたまれていて先頭より後の手を表示する場合
    if (isCollapsed(row) && ply > qMax(1, rows.at(row).startPly)) {
        collapsedHeads.remove(rows.at(row).headNodeId);
        changed = true;
    }
    // 祖先の変化の折りたたみ
    int current = rows.at(row).parent;
    for (int guard = 0; current >= 1 && current < rows.size() && guard < rows.size(); ++guard) {
        if (isCollapsed(current)) {
            collapsedHeads.remove(rows.at(current).headNodeId);
            changed = true;
        }
        current = rows.at(current).parent;
    }
    return changed;
}

int BranchTreeLayout::parentRow(int row) const
{
    if (row < 1 || row >= rows.size()) return 0;
    const int p = rows.at(row).parent;
    return (p >= 0 && p < rows.size()) ? p : 0;
}

int BranchTreeLayout::laneForRow(int row) const
{
    return (row >= 0 && row < m_rowLane.size()) ? m_rowLane.at(row) : -1;
}

void BranchTreeLayout::assignLanes(bool compact)
{
    m_rowLane = QList<int>(rows.size(), -1);
    m_laneCount = 1;
    if (rows.isEmpty()) return;
    // 詰める配置は、変化ごとに既存の全部の段を調べる。変化が多いと変化の数の二乗の時間で
    // GUI を止めるので、1変化1段にする（セキュリティ監査 V6）
    if (rows.size() > kMaxCompactRows) compact = false;

    m_rowLane[0] = 0;
    // 祖先が折りたたまれているかは親の行から決まる（親は必ず前の行）。行ごとに祖先をたどらない
    QList<bool> hiddenRows(rows.size(), false);
    // 段ごとに使用中の手数の区間 [開始, 終了]（昇順・非重複）と最大終了手数
    QList<QList<QPair<int, int>>> occupied;
    QList<int> laneMaxEnd;
    const int mainEnd = qMax(0, lastVisiblePly(0));
    occupied.append({qMakePair(0, mainEnd)});
    laneMaxEnd.append(mainEnd);

    int sequentialLane = 0;
    for (qsizetype row = 1; row < rows.size(); ++row) {
        const int r = static_cast<int>(row);
        const int parent = rows.at(r).parent;
        if (parent >= 1 && parent < r) hiddenRows[r] = hiddenRows.at(parent) || isCollapsed(parent);
        else hiddenRows[r] = isHidden(r);
        if (hiddenRows.at(r)) continue;
        const int startPly = qMax(1, rows.at(r).startPly);
        const int endPly = lastVisiblePly(r);
        if (endPly < startPly) continue;

        int lane = 0;
        qsizetype insertPos = -1;
        if (!compact) {
            lane = ++sequentialLane;
        } else {
            // 親の手順より下で、手数の区間が他の変化と重ならない最初の段に置く。
            // 隣り合う手数に別の変化があると続いた手順に見えるため、1列空ける
            const int parentLane = qMax(0, laneForRow(parentRow(r)));
            lane = parentLane + 1;
            for (;; ++lane) {
                if (lane >= occupied.size()) break;
                // 高速経路: この段の最大終了手数より後なら O(1) で非重複確定
                if (startPly > laneMaxEnd.at(lane) + 1) {
                    insertPos = occupied.at(lane).size();
                    break;
                }
                // 昇順非重複区間列に対する二分探索で隣接2区間のみ検査する（O(log K)）
                const auto& intervals = occupied.at(lane);
                const auto it = std::lower_bound(
                    intervals.cbegin(), intervals.cend(), startPly,
                    [](const QPair<int, int>& iv, int key) { return iv.first < key; });
                bool overlaps = false;
                if (it != intervals.cend() && it->first <= endPly + 1) overlaps = true;
                if (!overlaps && it != intervals.cbegin()) {
                    const auto prev = std::prev(it);
                    if (startPly <= prev->second + 1) overlaps = true;
                }
                if (!overlaps) {
                    insertPos = std::distance(intervals.cbegin(), it);
                    break;
                }
            }
        }
        while (occupied.size() <= lane) {
            occupied.append(QList<QPair<int, int>>());
            laneMaxEnd.append(-2);
        }
        if (insertPos < 0 || insertPos >= occupied[lane].size()) {
            occupied[lane].append(qMakePair(startPly, endPly));
        } else {
            occupied[lane].insert(insertPos, qMakePair(startPly, endPly));
        }
        if (endPly > laneMaxEnd[lane]) laneMaxEnd[lane] = endPly;
        m_rowLane[r] = lane;
        m_laneCount = qMax(m_laneCount, lane + 1);
    }
}
