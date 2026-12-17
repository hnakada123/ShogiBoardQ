/// @file pieceimageprovider.cpp
/// @brief 駒の画像の解決とキャッシュの実装

#include "pieceimageprovider.h"
#include "boardappearance.h"
#include "piecestylecatalog.h"

#include <QCoreApplication>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QtMath>

namespace {

bool hasVisiblePixels(const QImage& image)
{
    if (image.isNull()) return false;
    const bool directArgb = (image.format() == QImage::Format_ARGB32
                             || image.format() == QImage::Format_ARGB32_Premultiplied);
    const QImage argb = directArgb ? image : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < argb.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(line[x]) > 0) return true;
        }
    }
    return false;
}

/// 先手用アイコンを任意サイズ・高 DPI でも劣化させずに 180° 回転描画する QIconEngine
class RotatedIconEngine final : public QIconEngine
{
public:
    explicit RotatedIconEngine(const QIcon& source)
        : m_source(source)
    {
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        if (!painter || rect.isEmpty()) return;
        painter->save();
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QPointF center = QRectF(rect).center();
        painter->translate(center);
        painter->rotate(180.0);
        painter->translate(-center);
        m_source.paint(painter, rect, Qt::AlignCenter, mode, state);
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        if (size.isEmpty() || scale <= 0.0) return {};
        const QPixmap face = m_source.pixmap(size, scale, mode, state);
        if (face.isNull()) return {};
        const qreal dpr = face.devicePixelRatioF();
        QPixmap rotated(face.size());
        rotated.setDevicePixelRatio(dpr);
        rotated.fill(Qt::transparent);
        QPainter painter(&rotated);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QSizeF logical = rotated.deviceIndependentSize();
        painter.translate(logical.width() / 2.0, logical.height() / 2.0);
        painter.rotate(180.0);
        painter.translate(-logical.width() / 2.0, -logical.height() / 2.0);
        painter.drawPixmap(QPointF(0.0, 0.0), face);
        painter.end();
        return rotated;
    }

    QIconEngine* clone() const override
    {
        return new RotatedIconEngine(m_source);
    }

private:
    QIcon m_source;
};

} // namespace

PieceImageProvider& PieceImageProvider::instance()
{
    // SVGアイコンのキャッシュはGUI基盤より先に破棄する。
    static QPointer<PieceImageProvider> provider;
    if (!provider) {
        provider = new PieceImageProvider;
        provider->setParent(QCoreApplication::instance());
    }
    return *provider;
}

void PieceImageProvider::clearCache()
{
    m_icons.clear();
    m_styleCache.clear();
    m_lastStyle.clear();
    m_lastStyleIcons = nullptr;
}

QIcon PieceImageProvider::icon(Piece piece, bool flipped) const
{
    return iconForStyle(piece, BoardAppearance::instance().pieceStyle(), flipped);
}

QIcon PieceImageProvider::iconForStyle(Piece piece, const QString& currentStyle, bool flipped) const
{
    if (piece == Piece::None) return {};
    const std::size_t pieceIdx = static_cast<std::size_t>(piece);
    if (pieceIdx >= 32 || (pieceIdx & PieceCode::kKindMask) >= static_cast<std::size_t>(kPieceKindCount)) return {};

    const quint64 currentGeneration = PieceStyleCatalog::generation();
    if (m_catalogGeneration != currentGeneration) {
        m_icons.clear();
        m_styleCache.clear();
        m_lastStyle.clear();
        m_lastStyleIcons = nullptr;
        m_catalogGeneration = currentGeneration;
    }

    StyleIcons* bucket = (m_lastStyleIcons && m_lastStyle == currentStyle) ? m_lastStyleIcons : nullptr;
    if (!bucket) {
        auto styleIt = m_styleCache.find(currentStyle);
        if (styleIt == m_styleCache.end()) {
            styleIt = m_styleCache.insert(currentStyle, StyleIcons{});
        }
        m_lastStyle = currentStyle;
        m_lastStyleIcons = &styleIt.value();
        bucket = m_lastStyleIcons;
    }

    auto& loaded = flipped ? bucket->flippedLoaded : bucket->normalLoaded;
    auto& iconSlots = flipped ? bucket->flipped : bucket->normal;
    if (loaded[pieceIdx]) return iconSlots[pieceIdx];

    // 画像のファイル名（PieceKind の順。玉は先手が「王」、後手が「玉」）
    static constexpr const char* kNames[kPieceKindCount] = {
        "fu", "kyou", "kei", "gin", "kin", "kaku", "hi", "ou",
        "to", "narikyou", "narikei", "narigin", "uma", "ryuu"};
    const PieceKind kind = pieceKind(piece);
    const char* name = (kind == PieceKind::King && isWhitePiece(piece)) ? "gyoku" : kNames[static_cast<int>(kind)];

    const bool gote = (isBlackPiece(piece) == flipped);
    const PieceStyleCatalog::ResolvedPiece resolved =
        PieceStyleCatalog::resolvePiece(currentStyle, QLatin1String(name), gote);
    const QString cacheKey = resolved.rotate180
        ? resolved.filePath + QStringLiteral("|180")
        : resolved.filePath;

    QIcon result;
    auto it = m_icons.constFind(cacheKey);
    if (it != m_icons.constEnd()) {
        result = it.value();
    } else {
        QIcon baseIcon(resolved.filePath);
        // 外部ファイルの破損等で描画できない場合は標準の駒へ安全にフォールバックする。
        if (!resolved.filePath.startsWith(QLatin1String(":/"))) {
            const QPixmap probe = baseIcon.pixmap(45, 45);
            if (probe.isNull() || !hasVisiblePixels(probe.toImage())) {
                const QString side = gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_");
                const QString fallbackPath = QStringLiteral(":/pieces/") + side + QLatin1String(name) + QStringLiteral("45.svg");
                auto fallbackIt = m_icons.constFind(fallbackPath);
                if (fallbackIt != m_icons.constEnd()) {
                    result = fallbackIt.value();
                } else {
                    result = QIcon(fallbackPath);
                    m_icons.insert(fallbackPath, result);
                }
                iconSlots[pieceIdx] = result;
                loaded[pieceIdx] = true;
                return result;
            }
        }

        result = resolved.rotate180 ? QIcon(new RotatedIconEngine(baseIcon)) : baseIcon;
        m_icons.insert(cacheKey, result);
    }

    iconSlots[pieceIdx] = result;
    loaded[pieceIdx] = true;
    return result;
}
