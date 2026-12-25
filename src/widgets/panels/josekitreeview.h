#ifndef JOSEKITREEVIEW_H
#define JOSEKITREEVIEW_H

/// @file josekitreeview.h
/// @brief 定跡ツリーの図（選択・表示の設定・キー／マウス操作）

#include <QString>

#include "josekitree.h"
#include "josekitreediagram.h"
#include "josekitreerows.h"
#include "josekitreesearch.h"
#include "shogitreegraphicsview.h"

class QMenu;

/**
 * @brief 定跡ツリーの図
 *
 * JosekiTree::Snapshot を左→右に描き、手の選択・表示の設定・キーとマウスの操作を受け持つ。
 * 行の並びと折りたたみは JosekiTreeRows、図形の配置と描画は JosekiTreeDiagram、検索は JosekiTreeSearch、
 * シーン・固定ヘッダ帯・ズーム・スクロール・FontChange・ヒットテストは ShogiTreeGraphicsView が持つ。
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
    SubLabelMode subLabelMode() const { return m_style.subLabelMode; }
    void setCompactLayout(bool compact);
    void setEdgeWeightEnabled(bool enabled);
    void setEvalAccentEnabled(bool enabled);
    void setAutoDepthEnabled(bool enabled);
    bool isAutoDepthEnabled() const { return m_autoDepthEnabled; }

    /// 現在のビュー横幅・ズーム倍率・書体・サブ情報表示から、横幅に収まる展開深さを算出する
    int fittingMaxDepth() const;

    void setZoomPercent(int percent) override;

    void setSearchFilter(const QString &query);
    int searchMatchCount() const { return m_search.matchCount(); }
    void jumpToNextSearchMatch();

    // --- 折りたたみ ---
    void setCollapsed(int nodeId, bool collapsed);
    bool isCollapsed(int nodeId) const { return m_rows.isCollapsed(nodeId); }
    bool isCollapsible(int nodeId) const { return m_rows.isCollapsible(nodeId); }
    void expandAllCollapsed();
    void clearCollapsedState();

    // --- テスト・検証用 ---
    int drawnNodeCount() const { return static_cast<int>(m_diagram.items().size()); }
    int drawnOmittedChipCount() const { return m_diagram.omittedChipCount(); }
    bool isNodeDrawn(int nodeId) const { return m_diagram.itemFor(nodeId) != nullptr; }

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
    void rebuild();
    void showEmptyMessage();
    void applySelection(bool center);
    void showContextMenu(const QPoint &viewportPos, const QPoint &globalPos);
    void notifyFittingMaxDepthIfChanged();

    JosekiTree::Snapshot m_snapshot;
    QString m_rootLabel;
    QString m_emptyMessage;

    JosekiTreeRows m_rows;
    JosekiTreeDiagram m_diagram;
    JosekiTreeSearch m_search;

    int m_selectedNodeId = -1;
    QString m_selectedPathKey;                     ///< 選んでいる手の手順（ツリーを作り直しても選び直す）
    JosekiTreeNodeItem *m_selectedItem = nullptr;  ///< 選んでいる手の図形（隠れていれば nullptr）
    int m_hoveredNodeId = -1;

    JosekiTreeDiagram::Style m_style;
    bool m_compactLayout = true;
    bool m_autoDepthEnabled = true;
    int m_lastNotifiedFittingDepth = -1;
};

#endif // JOSEKITREEVIEW_H
