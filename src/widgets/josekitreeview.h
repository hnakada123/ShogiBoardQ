#ifndef JOSEKITREEVIEW_H
#define JOSEKITREEVIEW_H

/// @file josekitreeview.h
/// @brief 定跡ツリーの図（QGraphicsView ベースの描画・強調・検索・キー／マウス操作）

#include <QGraphicsView>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include "branchtreelayout.h"
#include "josekitree.h"
#include "josekitreenodeitem.h"

class QGraphicsPathItem;
class QGraphicsRectItem;
class QGraphicsSimpleTextItem;
class QMenu;

/**
 * @brief 定跡ツリーの図
 *
 * JosekiTree::Snapshot を既存の BranchTreeLayout を使って左→右（横＝深さ、縦＝段）に配置・描画する。
 * - シングルクリック: ノードを選択（ミニ盤面・詳細表示を更新。棋譜は変えない）
 * - 省略チップ（「…他N手」）のクリック: その局面の省略手をすべて表示する要求を出す
 * - ダブルクリック / Enter: 折りたたみ先頭なら展開、未展開の先端なら追加展開、展開済みなら着手・棋譜反映
 * - ホバー: 合流ノードと合流元の双方を同時強調
 * - 検索: 表示中ノードの指し手・コメント一致を強調し、次候補へジャンプ
 */
class JosekiTreeView : public QGraphicsView
{
    Q_OBJECT

public:
    using SubLabelMode = JosekiTreeNodeItem::SubLabelMode;

    explicit JosekiTreeView(QWidget *parent = nullptr);
    ~JosekiTreeView() override;

    /// 表示するスナップショットを入れ替える（選択可能な場合は同じ pathKey を維持する）
    void setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                     const QString &emptyMessage = QString());
    const JosekiTree::Snapshot &snapshot() const { return m_snapshot; }

    /// 選択中のノード（無ければ -1）
    int selectedNodeId() const { return m_selectedNodeId; }
    /// ノードを選択し、必要なら中央へスクロールする
    void selectNode(int nodeId, bool center = false, bool emitSignal = true);
    /// 指定ノードへジャンプして選択する（合流先ジャンプ等）
    void jumpToNode(int nodeId);

    // --- 表示設定 ---
    void setSubLabelMode(SubLabelMode mode);
    SubLabelMode subLabelMode() const { return m_subLabelMode; }

    void setCompactLayout(bool compact);
    bool isCompactLayout() const { return m_compactLayout; }

    void setEdgeWeightEnabled(bool enabled);
    bool isEdgeWeightEnabled() const { return m_edgeWeightEnabled; }

    void setEvalAccentEnabled(bool enabled);
    bool isEvalAccentEnabled() const { return m_evalAccentEnabled; }

    void setZoomPercent(int percent);
    int zoomPercent() const { return m_zoomPercent; }

    /// 表示中ノードの検索（指し手表記またはコメントの部分一致）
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
    /// ノードを選択した（シングルクリック・矢印キー・初期選択）
    void nodeSelected(int nodeId);
    /// 展開済みノードを確定した（ダブルクリック・Enter：棋譜へ反映して移動／対局中着手）
    void nodeActivated(int nodeId);
    /// 未展開の先端ノードをさらに展開する要求（ダブルクリック・Enter）
    void expandBranchRequested(int nodeId);
    /// 「…他N手」チップをクリックした（parentNodeId の省略手をすべて表示する要求）
    void showAllMovesRequested(int parentNodeId);
    /// ノード右クリックメニューを表示する直前に通知（同期接続：コントローラが操作項目を足す）
    void nodeContextMenuAboutToShow(int nodeId, QMenu *menu);
    /// ビュー内の表示設定がコンテキストメニューから変わった
    void viewOptionsChanged();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    struct VisualRow {
        QList<int> nodeIds;           ///< この行のノード列（通常行）
        int parentRow = -1;
        int startDepth = 0;           ///< 描画開始の相対深さ
        int omittedParentId = -1;     ///< >= 0 なら省略チップ行
        int omittedCount = 0;
    };

    void rebuild();
    void buildVisualRows();
    void collectLinesDfs(int nodeId, int rowIdx, int startDepth);
    void syncLayoutFromVisualRows();
    void drawSceneContents();
    JosekiTreeNodeItem *addTreeNode(int row, const JosekiTree::Node &node);
    JosekiTreeNodeItem *addOmittedChip(int row, int parentNodeId, int depth, int omittedCount);
    void addEdge(const JosekiTreeNodeItem *from, const JosekiTreeNodeItem *to,
                 const JosekiTree::Node *toNode, bool omitted);
    void addDepthHeaderLabel(int depth);
    void updateSceneRect();
    void updateStickyHeader();
    void applyZoom();
    qreal columnX(int depth) const;
    qreal laneY(int lane) const;
    qreal rowStepY() const;

    void applySelection(bool center);
    void scrollToNode(const JosekiTreeNodeItem *item, bool center);
    void scrollToSelectedNode();
    void updateTranspositionHover(int hoveredNodeId);
    void clearTranspositionHover();
    void applySearchHighlights();

    JosekiTreeNodeItem *nodeItemAt(const QPoint &viewportPos) const;
    const JosekiTreeNodeItem *keyTarget(int key) const;
    void showContextMenu(const QPoint &viewportPos, const QPoint &globalPos);
    int rowOf(int nodeId) const { return m_rowOf.value(nodeId, -1); }

    QGraphicsScene *m_scene = nullptr;
    QGraphicsRectItem *m_headerBand = nullptr;

    JosekiTree::Snapshot m_snapshot;
    QString m_rootLabel;
    QString m_emptyMessage;

    QList<VisualRow> m_visualRows;
    BranchTreeLayout m_layout;
    QSet<QString> m_collapsedPathKeys;
    QHash<int, int> m_rowOf;
    QHash<int, JosekiTreeNodeItem *> m_items;
    QList<JosekiTreeNodeItem *> m_omittedChips;
    QHash<int, QList<int>> m_transpositionSources;   ///< targetId → 合流ノード ID 一覧
    QList<int> m_highlightedTranspositions;
    QHash<int, QGraphicsSimpleTextItem *> m_depthLabels;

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
    int m_zoomPercent = 100;
    bool m_rebuilding = false;
};

#endif // JOSEKITREEVIEW_H
