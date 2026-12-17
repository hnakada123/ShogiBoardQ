#ifndef JOSEKITREENODEITEM_H
#define JOSEKITREENODEITEM_H

/// @file josekitreenodeitem.h
/// @brief 定跡ツリーの図の1手（ルート局面・省略チップを含む）の図形と見た目生成ヘルパ

#include <QColor>
#include <QFont>
#include <QGraphicsPathItem>
#include <QPen>
#include <QString>
#include <optional>

#include "josekitree.h"

class QFontMetrics;

/**
 * @brief 定跡ツリーの1ノード図形
 *
 * 1行目（指し手）＋任意の2行目（比率・評価値・深さ・出現頻度）、左端の評価値カラーアクセント、
 * 右上のコメント印、合流（⇄）／循環（↻）バッジ、未展開／折りたたみバッジを描画する。
 * 省略された兄弟手を表すプレースホルダチップ（isOmittedChip）としても使う。
 */
class JosekiTreeNodeItem : public QGraphicsPathItem
{
public:
    enum { Type = UserType + 0x521 };

    enum class SubLabelMode {
        None = 0,          ///< 1行コンパクト表示
        RatioAndValue = 1, ///< 比率と評価値
        ValueAndDepth = 2, ///< 評価値と深さ
        Frequency = 3,     ///< 出現頻度
    };

    struct Content {
        QString label;                     ///< 1行目の文字（指し手・ルート名・省略表示）
        QString subLabel;                  ///< 2行目のサブ情報（空なら1行表示）
        QString tooltip;                   ///< ツールチップ全文（HTMLエスケープ済み plainToolTip 形式）
        QFont labelFont;                   ///< 1行目の書体
        QFont subFont;                     ///< 2行目の書体
        QColor fill;                       ///< 枠の背景色
        std::optional<QColor> evalAccent;  ///< 左端の評価値カラーバー（無ければ描かない）
        bool isRoot = false;               ///< ルート局面か
        bool isOmittedChip = false;        ///< 「…他N手」のプレースホルダか
        bool isTransposition = false;      ///< 合流ノードか
        bool isCycle = false;              ///< 循環ノードか
        bool hasComment = false;           ///< コメント印を付けるか
        bool hasContinuation = false;      ///< 展開可能な続きがあるか
        QString rightBadge;                ///< 枠の右外に出すバッジ（例: "▸", "▸ +5"）
        QColor badgeTextColor;             ///< バッジ文字色
    };

    JosekiTreeNodeItem(int nodeId, int parentNodeId, int row, int ply, const Content &content, const QPointF &center);

    int type() const override { return Type; }

    int nodeId() const { return m_nodeId; }
    int parentNodeId() const { return m_parentNodeId; }
    int row() const { return m_row; }
    int ply() const { return m_ply; }
    bool isOmittedChip() const { return m_isOmittedChip; }
    QRectF frame() const { return mapRectToScene(m_frame); }

    /// 選択中のノードとして目立たせるか
    void setSelectedNode(bool selected);

    /// 合流関係（ホバー中の合流ノードおよびその合流元）を強調するか
    void setTranspositionHighlight(bool highlighted);

    /// 検索一致ノードを強調するか
    void setSearchMatch(bool matched);

    // --- 見た目生成ヘルパ（JosekiTreeView から利用） ---
    static QFont baseFont(int pointSize);
    static QFont labelFont(bool isMove);
    static QFont subFont();
    static QString formatSubLabel(const JosekiTree::Node &node, SubLabelMode mode);
    static std::optional<QColor> evalAccentColor(const JosekiTree::Node &node);
    static QString buildTooltip(const JosekiTree::Snapshot &snapshot, const JosekiTree::Node &node);
    static QPen edgePenFor(const JosekiTree::Node *toNode, bool omitted, bool weightEnabled);
    static qreal estimatedWidth(const QString &label, const QString &subLabel, bool isRoot, bool hasEvalAccent);
    static qreal estimatedHeight(bool twoLine);
    /// 列の間隔の下限。hasCornerMark は合流・循環の印を右下に置く手（印の幅だけ枠が広がる）
    static qreal requiredColumnSpacing(const QString &label, const QString &subLabel, bool isMove,
                                       bool hasCornerMark = false);
    /// 事前に構築した QFontMetrics を再利用して列間隔下限を計算する
    static qreal requiredColumnSpacing(const QString &label, const QString &subLabel,
                                       const QFontMetrics &labelMetrics, const QFontMetrics &subMetrics,
                                       qreal cornerMarkPad);
    static qreal cornerMarkPadding(const QFont &subFont);

private:
    void buildDecorations(const Content &content);
    void applyStyle();

    int m_nodeId = -1;
    int m_parentNodeId = -1;
    int m_row = 0;
    int m_ply = 0;
    bool m_isOmittedChip = false;
    bool m_selected = false;
    bool m_transpositionHighlighted = false;
    bool m_searchMatched = false;
    QRectF m_frame;
    QColor m_fill;
    QPen m_basePen;
};

#endif // JOSEKITREENODEITEM_H
