#ifndef JOSEKITREEDIAGRAM_H
#define JOSEKITREEDIAGRAM_H

/// @file josekitreediagram.h
/// @brief 定跡ツリーの図形（手・「…他N手」・枝）の配置の寸法と描画

#include <QColor>
#include <QHash>
#include <QList>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include "josekitree.h"
#include "josekitreenodeitem.h"

class JosekiTreeRows;
class QGraphicsScene;
class QPainter;

/**
 * @brief 定跡ツリーの図形をシーンに作り、ノード ID から引けるようにする
 *
 * 図形はシーンが所有する。どの手を選んでいるか・何を検索しているかは持たない（JosekiTreeView・JosekiTreeSearch）。
 */
class JosekiTreeDiagram
{
public:
    using SubLabelMode = JosekiTreeNodeItem::SubLabelMode;

    /// 図の見せ方
    struct Style {
        SubLabelMode subLabelMode = SubLabelMode::RatioAndValue;  ///< 2行目に出すもの
        bool edgeWeightEnabled = true;                            ///< 出現比率を枝の太さに反映するか
        bool evalAccentEnabled = true;                            ///< 評価値の色バーを出すか
    };

    explicit JosekiTreeDiagram(QGraphicsScene *scene) : m_scene(scene) {}

    /// 図形の覚えを捨てる（シーンを空にしたら呼ぶ）
    void clear();
    /// 書体と中身から寸法を決める（draw の前に呼ぶ）
    void measure(const JosekiTree::Snapshot &snapshot, const QString &rootText, SubLabelMode mode);
    /// 図形を作る。textColor は枠の外のバッジの文字色
    void draw(const JosekiTree::Snapshot &snapshot, const JosekiTreeRows &rows, const QString &rootText,
              const Style &style, const QColor &textColor);

    qreal headerHeight() const { return m_metrics.headerHeight; }
    /// 図と見出しの全体が入る大きさ
    QSizeF sceneSize(int rootPly, int laneCount) const;
    /// 見出し帯の「N手目」を、見えている列だけ描く
    void drawHeaderLabels(QPainter *painter, const QRectF &visibleRect, qreal headerTop, int rootPly,
                          const QColor &textColor) const;
    /// 幅 sceneWidth に収まる展開の深さの見積もり
    static int fittingMaxDepth(qreal sceneWidth, SubLabelMode mode);

    /// 描いた手の図形（折りたたみで隠れているなど、描いていなければ nullptr）
    JosekiTreeNodeItem *itemFor(int nodeId) const { return m_items.value(nodeId, nullptr); }
    const QHash<int, JosekiTreeNodeItem *> &items() const { return m_items; }
    int omittedChipCount() const { return static_cast<int>(m_omittedChips.size()); }
    /// 矢印・Home・End のキーで current から移る先（無ければ nullptr）
    const JosekiTreeNodeItem *neighbor(const JosekiTreeNodeItem *current, int key,
                                       const JosekiTree::Snapshot &snapshot, const JosekiTreeRows &rows) const;

    /// nodeId と同じ局面に合流する手をまとめて強調する（合流が無ければ強調を消すだけ）
    void highlightTranspositions(const JosekiTree::Snapshot &snapshot, int nodeId);
    void clearTranspositionHighlight();

private:
    /// 配置の寸法（measure が決める）
    struct Metrics {
        qreal rootCenterX = 86.0;
        qreal columnSpacing = 118.0;
        qreal headerHeight = 22.0;
        qreal baseY = 48.0;
        qreal rowStepY = 64.0;
    };

    qreal columnX(int depth) const { return m_metrics.rootCenterX + static_cast<qreal>(depth) * m_metrics.columnSpacing; }
    qreal laneY(int lane) const { return m_metrics.baseY + static_cast<qreal>(qMax(0, lane)) * m_metrics.rowStepY; }
    JosekiTreeNodeItem *addOmittedChip(const JosekiTreeRows &rows, int row, int rootPly);
    void addEdge(const JosekiTreeNodeItem *from, const JosekiTreeNodeItem *to, const JosekiTree::Node *toNode,
                 bool weightEnabled);

    QGraphicsScene *m_scene = nullptr;
    Metrics m_metrics;
    QHash<int, JosekiTreeNodeItem *> m_items;         ///< ノード ID → 図形
    QList<JosekiTreeNodeItem *> m_omittedChips;       ///< 「…他N手」の図形
    int m_maxDepthDrawn = 0;
    QHash<int, QList<int>> m_transpositionSources;    ///< 合流先のノード ID → 合流する手
    QList<int> m_highlightedTranspositions;
};

#endif // JOSEKITREEDIAGRAM_H
