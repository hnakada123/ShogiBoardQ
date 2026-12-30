/// @file evaluationchartview.cpp
/// @brief 純 QPainter による評価値グラフ描画ビューの実装

#include "evaluationchartview.h"
#include "themecolors.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QLineF>
#include <QPaintEvent>
#include <QPainter>
#include <QPolygonF>
#include <QResizeEvent>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace {
QColor backgroundColor() { return AppTheme::shade(QColor(QStringLiteral("#FAFBFC"))); }
QColor gridColor() { return AppTheme::shade(QColor(QStringLiteral("#E2E8F0"))); }
QColor zeroLineColor() { return AppTheme::shade(QColor(QStringLiteral("#94A3B8"))); }
QColor cursorLineColor() { return AppTheme::shade(QColor(QStringLiteral("#64748B"))); }
QColor axisLabelColor() { return AppTheme::shade(QColor(QStringLiteral("#475569"))); }
QColor summaryTextColor() { return AppTheme::shade(QColor(QStringLiteral("#334155"))); }
QColor sideHintColor() { return AppTheme::shade(QColor(QStringLiteral("#64748B"))); }
// 疑問手・悪手の印（結果の表の損失の色と同じ系統の赤）
QColor mistakeColor() { return AppTheme::shade(QColor(QStringLiteral("#D9483B"))); }
QColor blunderColor() { return AppTheme::shade(QColor(QStringLiteral("#B42318"))); }
QColor markTextColor() { return AppTheme::shade(QColor(QStringLiteral("#9A1C12"))); }
constexpr qreal kMarkRadius = 5.0;
constexpr int kMaxMarkLabels = 6;   ///< 文を添える印の数（多いと折れ線が読めない）
} // namespace

EvaluationChartView::EvaluationChartView(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    updatePlotArea();
}

void EvaluationChartView::setAxes(const EvaluationChartAxes& axes, bool winRateMode)
{
    if (axes == m_axes && winRateMode == m_winRateMode) return;
    m_axes = axes;
    m_winRateMode = winRateMode;
    m_baseDirty = true;
    updatePlotArea();
    update();
}

void EvaluationChartView::setSeriesPoints(int side, const QList<QPointF>& points)
{
    const int idx = side == 1 ? 1 : 0;
    m_series[idx] = points;
    m_baseDirty = true;
    update();
    emit seriesPointsReplaced(idx);
}

void EvaluationChartView::setMoveMarks(const QList<MoveMark>& marks)
{
    if (marks == m_moveMarks) return;
    m_moveMarks = marks;
    m_baseDirty = true;
    update();
}

QPointF EvaluationChartView::mapToPosition(const QPointF& value) const
{
    if (m_plotArea.width() <= 0 || m_plotArea.height() <= 0) return m_plotArea.topLeft();
    const qreal xSpan = qMax<qreal>(1.0, static_cast<qreal>(m_axes.xLimit));
    const qreal minVal = yMin();
    const qreal ySpan = qMax<qreal>(1.0, yMax() - minVal);
    const qreal px = m_plotArea.left() + (value.x() / xSpan) * m_plotArea.width();
    const qreal py = m_plotArea.bottom() - ((value.y() - minVal) / ySpan) * m_plotArea.height();
    return QPointF(px, py);
}

QPointF EvaluationChartView::mapToValue(const QPointF& position) const
{
    if (m_plotArea.width() <= 0 || m_plotArea.height() <= 0) return {};
    const qreal xSpan = qMax<qreal>(1.0, static_cast<qreal>(m_axes.xLimit));
    const qreal minVal = yMin();
    const qreal ySpan = qMax<qreal>(1.0, yMax() - minVal);
    const qreal vx = ((position.x() - m_plotArea.left()) / m_plotArea.width()) * xSpan;
    const qreal vy = minVal + ((m_plotArea.bottom() - position.y()) / m_plotArea.height()) * ySpan;
    return QPointF(vx, vy);
}

EvaluationChartView::Placement EvaluationChartView::placement() const
{
    Placement result;
    result.widgetSize = size();
    result.plotArea = m_plotArea;
    result.axes = m_axes;
    result.winRateMode = m_winRateMode;
    result.font = font();
    result.compact = width() >= 700;
    return result;
}

void EvaluationChartView::setOverlay(Overlay overlay)
{
    // 棋譜を1手たどるたび・解析の1局面ごと・マウスが別の点に近づくたびに呼ばれる。変わるのは見出しの文・
    // 「N手目」の札・縦線・選んだ点の印くらいなので、全体ではなく変わった所だけを描き直す
    const Overlay previous = std::exchange(m_overlay, std::move(overlay));
    if (m_overlay.summary != previous.summary) setAccessibleName(m_overlay.summary);
    const Placement now = placement();
    if (m_baseDirty || !(now == m_placement) || m_overlay.xLimit != previous.xLimit
        || !qFuzzyCompare(m_overlay.centerY + 1.0, previous.centerY + 1.0)) {
        m_placement = now;
        update();
        return;
    }
    const HeaderLayout header = headerLayout();
    if (m_overlay.summary != previous.summary) updateDirtyRect(header.summary);
    if (m_overlay.legends[0] != previous.legends[0] || m_overlay.legends[1] != previous.legends[1])
        updateDirtyRect(header.legends);
    if (m_overlay.currentPly != previous.currentPly) {
        updateDirtyRect(plyLabelRect(previous));
        updateDirtyRect(plyLabelRect(m_overlay));
        updateDirtyRect(cursorLineRect(previous));
        updateDirtyRect(cursorLineRect(m_overlay));
    }
    if (m_overlay.markers != previous.markers) {
        // 前後のマーカー集合の対称差だけを O(M log M) の2ポインタ走査で更新する
        const auto lessMarker = [](const Marker* a, const Marker* b) {
            if (a->second != b->second) return a->second < b->second;
            if (a->value.x() != b->value.x()) return a->value.x() < b->value.x();
            if (a->value.y() != b->value.y()) return a->value.y() < b->value.y();
            if (a->selected != b->selected) return a->selected < b->selected;
            if (a->edge != b->edge) return a->edge < b->edge;
            return a->color.rgba() < b->color.rgba();
        };
        QList<const Marker*> prevSorted;
        prevSorted.reserve(previous.markers.size());
        for (const Marker& m : previous.markers) prevSorted.append(&m);
        std::sort(prevSorted.begin(), prevSorted.end(), lessMarker);

        QList<const Marker*> nextSorted;
        nextSorted.reserve(m_overlay.markers.size());
        for (const Marker& m : std::as_const(m_overlay.markers)) nextSorted.append(&m);
        std::sort(nextSorted.begin(), nextSorted.end(), lessMarker);

        qsizetype i = 0;
        qsizetype j = 0;
        while (i < prevSorted.size() && j < nextSorted.size()) {
            const Marker* a = prevSorted.at(i);
            const Marker* b = nextSorted.at(j);
            if (*a == *b) {
                ++i;
                ++j;
            } else if (lessMarker(a, b)) {
                updateDirtyRect(markerRect(*a));
                ++i;
            } else {
                updateDirtyRect(markerRect(*b));
                ++j;
            }
        }
        while (i < prevSorted.size()) updateDirtyRect(markerRect(*prevSorted.at(i++)));
        while (j < nextSorted.size()) updateDirtyRect(markerRect(*nextSorted.at(j++)));
    }
}

void EvaluationChartView::updateDirtyRect(const QRectF& rect)
{
    if (rect.isEmpty()) return;
    // アンチエイリアスの縁を含めて描き直す
    update(rect.toAlignedRect().adjusted(-2, -2, 2, 2));
}

void EvaluationChartView::updatePlotArea()
{
    const QFontMetrics fm(font());
    const qreal row = fm.height() + 7;
    const int headerRows = width() >= 700 ? 2 : 3;
    const qreal top = 10.0 + row * headerRows + 6.0;
    const qreal bottom = fm.height() + 14.0;
    const QString widestY = m_winRateMode ? QStringLiteral("100%")
                                          : QStringLiteral("-%1").arg(m_axes.yLimit);
    const qreal left = qMax<qreal>(44.0, fm.horizontalAdvance(widestY) + 18.0);
    const qreal hintWidth = qMax(
        fm.horizontalAdvance(QCoreApplication::translate("EvaluationChartWidget", "先手有利")),
        fm.horizontalAdvance(QCoreApplication::translate("EvaluationChartWidget", "後手有利")));
    const qreal right = hintWidth + 18.0;
    const QRectF area(left, top, qMax<qreal>(0.0, width() - left - right),
                      qMax<qreal>(0.0, height() - top - bottom));
    if (area == m_plotArea) return;
    m_plotArea = area;
    m_baseDirty = true;
    emit plotAreaChanged(m_plotArea);
}

EvaluationChartView::HeaderLayout EvaluationChartView::headerLayout() const
{
    HeaderLayout layout;
    const QFontMetrics fm(font());
    layout.row = fm.height() + 7;
    const QRectF header(16, 10, qMax<qreal>(0.0, width() - 32.0), layout.row);
    const bool compact = width() >= 700;
    const qreal summaryWidth = compact ? header.width() * 0.55 : header.width();
    layout.summary = QRectF(header.topLeft(), QSizeF(summaryWidth, layout.row));
    const qreal legendsWidth = compact ? qMax<qreal>(0.0, header.width() - summaryWidth - 16.0) : header.width();
    layout.legends = QRectF(compact ? header.left() + summaryWidth + 16.0 : header.left(),
                            compact ? header.top() : header.bottom(), legendsWidth, layout.row);
    return layout;
}

QRectF EvaluationChartView::plyLabelRect(const Overlay& overlay) const
{
    if (overlay.currentPly > overlay.xLimit || m_plotArea.width() <= 0) return {};
    const QFontMetrics fm(font());
    const qreal row = fm.height() + 7;
    const QString text = QCoreApplication::translate("EvaluationChartWidget", "%1手目").arg(overlay.currentPly);
    const qreal labelWidth = fm.horizontalAdvance(text) + 16;
    const qreal cursorX = mapToPosition(QPointF(overlay.currentPly, 0)).x();
    const qreal labelX = qBound(m_plotArea.left(), cursorX - labelWidth / 2.0,
                                qMax(m_plotArea.left(), m_plotArea.right() - labelWidth));
    return QRectF(labelX, m_plotArea.top() - row - 3, labelWidth, row);
}

QRectF EvaluationChartView::cursorLineRect(const Overlay& overlay) const
{
    if (overlay.currentPly > overlay.xLimit || m_plotArea.width() <= 0 || m_plotArea.height() <= 0) return {};
    const qreal x = mapToPosition(QPointF(overlay.currentPly, 0)).x();
    return QRectF(x - 2.0, m_plotArea.top() - 1.0, 4.0, m_plotArea.height() + 2.0);
}

QRectF EvaluationChartView::markerRect(const Marker& marker) const
{
    if (marker.value.x() > m_overlay.xLimit || m_plotArea.width() <= 0) return {};
    // 選んだ端の三角は、点から横に 6、縦に 9.6 まで広がる。線の太さの分を足す
    const QPointF p = mapToPosition(marker.value);
    return QRectF(p.x() - 8.0, p.y() - 12.0, 16.0, 24.0);
}

QColor EvaluationChartView::seriesColor(int side)
{
    return AppTheme::shade(QColor(side == 0 ? QStringLiteral("#2563EB") : QStringLiteral("#C26719")));
}

void EvaluationChartView::rebuildBaseCache()
{
    m_baseDirty = false;
    if (width() <= 0 || height() <= 0) {
        m_baseCache = QPixmap();
        return;
    }
    const qreal dpr = devicePixelRatioF();
    const QSize physSize(qMax(1, qRound(width() * dpr)), qMax(1, qRound(height() * dpr)));
    if (m_baseCache.size() != physSize || !qFuzzyCompare(m_baseCache.devicePixelRatio(), dpr)) {
        m_baseCache = QPixmap(physSize);
        m_baseCache.setDevicePixelRatio(dpr);
    }
    m_baseCache.fill(backgroundColor());

    QPainter painter(&m_baseCache);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(font());
    if (m_plotArea.width() > 0 && m_plotArea.height() > 0) {
        drawGridAndAxes(&painter);
        drawSeriesLines(&painter);
        drawMoveMarks(&painter);
        drawSideHints(&painter);
    }
}

void EvaluationChartView::drawGridAndAxes(QPainter* painter) const
{
    const QFontMetrics fm(font());
    const int xStep = qMax(1, m_axes.xInterval);
    const int yStep = qMax(1, m_axes.yInterval);
    const QPen gridPen(gridColor(), 1);
    const QPen labelPen(axisLabelColor());

    // 縦のグリッドと X 軸目盛りラベル
    for (int x = 0; x <= m_axes.xLimit; x += xStep) {
        const qreal px = mapToPosition(QPointF(x, yMin())).x();
        painter->setPen(gridPen);
        painter->drawLine(QPointF(px, m_plotArea.top()), QPointF(px, m_plotArea.bottom()));
        const QString text = QString::number(x);
        const qreal tw = fm.horizontalAdvance(text) + 8.0;
        painter->setPen(labelPen);
        painter->drawText(QRectF(px - tw / 2.0, m_plotArea.bottom() + 4.0, tw, fm.height()),
                          Qt::AlignHCenter | Qt::AlignTop, text);
    }

    // 横のグリッドと Y 軸目盛りラベル（評価値モードは 0 対称、勝率モードは 0〜100%）
    QList<int> yTicks;
    if (m_winRateMode) {
        for (int y = 0; y <= m_axes.yLimit; y += yStep) yTicks.append(y);
    } else {
        yTicks.append(0);
        for (int y = yStep; y <= m_axes.yLimit; y += yStep) {
            yTicks.append(y);
            yTicks.append(-y);
        }
        std::sort(yTicks.begin(), yTicks.end());
    }
    for (const int y : yTicks) {
        const qreal py = mapToPosition(QPointF(0, y)).y();
        painter->setPen(gridPen);
        painter->drawLine(QPointF(m_plotArea.left(), py), QPointF(m_plotArea.right(), py));
        const QString text = m_winRateMode ? QStringLiteral("%1%").arg(y) : QString::number(y);
        painter->setPen(labelPen);
        painter->drawText(QRectF(4.0, py - fm.height() / 2.0, m_plotArea.left() - 12.0, fm.height()),
                          Qt::AlignRight | Qt::AlignVCenter, text);
    }

    // 中央基準線（評価値 0 / 勝率 50%）
    const qreal centerY = m_winRateMode ? 50.0 : 0.0;
    const qreal zeroPy = mapToPosition(QPointF(0, centerY)).y();
    painter->setPen(QPen(zeroLineColor(), 1));
    painter->drawLine(QPointF(m_plotArea.left(), zeroPy), QPointF(m_plotArea.right(), zeroPy));
}

void EvaluationChartView::drawSeriesLines(QPainter* painter) const
{
    painter->save();
    painter->setClipRect(m_plotArea.adjusted(-1.0, -1.0, 1.0, 1.0));
    for (int side = 0; side < 2; ++side) {
        if (m_series[side].size() < 2) continue;
        QPolygonF poly;
        poly.reserve(m_series[side].size());
        for (const QPointF& pt : m_series[side]) poly.append(mapToPosition(pt));
        painter->setPen(QPen(seriesColor(side), 2, side == 0 ? Qt::SolidLine : Qt::DashLine));
        painter->drawPolyline(poly);
    }
    painter->restore();
}

int EvaluationChartView::coveredSegments(const QRectF& rect) const
{
    const QLineF edges[] = {{rect.topLeft(), rect.topRight()}, {rect.topRight(), rect.bottomRight()},
                            {rect.bottomRight(), rect.bottomLeft()}, {rect.bottomLeft(), rect.topLeft()}};
    int covered = 0;
    for (const auto& points : m_series) {
        for (qsizetype i = 1; i < points.size(); ++i) {
            const QLineF segment(mapToPosition(points.at(i - 1)), mapToPosition(points.at(i)));
            if (qMax(segment.x1(), segment.x2()) < rect.left() || qMin(segment.x1(), segment.x2()) > rect.right())
                continue;
            const bool crosses = rect.contains(segment.p1()) || rect.contains(segment.p2())
                || std::any_of(std::begin(edges), std::end(edges), [&segment](const QLineF& edge) {
                       return segment.intersects(edge) == QLineF::BoundedIntersection;
                   });
            if (crosses) ++covered;
        }
    }
    return covered;
}

QRectF EvaluationChartView::moveMarkLabelRect(const MoveMark& mark, const QList<QRectF>& placed) const
{
    const QFontMetrics fm(font());
    const QPointF p = mapToPosition(mark.value);
    const QSizeF size(fm.horizontalAdvance(mark.label) + 8.0, fm.height() + 2.0);
    constexpr qreal gap = kMarkRadius + 3.0;
    // 印の上・下（中央・右寄り・左寄り）と、右・左
    const qreal above = p.y() - gap - size.height();
    const qreal below = p.y() + gap;
    const qreal beside = p.y() - size.height() / 2.0;
    const QPointF candidates[] = {
        {p.x() - size.width() / 2.0, above}, {p.x() - size.width() / 2.0, below},
        {p.x() - gap, above}, {p.x() - gap, below},
        {p.x() + gap - size.width(), above}, {p.x() + gap - size.width(), below},
        {p.x() + gap, beside}, {p.x() - gap - size.width(), beside},
    };
    QRectF best;
    int bestCovered = 0;
    for (const QPointF& corner : candidates) {
        const QRectF rect(corner, size);
        if (!m_plotArea.contains(rect)) continue;
        const bool collides = std::any_of(placed.cbegin(), placed.cend(), [&rect](const QRectF& other) {
            return !other.isEmpty() && rect.intersects(other);
        }) || std::any_of(m_moveMarks.cbegin(), m_moveMarks.cend(), [this, &rect](const MoveMark& other) {
            return rect.adjusted(-kMarkRadius, -kMarkRadius, kMarkRadius, kMarkRadius)
                .contains(mapToPosition(other.value));
        });
        if (collides) continue;
        const int covered = coveredSegments(rect);
        if (!best.isEmpty() && covered >= bestCovered) continue;
        best = rect;
        bestCovered = covered;
    }
    return best;
}

QList<QRectF> EvaluationChartView::moveMarkLabelRects() const
{
    QList<QRectF> rects(m_moveMarks.size());
    if (m_plotArea.width() <= 0 || m_plotArea.height() <= 0) return rects;
    // 損失の大きい手から順に、ほかの文・印と重ならず、折れ線をいちばん隠さない場所に置く
    QList<qsizetype> order(m_moveMarks.size());
    std::iota(order.begin(), order.end(), qsizetype{0});
    std::stable_sort(order.begin(), order.end(), [this](qsizetype a, qsizetype b) {
        return m_moveMarks.at(a).loss > m_moveMarks.at(b).loss;
    });
    int placed = 0;
    for (const qsizetype i : std::as_const(order)) {
        if (placed >= kMaxMarkLabels) break;
        const MoveMark& mark = m_moveMarks.at(i);
        if (mark.label.isEmpty() || mark.value.x() > m_axes.xLimit) continue;
        rects[i] = moveMarkLabelRect(mark, rects);
        if (!rects.at(i).isEmpty()) ++placed;
    }
    return rects;
}

void EvaluationChartView::drawMoveMarks(QPainter* painter) const
{
    if (m_moveMarks.isEmpty()) return;
    painter->save();
    painter->setClipRect(m_plotArea.adjusted(-kMarkRadius - 2, -kMarkRadius - 2, kMarkRadius + 2, kMarkRadius + 2));
    const QList<QRectF> labels = moveMarkLabelRects();
    QColor labelBackground = backgroundColor();
    labelBackground.setAlpha(225);
    for (qsizetype i = 0; i < m_moveMarks.size(); ++i) {
        const MoveMark& mark = m_moveMarks.at(i);
        if (mark.value.x() > m_axes.xLimit) continue;
        painter->setPen(QPen(mark.blunder ? blunderColor() : mistakeColor(), 2));
        painter->setBrush(mark.blunder ? blunderColor() : backgroundColor());
        painter->drawEllipse(mapToPosition(mark.value), kMarkRadius, kMarkRadius);
        if (labels.at(i).isEmpty()) continue;
        painter->setPen(Qt::NoPen);
        painter->setBrush(labelBackground);
        painter->drawRoundedRect(labels.at(i), 3, 3);
        painter->setPen(markTextColor());
        painter->drawText(labels.at(i), Qt::AlignCenter, mark.label);
    }
    painter->restore();
}

void EvaluationChartView::drawSideHints(QPainter* painter) const
{
    const QFontMetrics fm(font());
    painter->setPen(sideHintColor());
    const qreal hintX = m_plotArea.right() + 8.0;
    const qreal hintWidth = qMax<qreal>(0.0, width() - hintX - 4.0);
    painter->drawText(QRectF(hintX, m_plotArea.top() - fm.height() / 2.0, hintWidth, fm.height()),
                      Qt::AlignLeft | Qt::AlignVCenter,
                      QCoreApplication::translate("EvaluationChartWidget", "先手有利"));
    painter->drawText(QRectF(hintX, m_plotArea.bottom() - fm.height() / 2.0, hintWidth, fm.height()),
                      Qt::AlignLeft | Qt::AlignVCenter,
                      QCoreApplication::translate("EvaluationChartWidget", "後手有利"));
}

void EvaluationChartView::drawCursorLine(QPainter* painter) const
{
    if (m_overlay.currentPly > m_axes.xLimit || m_plotArea.width() <= 0 || m_plotArea.height() <= 0) return;
    const qreal cx = mapToPosition(QPointF(m_overlay.currentPly, 0)).x();
    painter->setPen(QPen(cursorLineColor(), 1, Qt::DashLine));
    painter->drawLine(QPointF(cx, m_plotArea.top()), QPointF(cx, m_plotArea.bottom()));
}

void EvaluationChartView::drawHeader(QPainter* painter) const
{
    const QFontMetrics fm(font());
    const HeaderLayout header = headerLayout();
    const qreal row = header.row;
    painter->setPen(summaryTextColor());
    painter->drawText(header.summary, Qt::AlignLeft | Qt::AlignVCenter,
                      fm.elidedText(m_overlay.summary, Qt::ElideRight, static_cast<int>(header.summary.width())));
    const int count = (!m_overlay.legends[0].isEmpty() ? 1 : 0) + (!m_overlay.legends[1].isEmpty() ? 1 : 0);
    const qreal legendWidth = header.legends.width() / qMax(1, count);
    const qreal legendTop = header.legends.top();
    qreal x = header.legends.left();
    for (int side = 0; side < 2; ++side) {
        if (m_overlay.legends[side].isEmpty()) continue;
        const qreal y = legendTop + row / 2.0;
        QPen pen(seriesColor(side), 2);
        if (side == 1) pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->drawLine(QPointF(x, y), QPointF(x + 20.0, y));
        painter->setPen(axisLabelColor());
        painter->drawText(QRectF(x + 28.0, legendTop, qMax<qreal>(0.0, legendWidth - 36.0), row), Qt::AlignVCenter,
                          fm.elidedText(m_overlay.legends[side], Qt::ElideRight,
                                        qMax(0, static_cast<int>(legendWidth - 36.0))));
        x += legendWidth;
    }

    const QRectF label = plyLabelRect(m_overlay);
    if (label.isEmpty()) return;
    painter->setPen(Qt::NoPen);
    painter->setBrush(gridColor());
    painter->drawRoundedRect(label, 4, 4);
    painter->setPen(summaryTextColor());
    painter->drawText(label, Qt::AlignCenter,
                      QCoreApplication::translate("EvaluationChartWidget", "%1手目").arg(m_overlay.currentPly));
}

void EvaluationChartView::drawMarkers(QPainter* painter) const
{
    if (m_plotArea.width() <= 0 || m_plotArea.height() <= 0) return;
    painter->save();
    painter->setClipRect(m_plotArea.adjusted(-6.0, -6.0, 6.0, 6.0));
    for (const auto& marker : std::as_const(m_overlay.markers)) {
        if (marker.value.x() > m_overlay.xLimit) continue;
        const QPointF p = mapToPosition(marker.value);
        painter->setPen(QPen(marker.color, marker.selected ? 2 : 1));
        painter->setBrush(marker.selected ? AppTheme::shade(QColor(Qt::white)) : marker.color);
        if (marker.edge) {
            const qreal direction = marker.value.y() >= m_overlay.centerY ? 1.0 : -1.0;
            const qreal size = marker.selected ? 6.0 : 4.0;
            painter->drawPolygon(QPolygonF{p, p + QPointF(-size, direction * size * 1.6),
                                           p + QPointF(size, direction * size * 1.6)});
        } else {
            const qreal radius = marker.selected ? 4.5 : 2.0;
            if (marker.second) painter->drawRect(QRectF(p.x() - radius, p.y() - radius, radius * 2.0, radius * 2.0));
            else painter->drawEllipse(p, radius, radius);
        }
    }
    painter->restore();
}

void EvaluationChartView::paintEvent(QPaintEvent* event)
{
    const qreal dpr = devicePixelRatioF();
    const QSize expectedSize(qMax(1, qRound(width() * dpr)), qMax(1, qRound(height() * dpr)));
    if (m_baseDirty || m_baseCache.isNull() || m_baseCache.size() != expectedSize
        || !qFuzzyCompare(m_baseCache.devicePixelRatio(), dpr)) {
        rebuildBaseCache();
    }

    QPainter painter(this);
    painter.setClipRegion(event->region());
    if (!m_baseCache.isNull()) {
        painter.drawPixmap(0, 0, m_baseCache);
    } else {
        painter.fillRect(event->rect(), backgroundColor());
    }
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(font());
    drawCursorLine(&painter);
    drawHeader(&painter);
    drawMarkers(&painter);
}

void EvaluationChartView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_baseDirty = true;
    updatePlotArea();
}

void EvaluationChartView::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::DevicePixelRatioChange) {
        m_baseDirty = true;
        updatePlotArea();
        update();
    }
}
