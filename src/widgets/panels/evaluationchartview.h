#ifndef EVALUATIONCHARTVIEW_H
#define EVALUATIONCHARTVIEW_H

/// @file evaluationchartview.h
/// @brief 純 QPainter による評価値グラフ描画ビュー（オフスクリーンキャッシュ＋差分再描画）

#include <QColor>
#include <QFont>
#include <QList>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>

#include "evaluationchartrange.h"

/// 軸・グリッド・折れ線・凡例・選択位置・範囲外マーカーを描く純 QPainter チャートビュー。
/// 静的レイヤー（背景・軸・グリッド・折れ線）を QPixmap にキャッシュし、
/// 選択手数やホバー変化時は変わった前景矩形だけを再描画する。
class EvaluationChartView : public QWidget
{
    Q_OBJECT
public:
    struct Marker {
        QPointF value;
        QColor color;
        bool edge = false;
        bool selected = false;
        bool second = false;

        bool operator==(const Marker& other) const
        {
            return value == other.value && color == other.color && edge == other.edge
                && selected == other.selected && second == other.second;
        }
    };

    /// 棋譜解析で疑問手・悪手と判定した手の印（点を囲む丸と、添える文）
    struct MoveMark {
        QPointF value;
        bool blunder = false;    ///< 悪手は塗った丸、疑問手は白抜きの丸
        double loss = 0.0;       ///< 勝率の下がり幅。文字が重なるときは大きい手の文字を残す
        QString label;

        bool operator==(const MoveMark& other) const
        {
            return value == other.value && blunder == other.blunder && label == other.label
                && qFuzzyCompare(loss + 1.0, other.loss + 1.0);
        }
    };

    /// 前景に描くもの（見出し・凡例・点の印・表示中の手数の線）
    struct Overlay {
        QString summary;                 ///< 見出し（表示中の手数と評価値）。読み上げ名にもする
        QString legends[2];              ///< 系列の名前（空なら凡例を描かない）
        QList<Marker> markers;           ///< 点の印
        int currentPly = 0;              ///< 表示中の手数（線を引く）
        int xLimit = 20;                 ///< 横軸の最大の手数（これより右は描かない）
        qreal centerY = 0.0;             ///< 縦軸の中央値（評価値モードは 0、勝率モードは 50）
    };

    explicit EvaluationChartView(QWidget* parent = nullptr);

    /// 軸範囲・目盛り・勝率モードを更新する（範囲と間隔を原子的に切り替える）
    void setAxes(const EvaluationChartAxes& axes, bool winRateMode);
    const EvaluationChartAxes& axes() const { return m_axes; }
    bool winRateMode() const { return m_winRateMode; }

    /// 系列（0: 先手/解析、1: 後手）の折れ線点を置き換える
    void setSeriesPoints(int side, const QList<QPointF>& points);
    const QList<QPointF>& seriesPoints(int side) const { return m_series[side == 1 ? 1 : 0]; }

    /// 棋譜解析の判定の印を置き換える（折れ線と一緒に静的レイヤーへ描く）
    void setMoveMarks(const QList<MoveMark>& marks);
    const QList<MoveMark>& moveMarks() const { return m_moveMarks; }
    /// 印の文を描く場所（描かない印は空。印と同じ並び）
    QList<QRectF> moveMarkLabelRects() const;

    /// 前景に描くものを置き換え、変わった所（見出しの文・凡例・「N手目」の札・縦線・変わった印）だけを描き直す。
    /// 配置や軸が前に置き換えたときと違えば全体を描き直す
    void setOverlay(Overlay overlay);
    const Overlay& overlay() const { return m_overlay; }

    /// グラフのプロット領域（ウィジェット座標）
    QRectF plotArea() const { return m_plotArea; }
    /// データ値 (ply, score/winRate) → ウィジェット座標
    QPointF mapToPosition(const QPointF& value) const;
    /// ウィジェット座標 → データ値 (ply, score/winRate)
    QPointF mapToValue(const QPointF& position) const;

    static QColor seriesColor(int side);

signals:
    void plotAreaChanged(const QRectF& area);
    void seriesPointsReplaced(int side);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    /// 前景の配置を決める値（ウィジェット大きさ・プロット領域・軸・書体・1行に収める幅か）
    struct Placement {
        QSize widgetSize;
        QRectF plotArea;
        EvaluationChartAxes axes;
        bool winRateMode = false;
        QFont font;
        bool compact = false;

        bool operator==(const Placement& other) const
        {
            return widgetSize == other.widgetSize && plotArea == other.plotArea && axes == other.axes
                && winRateMode == other.winRateMode && font == other.font && compact == other.compact;
        }
    };

    /// 見出しの行の配置（描くときと描き直す範囲で同じ値を使う）
    struct HeaderLayout {
        qreal row = 0;        ///< 1行の高さ
        QRectF summary;       ///< 見出しの文
        QRectF legends;       ///< 凡例の並び
    };

    qreal yMin() const { return m_winRateMode ? 0.0 : -static_cast<qreal>(m_axes.yLimit); }
    qreal yMax() const { return static_cast<qreal>(m_axes.yLimit); }
    void updatePlotArea();
    void rebuildBaseCache();
    void drawGridAndAxes(QPainter* painter) const;
    void drawSeriesLines(QPainter* painter) const;
    void drawMoveMarks(QPainter* painter) const;
    /// 印 mark の文を置く場所（placed と、ほかの印に重ならない所。無ければ空）
    QRectF moveMarkLabelRect(const MoveMark& mark, const QList<QRectF>& placed) const;
    /// rect に重なる折れ線の線分の数
    int coveredSegments(const QRectF& rect) const;
    void drawSideHints(QPainter* painter) const;
    void drawCursorLine(QPainter* painter) const;
    void drawHeader(QPainter* painter) const;
    void drawMarkers(QPainter* painter) const;

    Placement placement() const;
    HeaderLayout headerLayout() const;
    QRectF plyLabelRect(const Overlay& overlay) const;
    QRectF cursorLineRect(const Overlay& overlay) const;
    QRectF markerRect(const Marker& marker) const;
    void updateDirtyRect(const QRectF& rect);

    EvaluationChartAxes m_axes;
    bool m_winRateMode = false;
    QList<QPointF> m_series[2];
    QList<MoveMark> m_moveMarks;
    Overlay m_overlay;
    QRectF m_plotArea;
    Placement m_placement;
    QPixmap m_baseCache;
    bool m_baseDirty = true;
};

#endif
