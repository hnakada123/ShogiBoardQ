#include "boardsurfacepainter.h"

#include <QCache>
#include <QImage>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegion>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {
constexpr int kShadowSteps = 5;
constexpr qreal kShadowSpread = 0.015;
constexpr int kGrainLineCount = 420;
constexpr int kMipLevelCount = 4;

// 横方向の木目の縦筋を鮮明に保ちつつ、縦方向は緩やかな曲線のみのため 512px に抑える。
// 4段階のミップマップにより、高DPI大盤面から外観ダイアログの小見本までモアレなく高速に描ける。
constexpr std::array<QSize, kMipLevelCount> kWoodMipSizes{{
    {2048, 512},
    {1024, 512},
    {512, 256},
    {256, 128},
}};

qreal surfaceDepth(qreal squareSize)
{
    return qMax(1.0, squareSize * 0.07);
}

// 420本の木目（3次ベジェ曲線）を正規化アルファマスク（2048x512）として走査線ごとに直接生成する。
// 全線の座標・蛇行量・線幅は表面サイズに比例し、色も color.darker(190) 単色のアルファ重ねのみのため、
// 基準マスクを1度だけ作ってミップマップ化しておけば、任意のサイズ・配色で使い回せる。
QImage generateCanonicalWoodMask()
{
    const int pw = kWoodMipSizes[0].width();
    const int ph = kWoodMipSizes[0].height();

    struct GrainLine {
        float x0;
        float drift;
        float alpha;
        float halfWidth;
    };

    // 毎回同じ種を使い、局面更新や拡大縮小で木目が揺れないようにする。
    QRandomGenerator random(20261001U);
    const qreal width = static_cast<qreal>(pw);
    std::array<GrainLine, kGrainLineCount> lines{};
    for (int i = 0; i < kGrainLineCount; ++i) {
        const qreal x = random.generateDouble() * width;
        const qreal drift = (random.generateDouble() - 0.5) * width * 0.008;
        const float alpha = static_cast<float>(0.025 + random.generateDouble() * 0.06);
        const float penWidth = static_cast<float>((0.3 + random.generateDouble() * 0.8) * width / 600.0);
        lines[static_cast<std::size_t>(i)] = {
            static_cast<float>(x),
            static_cast<float>(drift),
            alpha,
            penWidth * 0.5f,
        };
    }

    // 3次ベジェ y(t) = 0.75*(1-t)^2*t + 2.1*(1-t)*t^2 + t^3 から各行のパラメータ t と
    // x方向の変位係数 (x(t) - x0) / drift を事前計算する。
    std::vector<float> driftFactor(static_cast<std::size_t>(ph));
    const float invH = 1.0f / static_cast<float>(ph);
    for (int py = 0; py < ph; ++py) {
        const float targetY = (static_cast<float>(py) + 0.5f) * invH;
        float t = targetY;
        for (int iter = 0; iter < 3; ++iter) {
            const float u = 1.0f - t;
            const float y = 0.75f * u * u * t + 2.1f * u * t * t + t * t * t;
            const float dy = 0.75f * (u * u - 2.0f * u * t) + 2.1f * (2.0f * u * t - t * t) + 3.0f * t * t;
            if (dy > 1e-5f) t = std::clamp(t - (y - targetY) / dy, 0.0f, 1.0f);
        }
        const float u = 1.0f - t;
        driftFactor[static_cast<std::size_t>(py)] = 3.0f * u * u * t - 3.0f * u * t * t + 0.5f * t * t * t;
    }

    std::vector<float> coverage(static_cast<std::size_t>(pw) * static_cast<std::size_t>(ph), 0.0f);
    for (const GrainLine& line : lines) {
        const float hw = line.halfWidth;
        const float a = line.alpha;
        for (int py = 0; py < ph; ++py) {
            const float cx = line.x0 + line.drift * driftFactor[static_cast<std::size_t>(py)];
            const float xMin = cx - hw;
            const float xMax = cx + hw;
            const int ix0 = std::max(0, static_cast<int>(std::floor(xMin)));
            const int ix1 = std::min(pw - 1, static_cast<int>(std::floor(xMax)));
            float* row = coverage.data() + static_cast<std::size_t>(py) * static_cast<std::size_t>(pw);
            for (int ix = ix0; ix <= ix1; ++ix) {
                const float lo = std::max(xMin, static_cast<float>(ix));
                const float hi = std::min(xMax, static_cast<float>(ix + 1));
                const float c = (hi - lo) * a;
                row[ix] += c * (1.0f - row[ix]);
            }
        }
    }

    QImage mask(pw, ph, QImage::Format_Grayscale8);
    for (int py = 0; py < ph; ++py) {
        uchar* dst = mask.scanLine(py);
        const float* row = coverage.data() + static_cast<std::size_t>(py) * static_cast<std::size_t>(pw);
        for (int px = 0; px < pw; ++px) {
            dst[px] = static_cast<uchar>(std::clamp(static_cast<int>(row[px] * 255.0f + 0.5f), 0, 255));
        }
    }
    return mask;
}

const std::array<QImage, kMipLevelCount>& woodMipMasks()
{
    static const std::array<QImage, kMipLevelCount> masks = [] {
        std::array<QImage, kMipLevelCount> result;
        result[0] = generateCanonicalWoodMask();
        for (int i = 1; i < kMipLevelCount; ++i) {
            result[static_cast<std::size_t>(i)] = result[static_cast<std::size_t>(i - 1)].scaled(
                kWoodMipSizes[static_cast<std::size_t>(i)], Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        return result;
    }();
    return masks;
}

int selectMipLevel(int physicalWidth)
{
    for (int i = kMipLevelCount - 1; i > 0; --i) {
        if (physicalWidth <= kWoodMipSizes[static_cast<std::size_t>(i)].width()) return i;
    }
    return 0;
}

QImage woodSurface(const QSize& size, qreal dpr, const QColor& color)
{
    const int physicalWidth = qMax(1, qCeil(size.width() * dpr));
    const int level = selectMipLevel(physicalWidth);

    // 色とミップレベルごとに着色済み画像をキャッシュする（ズームによるサイズ変化では再生成しない）。
    // QImage なら QApplication 終了後の破棄も描画基盤に依存しない。
    static QCache<quint64, QImage> cache(32 * 1024);
    const quint64 key = (static_cast<quint64>(static_cast<quint32>(level)) << 32)
        | static_cast<quint64>(color.rgba());
    if (const auto* cached = cache.object(key)) return *cached;

    const QImage& mask = woodMipMasks()[static_cast<std::size_t>(level)];
    const int pw = mask.width();
    const int ph = mask.height();
    QImage result(pw, ph, QImage::Format_RGB32);

    // 地色は全域で均一にし、木目の濃淡を 256 段階の LUT で一括合成する。
    const QColor dark = color.darker(190);
    std::array<QRgb, 256> lut{};
    for (int a = 0; a < 256; ++a) {
        const int inv = 255 - a;
        lut[static_cast<std::size_t>(a)] = qRgb(
            (color.red() * inv + dark.red() * a + 127) / 255,
            (color.green() * inv + dark.green() * a + 127) / 255,
            (color.blue() * inv + dark.blue() * a + 127) / 255);
    }

    for (int py = 0; py < ph; ++py) {
        const uchar* src = mask.constScanLine(py);
        auto* dst = reinterpret_cast<QRgb*>(result.scanLine(py));
        for (int px = 0; px < pw; ++px) {
            dst[px] = lut[src[px]];
        }
    }

    const int cost = qMax(1, static_cast<int>(static_cast<qint64>(pw) * ph * 4 / 1024));
    cache.insert(key, new QImage(result), cost);
    return result;
}
}

QMarginsF BoardSurfacePainter::shadowMargins(qreal squareSize)
{
    const qreal depth = surfaceDepth(squareSize);
    const qreal spread = squareSize * kShadowSteps * kShadowSpread;
    return {qMax(0.0, spread - depth * 0.2), qMax(0.0, spread - depth),
            spread + depth * 0.2, spread + depth};
}

void BoardSurfacePainter::draw(QPainter& painter, const QRectF& surface, const QColor& color,
                              bool woodGrain, qreal squareSize)
{
    if (surface.isEmpty()) return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal depth = surfaceDepth(squareSize);

    // 影と側面は直後に surface 全面で上書きされるため、surface の完全に内側（境界 1px を残した矩形）は
    // クリップから除外して 6 回分の不要なオーバードローを省く。
    {
        painter.save();
        const int innerLeft = qCeil(surface.left()) + 1;
        const int innerTop = qCeil(surface.top()) + 1;
        const int innerRight = qFloor(surface.right()) - 1;
        const int innerBottom = qFloor(surface.bottom()) - 1;
        if (innerRight > innerLeft && innerBottom > innerTop) {
            const QRect outer = surface.marginsAdded(shadowMargins(squareSize))
                                    .toAlignedRect().adjusted(-2, -2, 2, 2);
            QRegion ring(outer);
            ring -= QRect(innerLeft, innerTop, innerRight - innerLeft, innerBottom - innerTop);
            painter.setClipRegion(ring, Qt::IntersectClip);
        }
        painter.setPen(Qt::NoPen);
        for (int i = kShadowSteps; i >= 1; --i) {
            const qreal spread = squareSize * i * kShadowSpread;
            painter.setBrush(QColor(25, 30, 20, 7));
            painter.drawRoundedRect(surface.translated(depth * 0.2, depth)
                                        .adjusted(-spread, -spread, spread, spread), 2, 2);
        }
        painter.setBrush(color.darker(140));
        painter.drawRoundedRect(surface.translated(0, depth), 2, 2);
        painter.restore();
    }

    if (woodGrain) {
        const qreal dpr = painter.device()->devicePixelRatioF();
        const QImage texture = woodSurface(surface.size().toSize(), dpr, color);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(surface, texture, QRectF(texture.rect()));
    } else {
        painter.fillRect(surface, color);
    }
    // 上辺・左辺に光、下辺に薄い縁を付ける。先後の反転で光源は動かさない。
    painter.setPen(QPen(QColor(255, 250, 223, 110), qMax(0.6, squareSize / 75.0)));
    painter.drawLine(surface.topLeft() + QPointF(1, 1), surface.topRight() + QPointF(-1, 1));
    painter.drawLine(surface.topLeft() + QPointF(1, 1), surface.bottomLeft() + QPointF(1, -1));
    painter.setPen(QPen(color.darker(120), qMax(0.6, squareSize / 90.0)));
    painter.drawLine(surface.bottomLeft(), surface.bottomRight());
    painter.restore();
}
