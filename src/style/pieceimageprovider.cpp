/// @file pieceimageprovider.cpp
/// @brief 駒の画像の解決とキャッシュの実装

#include "pieceimageprovider.h"
#include "boardappearance.h"
#include "boundedfile.h"
#include "custompiecepack.h"
#include "piececatalogmeta.h"
#include "piecepackrepository.h"
#include "piecestylecatalog.h"
#include "safepackstorage.h"
#include "safesvg.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QIconEngine>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QPointer>
#include <QtMath>

namespace {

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

bool loadExternalPieceIcon(const QString& filePath, const QString& currentStyle, QIcon& outIcon)
{
    QByteArray bytes;
    if (BoundedFile::read(filePath, CustomPiecePack::kMaxImageBytes, bytes) != BoundedFile::Result::Ok
        || bytes.isEmpty()) {
        return false;
    }
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    if (suffix == QLatin1String("svg")) {
        const SafeSvg::Policy policy = CustomPiecePack::isCustomStyleId(currentStyle)
            ? SafeSvg::Policy::StrictCustom
            : SafeSvg::Policy::BundledPiece;
        QString svgError;
        if (!SafeSvg::validateSvgBytes(bytes, policy, svgError)) return false;
        const QImage probe = SafeSvg::renderSvgBytes(bytes, QSize(45, 45));
        if (probe.isNull() || !SafePackStorage::hasVisiblePixels(probe)) return false;
        outIcon = SafeSvg::createMemorySvgIcon(bytes);
        return true;
    }
    if (suffix == QLatin1String("png") || suffix == QLatin1String("webp")) {
        QBuffer buffer(&bytes);
        if (!buffer.open(QIODevice::ReadOnly)) return false;
        QImageReader reader(&buffer);
        reader.setDecideFormatFromContent(true);
        reader.setAllocationLimit(32);
        const QByteArray detected = reader.format().toLower();
        const QSize size = reader.size();
        if (detected != suffix.toLatin1() || !size.isValid() || size.width() <= 0 || size.height() <= 0
            || size.width() > CustomPiecePack::kMaxRasterDimension
            || size.height() > CustomPiecePack::kMaxRasterDimension) {
            return false;
        }
        const QImage img = reader.read();
        if (img.isNull() || !SafePackStorage::hasVisiblePixels(img)) return false;
        outIcon = QIcon(QPixmap::fromImage(img));
        return true;
    }
    return false;
}

} // namespace

PieceImageProvider::PieceImageProvider()
{
    connect(&PiecePackRepository::instance(), &PiecePackRepository::packsInvalidated,
            this, &PieceImageProvider::clearCache);
}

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

    const char* name = PieceCatalogMeta::idForPiece(piece);
    if (!name) return {};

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
        QIcon baseIcon;
        bool loadedOk = true;
        if (resolved.filePath.startsWith(QLatin1String(":/"))) {
            baseIcon = QIcon(resolved.filePath);
        } else {
            // 外部ファイル（カスタム駒・同梱外部駒）は必ずメモリへ有界読込＋SVG/ラスター安全性検証を
            // 通し、生ファイルパスを QIcon/QtSvg へ直接渡さない（H1）
            loadedOk = loadExternalPieceIcon(resolved.filePath, currentStyle, baseIcon);
        }
        // 外部ファイルの破損・検証失敗時は標準の駒へ安全にフォールバックする。
        if (!loadedOk) {
            const QString fallbackPath = PieceCatalogMeta::standardResourcePath(QString::fromLatin1(name), gote);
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

        result = resolved.rotate180 ? QIcon(new RotatedIconEngine(baseIcon)) : baseIcon;
        m_icons.insert(cacheKey, result);
    }

    iconSlots[pieceIdx] = result;
    loaded[pieceIdx] = true;
    return result;
}
