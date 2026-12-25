#ifndef JOSEKITREEROWS_H
#define JOSEKITREEROWS_H

/// @file josekitreerows.h
/// @brief 定跡ツリーの図の行（変化）の並びと折りたたみ（描画に依存しない値型）

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include "branchtreelayout.h"
#include "josekitree.h"

/**
 * @brief 定跡ツリーのノードを行（1本の変化・「…他N手」）に分け、折りたたみと段を決める
 *
 * 段の割り当ては分岐ツリーと同じ BranchTreeLayout。折りたたみは指し手の手順（pathKey）で覚えるので、
 * ツリーを作り直して（rebuild）ノード ID が変わっても保たれる。
 */
class JosekiTreeRows
{
public:
    struct Row {
        QList<int> nodeIds;        ///< この行に並べるノード（「…他N手」の行は空）
        int parentRow = -1;        ///< 分岐元の行
        int startDepth = 0;        ///< この行に描く最初の深さ
        QString headPathKey;       ///< 変化の先頭の手の手順（本譜・「…他N手」の行は空）
        int omittedParentId = -1;  ///< 「…他N手」の行なら、省略された手の親ノード
        int omittedCount = 0;      ///< 省略された手の数
    };

    /// 行を作り直す（空でない snapshot だけを渡す）。もう無い変化の折りたたみは忘れる
    void rebuild(const JosekiTree::Snapshot &snapshot, bool compact);

    const QList<Row> &rows() const { return m_rows; }
    const BranchTreeLayout &layout() const { return m_layout; }

    bool isCollapsed(int nodeId) const { return m_layout.isCollapsed(rowOf(nodeId)); }
    bool isCollapsible(int nodeId) const { return m_layout.isCollapsible(rowOf(nodeId)); }
    bool hasCollapsed() const { return !m_layout.collapsedHeads.isEmpty(); }

    /// nodeId の変化の折りたたみを変える。変わったら変化の先頭のノード ID、変わらなければ -1
    int setCollapsed(int nodeId, bool collapsed);
    /// nodeId（深さ depth）が隠れていれば折りたたみを解除する。解除したら true
    bool reveal(int nodeId, int depth);
    /// すべて展開する。折りたたみを覚えていなければ false
    bool expandAll();

private:
    int rowOf(int nodeId) const { return m_rowOf.value(nodeId, -1); }
    void collectLines(const JosekiTree::Snapshot &snapshot, int nodeId, int row);
    void rebuildLayout(const JosekiTree::Snapshot &snapshot, bool compact);

    QList<Row> m_rows;
    BranchTreeLayout m_layout;
    QHash<int, int> m_rowOf;            ///< ノード ID → 行
    QSet<QString> m_collapsedPathKeys;  ///< 折りたたんだ変化の先頭の手の手順
};

#endif // JOSEKITREEROWS_H
