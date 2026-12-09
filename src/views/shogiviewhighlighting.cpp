/// @file shogiviewhighlighting.cpp
/// @brief 将棋盤面のハイライト・矢印の実装

#include "shogiviewhighlighting.h"
#include "boardgeometry.h"
#include "boardrenderer.h"

#include <QLineF>
#include <QPainter>
#include <QVariantAnimation>
#include <QtMath>

#include <utility>

ShogiViewHighlighting::ShogiViewHighlighting(Host host, QObject* parent)
    : QObject(parent)
    , m_host(std::move(host))
{
}

// ─────────────────────────────────────────────────────────────────────────────
// ハイライト
// ─────────────────────────────────────────────────────────────────────────────


namespace {

/// 矢印の太さ・矢じり・順位の丸印の大きさ（マスの大きさで決まる。描くときと描き直す範囲で同じ値を使う）
struct ArrowMetrics {
    explicit ArrowMetrics(int squareSize)
        : width(qMax(3, squareSize / 12))
        , headSize(qMax(10, squareSize / 4))
        , labelFontSize(qMax(10, squareSize / 4))
        , circleRadius(static_cast<int>(labelFontSize * 0.8))
    {
    }
    int width;
    int headSize;
    int labelFontSize;
    int circleRadius;
};

/// 矢印の始点と終点のマス。駒打ちは駒台のセルを始点にし、盤上の移動と同じ矢印で描く
std::pair<QRect, QRect> arrowEnds(const BoardGeometry& geometry, const ShogiViewHighlighting::Arrow& arrow)
{
    const QRect from = (arrow.fromFile == 0 || arrow.fromRank == 0)
        ? geometry.standCell(arrow.dropPiece)
        : geometry.square(arrow.fromFile, arrow.fromRank);
    return {from, geometry.square(arrow.toFile, arrow.toRank)};
}

} // namespace

void ShogiViewHighlighting::setHighlights(BoardHighlightLayer layer, const QList<BoardLocation>& locations)
{
    QList<BoardLocation>& current = m_layers[static_cast<std::size_t>(layer)];
    if (current == locations) return;
    // 駒を選ぶたびに合法な移動先を数十マス足し引きするので、前と後のマスだけを描き直す
    updateLocations(current);
    current = locations;
    updateLocations(current);
    if (layer == BoardHighlightLayer::Hint) updateHintPulse();
}

void ShogiViewHighlighting::updateHintPulse()
{
    if (m_layers[static_cast<std::size_t>(BoardHighlightLayer::Hint)].isEmpty()) {
        if (m_hintPulse) m_hintPulse->stop();
        m_hintGlow = 1.0;
        return;
    }
    if (!m_hintPulse) {
        // 1.4秒で明るい→暗い→明るいを繰り返す
        m_hintPulse = new QVariantAnimation(this);
        m_hintPulse->setStartValue(0.0);
        m_hintPulse->setEndValue(1.0);
        m_hintPulse->setDuration(1400);
        m_hintPulse->setLoopCount(-1);
        connect(m_hintPulse, &QVariantAnimation::valueChanged, this, &ShogiViewHighlighting::onHintPulse);
    }
    if (m_hintPulse->state() != QAbstractAnimation::Running) m_hintPulse->start();
}

void ShogiViewHighlighting::onHintPulse(const QVariant& value)
{
    m_hintGlow = 0.5 + 0.5 * qCos(2.0 * M_PI * value.toReal());
    updateLocations(m_layers[static_cast<std::size_t>(BoardHighlightLayer::Hint)]);
}

const QList<BoardLocation>& ShogiViewHighlighting::highlights(BoardHighlightLayer layer) const
{
    return m_layers[static_cast<std::size_t>(layer)];
}

void ShogiViewHighlighting::updateLocations(const QList<BoardLocation>& locations)
{
    for (const BoardLocation& loc : locations) {
        const QRect rect = m_host.locationRect(loc);
        if (rect.isEmpty()) {
            m_host.updateAll();
            return;
        }
        m_host.updateRect(rect);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 矢印管理
// ─────────────────────────────────────────────────────────────────────────────

void ShogiViewHighlighting::setArrows(const QList<ShogiViewHighlighting::Arrow>& arrows)
{
    // エンジンの候補手が届くたびに呼ばれるため、矢印が変わらなければ描き直さない。
    // 変わったときも、変わった矢印（消える矢印と新しい矢印）が掛かる範囲だけを描き直す。前後の矢印を
    // まとめて1つの矩形で囲むと、候補手が1つ替わるだけで盤の半分を描き直す（検討で候補手を3つ表示して
    // いると、1倍で約22万画素）。
    if (m_arrows == arrows) return;
    const QList<Arrow> previous = std::exchange(m_arrows, arrows);
    if (!m_host.hasBoard()) {
        m_host.updateAll();
        return;
    }
    QRegion dirty;
    if (keepsCommonArrows(previous, arrows)) {
        QList<Arrow> changed;
        for (const Arrow& arrow : previous)
            if (!arrows.contains(arrow)) changed.append(arrow);
        for (const Arrow& arrow : arrows)
            if (!previous.contains(arrow)) changed.append(arrow);
        dirty = arrowsPaintRegion(changed);
    } else {
        dirty = arrowsPaintRegion(previous) | arrowsPaintRegion(arrows);
    }
    if (!dirty.isEmpty()) m_host.updateRegion(dirty);
}

bool ShogiViewHighlighting::keepsCommonArrows(const QList<Arrow>& before, const QList<Arrow>& after)
{
    // 順位の数字は矢印が2本以上のときだけ描くので、1本と2本以上の間で変わると全部の矢印の見た目が変わる
    if ((before.size() >= 2) != (after.size() >= 2)) return false;
    // 半透明の矢印は重なった所の色が描く順で決まる。前後に共通の矢印が同じ順に並んでいれば、共通の矢印
    // どうしが重なる所の見た目は変わらない（同じ矢印が2本ある一覧は扱わない）
    QList<Arrow> commonBefore;
    for (qsizetype i = 0; i < before.size(); ++i) {
        if (before.indexOf(before.at(i)) != i) return false;
        if (after.contains(before.at(i))) commonBefore.append(before.at(i));
    }
    QList<Arrow> commonAfter;
    for (qsizetype i = 0; i < after.size(); ++i) {
        if (after.indexOf(after.at(i)) != i) return false;
        if (before.contains(after.at(i))) commonAfter.append(after.at(i));
    }
    return commonBefore == commonAfter;
}

QRegion ShogiViewHighlighting::arrowsPaintRegion(const QList<ShogiViewHighlighting::Arrow>& arrows) const
{
    if (!m_host.hasBoard()) return {};
    const BoardGeometry& geometry = m_host.geometry();
    // 線・矢じり・順位の丸印は、始点と終点のマスの中心を結ぶ線分から、この幅の中に収まる
    // （描く矢印と同じ太さ・矢じり・丸印の大きさに、アンチエイリアスの分を足す）
    const ArrowMetrics metrics(geometry.squareSize());
    const int margin = qMax(metrics.headSize, metrics.circleRadius) + metrics.width + 2;
    QRegion region;
    for (const ShogiViewHighlighting::Arrow& arrow : arrows) {
        const auto [fromRect, toRect] = arrowEnds(geometry, arrow);
        if (fromRect.isEmpty() || toRect.isEmpty()) continue;
        // 斜めの矢印を1つの矩形で囲むと、矢印の無い所まで広く含む。線分をマス1つ分ほどに区切り、
        // 区切りごとの矩形を合わせる
        const QPointF from(fromRect.center());
        const QPointF to(toRect.center());
        const int pieces = qMax(1, qCeil(QLineF(from, to).length() / qMax(1, geometry.squareSize())));
        QPointF start = from;
        for (int piece = 1; piece <= pieces; ++piece) {
            const QPointF end = from + (to - from) * (static_cast<qreal>(piece) / pieces);
            region += QRectF(start, end).normalized().toAlignedRect().adjusted(-margin, -margin, margin, margin);
            start = end;
        }
    }
    return region;
}

void ShogiViewHighlighting::drawHighlights(QPainter& painter, const QRegion& dirty)
{
    if (!m_host.hasBoard()) return;
    QList<BoardHighlightOverlay> overlays;
    overlays.reserve(kLayerCount);
    for (std::size_t layer = 0; layer < m_layers.size(); ++layer) {
        if (m_layers[layer].isEmpty()) continue;
        overlays.append({static_cast<BoardHighlightLayer>(layer), m_layers[layer], m_hintGlow});
    }
    BoardRenderer::drawHighlights(painter, m_host.geometry(), overlays, dirty);
}

void ShogiViewHighlighting::drawArrows(QPainter& painter)
{
    if (m_arrows.isEmpty() || !m_host.hasBoard()) return;
    BoardRenderer::drawArrows(painter, m_host.geometry(), m_arrows);
}
