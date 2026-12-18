#ifndef JOSEKITREEVIEW_H
#define JOSEKITREEVIEW_H

/// @file josekitreeview.h
/// @brief 定跡ツリーの図（ShogiTreeGraphicsView ベースの描画・強調・検索・キー／マウス操作）

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include "branchtreelayout.h"
#include "josekitree.h"
#include "josekitreenodeitem.h"
#include "shogitreegraphicsview.h"

class QFontMetrics;
class QMenu;

/**
 * @brief 定跡ツリーの図
 *
 * JosekiTree::Snapshot を BranchTreeLayout で左→右に配置・描画する。
 * シーン・固定ヘッダ帯・ズーム・スクロール・FontChange・ヒットテストは ShogiTreeGraphicsView を共用。
 */
class JosekiTreeView : public ShogiTreeGraphicsView
{
    Q_OBJECT

public:
    using SubLabelMode = JosekiTreeNodeItem::SubLabelMode;

    explicit JosekiTreeView(QWidget *parent = nullptr);
    ~JosekiTreeView() override;

    void setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                     const QString &emptyMessage = QString());
    const JosekiTree::Snapshot &snapshot() const { return m_snapshot; }

    int selectedNodeId() const { return m_selectedNodeId; }
    void selectNode(int nodeId, bool center = false, bool emitSignal = true);
    void jumpToNode(int nodeId);
    /// 次回 setSnapshot 時に前回の選択パスを引き継がず起点ノードを選択する
    void resetSelectionKey();

    // --- 表示設定 ---
    void setSubLabelMode(SubLabelMode mode);
    SubLabelMode subLabelMode() const { return m_subLabelMode; }
    void setCompactLayout(bool compact);
    void setEdgeWeightEnabled(bool enabled);
    void setEvalAccentEnabled(bool enabled);
    void setAutoDepthEnabled(bool enabled);
    bool isAutoDepthEnabled() const { return m_autoDepthEnabled; }

    /// 現在のビュー横幅・ズーム倍率・書体・サブ情報表示から、横幅に収まる展開深さを算出する
    int fittingMaxDepth() const;

    void setZoomPercent(int percent) override;

    void setSearchFilter(const QString &query);
    int searchMatchCount() const { return static_cast<int>(m_searchMatches.size()); }
    void jumpToNextSearchMatch();

    // --- 折りたたみ ---
    void setCollapsed(int nodeId, bool collapsed);
    bool isCollapsed(int nodeId) const;
    bool isCollapsible(int nodeId) const;
    void expandAllCollapsed();
    void clearCollapsedState();

    // --- テスト・検証用 ---
    int drawnNodeCount() const { return static_cast<int>(m_items.size()); }
    int drawnOmittedChipCount() const { return static_cast<int>(m_omittedChips.size()); }
    bool isNodeDrawn(int nodeId) const { return m_items.contains(nodeId); }

signals:
    void nodeSelected(int nodeId);
    void nodeActivated(int nodeId);
    void expandBranchRequested(int nodeId);
    void showAllMovesRequested(int parentNodeId);
    void nodeContextMenuAboutToShow(int nodeId, QMenu *menu);
    void fittingMaxDepthChanged(int maxDepth);
    void autoDepthToggled(bool enabled);

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void scrollToFocusItem() override;
    void rebuildForFontChange() override;
    void drawStickyHeaderLabels(QPainter *painter, const QRectF &visibleRect, qreal headerTop) override;

private:
    struct VisualRow {
        QList<int> nodeIds;
        int parentRow = -1;
        int startDepth = 0;
        int omittedParentId = -1;
        int omittedCount = 0;
    };

    void rebuild();
    void buildVisualRows();
    void collectLinesDfs(int nodeId, int rowIdx, int startDepth);
    void syncLayoutFromVisualRows();
    void drawSceneContents(const QList<int> &hiddenCounts);
    JosekiTreeNodeItem *addTreeNode(int row, const JosekiTree::Node &node, int collapsedHiddenCount);
    JosekiTreeNodeItem *addOmittedChip(int row, int parentNodeId, int depth, int omittedCount);
    void addEdge(const JosekiTreeNodeItem *from, const JosekiTreeNodeItem *to,
                 const JosekiTree::Node *toNode, bool omitted);
    void updateSceneRect();
    qreal columnX(int depth) const;
    qreal laneY(int lane) const;
    qreal rowStepY() const;

    void applySelection(bool center);
    void updateTranspositionHover(int hoveredNodeId);
    void clearTranspositionHover();
    void applySearchHighlights();

    const JosekiTreeNodeItem *keyTarget(int key) const;
    void showContextMenu(const QPoint &viewportPos, const QPoint &globalPos);
    void notifyFittingMaxDepthIfChanged();
    int rowOf(int nodeId) const { return m_rowOf.value(nodeId, -1); }

    JosekiTree::Snapshot m_snapshot;
    QString m_rootLabel;
    QString m_emptyMessage;

    QList<VisualRow> m_visualRows;
    BranchTreeLayout m_layout;
    QSet<QString> m_collapsedPathKeys;
    QHash<int, int> m_rowOf;
    QHash<int, JosekiTreeNodeItem *> m_items;
    QList<JosekiTreeNodeItem *> m_omittedChips;
    QHash<int, QList<int>> m_transpositionSources;
    QList<int> m_highlightedTranspositions;
    int m_maxDepthDrawn = 0;
    int m_hoveredNodeId = -1;

    QString m_searchQuery;
    QList<int> m_searchMatches;
    int m_searchCursor = -1;

    qreal m_rootCenterX = 86.0;
    qreal m_columnSpacing = 118.0;
    qreal m_headerHeight = 22.0;
    qreal m_baseY = 48.0;
    qreal m_rowStepY = 64.0;
    int m_selectedNodeId = -1;
    QString m_selectedPathKey;
    JosekiTreeNodeItem *m_selectedItem = nullptr;

    SubLabelMode m_subLabelMode = SubLabelMode::RatioAndValue;
    bool m_compactLayout = true;
    bool m_edgeWeightEnabled = true;
    bool m_evalAccentEnabled = true;
    bool m_autoDepthEnabled = true;
    int m_lastNotifiedFittingDepth = -1;
};

#endif // JOSEKITREEVIEW_H
