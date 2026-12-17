#include "piecepainter.h"

#include <QCache>
#include <QFont>
#include <QFontMetrics>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPixmapCache>
#include <QtMath>

#include <cmath>

namespace {
int pieceSize(qreal cellSize, const BoardVisuals& visuals)
{
    return qMax(1, qRound(cellSize * visuals.normalized().pieceScale / 100.0));
}

// 影の張り出し用に駒画像の周囲へ確保する余白
int piecePadding(int size)
{
    return qMax(2, qCeil(size * 0.07));
}

// 描いた駒画像を QPixmapCache から探す条件
struct RenderKey {
    qint64 icon = 0;
    int size = 0;
    qreal dpr = 0;
    bool shadow = false;
    bool operator==(const RenderKey& other) const
    {
        return icon == other.icon && size == other.size && dpr == other.dpr && shadow == other.shadow;
    }
};

size_t qHash(const RenderKey& key, size_t seed = 0)
{
    return qHashMulti(seed, key.icon, key.size, key.dpr, key.shadow);
}

// 持駒スタック（重ね駒＋枚数バッジ）を QPixmapCache から探す条件
struct StackKey {
    qint64 icon = 0;
    int count = 0;
    int cellWidth = 0;
    int areaPhysW = 0;
    int areaPhysH = 0;
    qreal dpr = 0;
    int pieceScale = 0;
    bool shadow = false;
    QRgb cardBackground = 0;
    QRgb cardBorder = 0;
    QRgb nameText = 0;
    QFont badgeBaseFont;

    bool operator==(const StackKey& other) const
    {
        return icon == other.icon && count == other.count && cellWidth == other.cellWidth
            && areaPhysW == other.areaPhysW && areaPhysH == other.areaPhysH && dpr == other.dpr
            && pieceScale == other.pieceScale && shadow == other.shadow
            && cardBackground == other.cardBackground && cardBorder == other.cardBorder
            && nameText == other.nameText && badgeBaseFont == other.badgeBaseFont;
    }
};

size_t qHash(const StackKey& key, size_t seed = 0)
{
    return qHashMulti(seed, key.icon, key.count, key.cellWidth, key.areaPhysW, key.areaPhysH,
                      key.dpr, key.pieceScale, key.shadow, key.cardBackground, key.cardBorder,
                      key.nameText, key.badgeBaseFont);
}

// 回転・拡大縮小が掛かっていない painter へ、物理ピクセル境界に揃えた 1:1 高速ブリットで pixmap を貼る。
void blitPixmapSnapped(QPainter& painter, const QPointF& logicalTopLeft, const QPixmap& pixmap, qreal dpr)
{
    const QTransform& tx = painter.transform();
    if (tx.type() <= QTransform::TxTranslate) {
        const QTransform device = painter.deviceTransform();
        const qreal originPhysX = device.dx() - tx.dx() * dpr;
        const qreal originPhysY = device.dy() - tx.dy() * dpr;
        const qreal phaseX = originPhysX - std::floor(originPhysX);
        const qreal phaseY = originPhysY - std::floor(originPhysY);
        const qreal rawPhysX = (logicalTopLeft.x() + tx.dx()) * dpr;
        const qreal rawPhysY = (logicalTopLeft.y() + tx.dy()) * dpr;
        const qreal snappedX = std::round(rawPhysX + phaseX) - phaseX;
        const qreal snappedY = std::round(rawPhysY + phaseY) - phaseY;

        painter.save();
        painter.resetTransform();
        painter.scale(1.0 / dpr, 1.0 / dpr);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        if (qFuzzyIsNull(phaseX) && qFuzzyIsNull(phaseY)) {
            painter.drawPixmap(QRect(static_cast<int>(snappedX), static_cast<int>(snappedY),
                                     pixmap.width(), pixmap.height()),
                               pixmap, pixmap.rect());
        } else {
            painter.drawPixmap(QRectF(snappedX, snappedY, pixmap.width(), pixmap.height()),
                               pixmap, QRectF(pixmap.rect()));
        }
        painter.restore();
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawPixmap(logicalTopLeft, pixmap);
    painter.restore();
}

QPixmap renderedPiece(const QIcon& icon, int size, qreal dpr, bool shadow)
{
    // 駒を描くたびに文字列のキーを組み立てると重いので、条件ごとに QPixmapCache の鍵を覚える。
    // 画像そのものは QPixmapCache に任せる（GUI の終了後に QPixmap を残さない）。
    static QHash<RenderKey, QPixmapCache::Key> keys;
    constexpr qsizetype kMaxKeys = 4096;
    const RenderKey renderKey{icon.cacheKey(), size, dpr, shadow};
    QPixmap result;
    if (const auto it = keys.constFind(renderKey); it != keys.cend() && QPixmapCache::find(*it, &result))
        return result;
    const QPixmap face = icon.pixmap(QSize(size, size), dpr, QIcon::Normal, QIcon::On);
    const int pad = piecePadding(size);
    result = QPixmap(qCeil((size + 2 * pad) * dpr), qCeil((size + 2 * pad) * dpr));
    result.setDevicePixelRatio(dpr);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF target(pad, pad, size, size);
    if (shadow) {
        QPixmap mask(face.size());
        mask.setDevicePixelRatio(dpr);
        mask.fill(Qt::transparent);
        QPainter maskPainter(&mask);
        maskPainter.drawPixmap(QPointF(), face);
        maskPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        maskPainter.fillRect(QRectF(QPointF(), mask.deviceIndependentSize()), QColor(45, 30, 14, 130));
        maskPainter.end();
        // 透過輪郭を周囲に重ねてぼかす。駒画像の回転とは独立した画面方向の影。
        const qreal blur = qMax(0.45, size * 0.013);
        painter.setOpacity(0.10);
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                painter.drawPixmap(target.translated(size * 0.014 + x * blur, size * 0.032 + y * blur),
                                   mask, QRectF(mask.rect()));
        painter.setOpacity(1);
    }
    painter.drawPixmap(target, face, QRectF(face.rect()));
    painter.end();
    if (keys.size() >= kMaxKeys) keys.clear();
    keys.insert(renderKey, QPixmapCache::insert(result));
    return result;
}
void drawStackBadge(QPainter& painter, int count, int cellWidth, const QRectF& localArea,
                    const QRectF& topRect, const BoardColors& colors)
{
    const qreal margin = qMax(1.0, cellWidth * 0.02);
    QFont f = painter.font();
    int px = qBound(6, int(cellWidth * 0.34), 48);
    f.setPixelSize(px);
    f.setBold(true);
    painter.setFont(f);

    const QString text = QString::number(count);
    QFontMetrics fm(f);
    const int padX = qMax(1, cellWidth / 18);
    const int padY = qMax(1, cellWidth / 22);
    QSize tsz = fm.size(Qt::TextSingleLine, text);

    const int maxBadgeW = qFloor(localArea.width() - 2 * margin);
    const int maxBadgeH = qFloor(localArea.height() - 2 * margin);
    while (px > 1 && (tsz.width() + padX * 2 > maxBadgeW || tsz.height() + padY * 2 > maxBadgeH)) {
        f.setPixelSize(--px);
        fm = QFontMetrics(f);
        tsz = fm.size(Qt::TextSingleLine, text);
    }
    painter.setFont(f);

    QRectF badge(0, 0, tsz.width() + padX * 2, tsz.height() + padY * 2);
    badge.moveBottomRight(QPointF(
        qBound(localArea.left() + margin + badge.width(), topRect.right() - margin, localArea.right() - margin),
        qBound(localArea.top() + margin + badge.height(), topRect.bottom() - margin, localArea.bottom() - margin)));

    const qreal radius = qMin(badge.width(), badge.height()) * 0.35;
    QPen outline(colors.cardBorder, qMax(1.0, cellWidth / 60.0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(colors.cardBackground);
    painter.drawRoundedRect(badge, radius, radius);

    painter.setPen(outline);
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(badge, radius, radius);

    painter.setPen(colors.nameText);
    painter.drawText(badge, Qt::AlignCenter, text);
}

QPixmap renderStackPixmap(const QIcon& icon, int count, int cellWidth, const QSizeF& areaSize,
                          int areaPhysW, int areaPhysH, qreal dpr, const BoardVisuals& normalizedVisuals,
                          const BoardColors& colors, const QFont& baseFont)
{
    const auto rendered = PiecePainter::image(icon, cellWidth, normalizedVisuals, dpr);
    if (rendered.bounds.isEmpty()) return {};
    const QSizeF canvas = rendered.pixmap.deviceIndependentSize();
    const QPointF center(canvas.width() / 2, canvas.height() / 2);
    // 影の右下への張り出しも左右・上下に同じ幅を予約し、駒本体は中央に保つ。
    const qreal width = 2 * qMax(center.x() - rendered.bounds.left(), rendered.bounds.right() - center.x());
    const qreal height = 2 * qMax(center.y() - rendered.bounds.top(), rendered.bounds.bottom() - center.y());
    const int visible = qMin(count, 3);
    const int steps = visible - 1;
    const qreal minSpread = cellWidth * 0.02 * steps;
    const qreal fit = qMin(1.0, qMin((areaSize.width() - minSpread) / width, areaSize.height() / height));
    const qreal spread = qMin(cellWidth * 0.05 * steps, qMax(0.0, areaSize.width() - width * fit));
    const QRectF localArea(QPointF(0, 0), areaSize);
    QRectF base(QPointF(), canvas * fit);
    base.moveCenter(localArea.center() + QPointF(spread / 2, 0));

    QPixmap stackPixmap(areaPhysW, areaPhysH);
    stackPixmap.setDevicePixelRatio(dpr);
    stackPixmap.fill(Qt::transparent);
    QPainter stackPainter(&stackPixmap);
    stackPainter.setFont(baseFont);
    stackPainter.setClipRect(localArea);
    stackPainter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    stackPainter.setRenderHint(QPainter::Antialiasing, true);

    // 奥(左)→手前(右)。表示は最大 visible 枚に限定
    for (int i = 0; i < visible; ++i) {
        const qreal shift = steps > 0 ? spread * (steps - i) / steps : 0;
        stackPainter.drawPixmap(base.translated(-shift, 0), rendered.pixmap, QRectF(rendered.pixmap.rect()));
    }

    if (count >= 2) {
        const QRectF topRect(base.topLeft() + rendered.bounds.topLeft() * fit, rendered.bounds.size() * fit);
        drawStackBadge(stackPainter, count, cellWidth, localArea, topRect, colors);
    }
    return stackPixmap;
}

}

PiecePainter::Image PiecePainter::image(const QIcon& icon, qreal cellSize,
                                        const BoardVisuals& visuals, qreal dpr)
{
    if (icon.isNull() || cellSize <= 0) return {};
    const auto pixmap = renderedPiece(icon, pieceSize(cellSize, visuals), dpr, visuals.pieceShadow);
    // 画像そのものはQPixmapCacheに任せ、GUI終了後も安全な矩形だけを保持する。
    static QCache<qint64, QRectF> boundsCache(256);
    const qint64 key = pixmap.cacheKey();
    if (const auto* bounds = boundsCache.object(key)) return {pixmap, *bounds};

    const QImage raw = pixmap.toImage();
    const bool directArgb = (raw.format() == QImage::Format_ARGB32
                             || raw.format() == QImage::Format_ARGB32_Premultiplied);
    const QImage pixels = directArgb ? raw : raw.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int left = pixels.width(), top = pixels.height(), right = -1, bottom = -1;
    for (int y = 0; y < pixels.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            if (qAlpha(row[x]) == 0) continue;
            left = qMin(left, x);
            top = qMin(top, y);
            right = qMax(right, x);
            bottom = qMax(bottom, y);
        }
    }
    const QRectF bounds = right < left ? QRectF()
        : QRectF(left / dpr, top / dpr, (right - left + 1) / dpr, (bottom - top + 1) / dpr);
    boundsCache.insert(key, new QRectF(bounds));
    return {pixmap, bounds};
}

void PiecePainter::draw(QPainter& painter, const QIcon& icon, const QRectF& cell, const BoardVisuals& visuals)
{
    if (icon.isNull() || cell.isEmpty()) return;
    const int size = pieceSize(qMin(cell.width(), cell.height()), visuals);
    const qreal dpr = painter.device()->devicePixelRatioF();
    const auto pixmap = renderedPiece(icon, size, dpr, visuals.pieceShadow);
    const QSizeF renderedSize = pixmap.deviceIndependentSize();
    const QPointF pos = cell.center() - QPointF(renderedSize.width() / 2, renderedSize.height() / 2);
    blitPixmapSnapped(painter, pos, pixmap, dpr);
}

QRectF PiecePainter::paintedRect(const QRectF& cell, const BoardVisuals& visuals)
{
    if (cell.isEmpty()) return {};
    const int size = pieceSize(qMin(cell.width(), cell.height()), visuals);
    // 画像は物理画素へ切り上げて作るため、その分の1ピクセルを足す。
    const qreal side = size + 2 * piecePadding(size) + 1;
    QRectF rect(0, 0, side, side);
    rect.moveCenter(cell.center());
    return rect;
}

void PiecePainter::drawStack(QPainter& painter, const QIcon& icon, int count, int cellWidth, const QRectF& area,
                             const BoardVisuals& visuals, const BoardColors& colors)
{
    if (count <= 0 || icon.isNull() || area.isEmpty()) return;

    const qreal dpr = painter.device()->devicePixelRatioF();
    const int areaPhysW = qMax(1, qCeil(area.width() * dpr));
    const int areaPhysH = qMax(1, qCeil(area.height() * dpr));
    const BoardVisuals normalizedVisuals = visuals.normalized();
    const bool hasBadge = count >= 2;
    QFont badgeKeyFont;
    if (hasBadge) {
        badgeKeyFont = painter.font();
        badgeKeyFont.setPixelSize(12);
        badgeKeyFont.setBold(true);
    }

    static QHash<StackKey, QPixmapCache::Key> stackKeys;
    constexpr qsizetype kMaxStackKeys = 1024;
    const StackKey stackKey{
        icon.cacheKey(),
        count,
        cellWidth,
        areaPhysW,
        areaPhysH,
        dpr,
        normalizedVisuals.pieceScale,
        normalizedVisuals.pieceShadow,
        hasBadge ? colors.cardBackground.rgba() : 0,
        hasBadge ? colors.cardBorder.rgba() : 0,
        hasBadge ? colors.nameText.rgba() : 0,
        badgeKeyFont,
    };

    QPixmap cachedStack;
    if (const auto it = stackKeys.constFind(stackKey);
        it != stackKeys.cend() && QPixmapCache::find(*it, &cachedStack)) {
        blitPixmapSnapped(painter, area.topLeft(), cachedStack, dpr);
        return;
    }

    const QPixmap stackPixmap = renderStackPixmap(icon, count, cellWidth, area.size(), areaPhysW, areaPhysH,
                                                  dpr, normalizedVisuals, colors, painter.font());
    if (stackPixmap.isNull()) return;

    if (stackKeys.size() >= kMaxStackKeys) stackKeys.clear();
    stackKeys.insert(stackKey, QPixmapCache::insert(stackPixmap));
    blitPixmapSnapped(painter, area.topLeft(), stackPixmap, dpr);
}
