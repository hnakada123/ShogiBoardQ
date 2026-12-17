#ifndef BRANCHTREEVIEW_H
#define BRANCHTREEVIEW_H

/// @file branchtreeview.h
/// @brief 分岐ツリーの図（ドックの中身。描画・強調・キーとマウスの操作）

#include <QHash>
#include <QList>
#include <QPointer>

#include "branchtreelayout.h"
#include "shogitreegraphicsview.h"

struct BranchLine;
class BranchNodeItem;
class KifuBranchNode;
class KifuBranchTree;
class QGraphicsPathItem;
class QMenu;

/**
 * @brief 分岐ツリーの図
 *
 * 棋譜の分岐構造は KifuBranchTree を読むだけで、自分では手順や局面を持たない。ツリーの変更の知らせ
 * （nodeAppended など）を受けて描き直す。手順の末尾に1手足しただけならその手だけを描き足す。
 */
class BranchTreeView : public ShogiTreeGraphicsView
{
    Q_OBJECT

public:
    explicit BranchTreeView(QWidget* parent = nullptr);
    ~BranchTreeView() override;

    void setTree(KifuBranchTree* tree);
    KifuBranchTree* tree() const;

    void setCurrentNode(int nodeId, bool center = false);
    int currentNodeId() const;

    void setClickEnabled(bool enabled) { m_clickEnabled = enabled; }

    // --- 表示設定 ---
    void setCompactLayout(bool compact);
    void setZoomPercent(int percent) override;

    void setCollapsed(int nodeId, bool collapsed);
    bool isCollapsed(int nodeId) const;
    bool isCollapsible(int nodeId) const;
    void expandAll();

    // --- 描いた結果（テスト・自動化用） ---
    bool isDrawn(int nodeId) const { return m_items.contains(nodeId); }
    int laneOf(int nodeId) const;
    int rebuildCount() const { return m_rebuildCount; }

public slots:
    void refreshNode(int nodeId);

signals:
    void nodeActivated(int nodeId);
    void nodeContextMenuAboutToShow(int nodeId, QMenu* menu);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void scrollToFocusItem() override;
    void rebuildForFontChange() override;
    void drawStickyHeaderLabels(QPainter* painter, const QRectF& visibleRect, qreal headerTop) override;

private:
    void onNodeAppended(int parentId, int nodeId);
    void onStructureChanged();

    void syncRowsFromTree(const QList<BranchLine>& lines);
    bool appendNode(const KifuBranchNode* node);

    void rebuild();
    BranchNodeItem* addNode(int row, const KifuBranchNode* node, int collapsedHiddenCount = -1);
    void addEdge(const BranchNodeItem* from, const BranchNodeItem* to);
    void updateSceneRect();
    qreal laneY(int lane) const;
    int maxDrawnPly() const { return m_maxDrawnPly; }

    void applyCurrent(bool center);
    void highlightPathTo(const KifuBranchNode* node);

    const BranchNodeItem* keyTarget(int key) const;
    void activate(int nodeId);
    void showContextMenu(const QPoint& viewportPos, const QPoint& globalPos);
    int rowOf(int nodeId) const { return m_rowOf.value(nodeId, -1); }

    QPointer<KifuBranchTree> m_tree;
    BranchTreeLayout m_layout;
    QHash<int, int> m_rowOf;
    QHash<int, BranchNodeItem*> m_items;
    QHash<int, QGraphicsPathItem*> m_edgeInto;
    QList<QGraphicsPathItem*> m_highlightedEdges;
    int m_maxDrawnPly = 0;
    qreal m_columnSpacing = 110.0;
    int m_currentNodeId = -1;
    BranchNodeItem* m_currentItem = nullptr;
    bool m_clickEnabled = true;
    bool m_compactLayout = true;
    int m_rebuildCount = 0;
};

#endif // BRANCHTREEVIEW_H
