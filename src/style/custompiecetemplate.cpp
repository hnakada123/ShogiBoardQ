/// @file custompiecetemplate.cpp
/// @brief 外部制作者向けカスタム駒テンプレート（SVG / PNG）書き出しの実装

#include "custompiecepack.h"

#include "imagefilewriter.h"
#include "piececatalogmeta.h"
#include "piecestandardshape.h"
#include "safepackstorage.h"

#include <QColor>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QTextStream>

namespace {

QByteArray buildSvgTemplate(const PieceCatalogMeta::Entry& piece, const PieceStandardShape& shape)
{
    QByteArray data;
    QTextStream out(&data);
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"45\" height=\"45\" viewBox=\"0 0 45 45\">\n"
        << "  <title>" << QString::fromUtf8(piece.templateKanji) << " (" << piece.id << ")</title>\n"
        << "  <!-- ShogiBoardQ custom piece template (v1). Keep artwork inside the pentagon; shadows are added by the app. -->\n";
    for (const QString& trAttr : shape.transformAttrs) {
        out << "  <g transform=\"" << trAttr.toHtmlEscaped() << "\">\n";
    }
    out << "    <polygon points=\"" << shape.pointsText.toHtmlEscaped()
        << "\" fill=\"#faf2df\" stroke=\"#9b825c\" stroke-width=\"0.55\"/>\n"
        << "    <!-- Optional guide lines (remove or replace when finalizing your artwork) -->\n"
        << "    <g id=\"guide\" fill=\"none\" stroke=\"#8b7355\" stroke-opacity=\"0.35\" stroke-width=\"0.25\" stroke-dasharray=\"1.0,0.8\">\n"
        << "      <line x1=\"22.5\" y1=\"3.5\" x2=\"22.5\" y2=\"41.5\"/>\n"
        << "      <rect x=\"9.9\" y=\"12.15\" width=\"25.2\" height=\"24.75\"/>\n"
        << "    </g>\n"
        << "    <g id=\"artwork\"/>\n";
    for (qsizetype i = 0; i < shape.transformAttrs.size(); ++i) {
        out << "  </g>\n";
    }
    out << "</svg>\n";
    out.flush();
    return data;
}

QImage buildPngTemplate(const PieceCatalogMeta::Entry& piece, const PieceStandardShape& shape)
{
    const int size = CustomPiecePack::kPngTemplateSize;
    QImage image(size, size, QImage::Format_ARGB32);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal scale = static_cast<qreal>(size) / 45.0;
    painter.scale(scale, scale);
    painter.setTransform(shape.transform, true);

    painter.setBrush(QColor(0xfa, 0xf2, 0xdf));
    painter.setPen(QPen(QColor(0x9b, 0x82, 0x5c), 0.55));
    painter.drawPolygon(shape.polygon);

    painter.setPen(QPen(QColor(0x8b, 0x73, 0x55, 110), 0.28, Qt::DashLine));
    painter.setBrush(Qt::NoBrush);
    painter.drawLine(QPointF(22.5, 3.5), QPointF(22.5, 41.5));
    painter.drawRect(QRectF(9.9, 12.15, 25.2, 24.75));

    QFont font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    painter.setPen(QColor(0x55, 0x44, 0x33, 140));
    painter.drawText(QRectF(9.9, 12.15, 25.2, 24.75), Qt::AlignCenter, QString::fromUtf8(piece.templateKanji));
    painter.end();
    return image;
}

} // namespace

bool CustomPiecePack::exportTemplate(const QString& destDirPath, TemplateFormat format, QString* errorOut)
{
    QString canonicalDest;
    if (!SafePackStorage::prepareWritableDirectory(destDirPath, canonicalDest, errorOut)) return false;

    const QDir destDir(canonicalDest);
    const auto& pieces = PieceCatalogMeta::entries();
    for (int i = 0; i < PieceCatalogMeta::kPieceCount; ++i) {
        const PieceCatalogMeta::Entry& piece = pieces[static_cast<std::size_t>(i)];
        const QString id = QString::fromLatin1(piece.id);
        const PieceStandardShape* shape = PieceStandardShape::forPiece(i, false);
        if (!shape) {
            if (errorOut) *errorOut = tr("標準の駒の輪郭を読み込めませんでした: %1").arg(id);
            return false;
        }
        if (format == TemplateFormat::Svg) {
            const QByteArray svg = buildSvgTemplate(piece, *shape);
            if (!SafePackStorage::writeBytesAtomically(
                    destDir.filePath(QStringLiteral("sente_%1.svg").arg(id)), svg, errorOut)) {
                return false;
            }
        } else {
            const QImage png = buildPngTemplate(piece, *shape);
            if (!ImageFileWriter::write(png, destDir.filePath(QStringLiteral("sente_%1.png").arg(id)),
                                        QStringLiteral("png"), errorOut)) {
                return false;
            }
        }
    }

    SafePackStorage::Manifest manifest;
    manifest.name = tr("カスタム駒テンプレート");
    manifest.description = tr("ShogiBoardQ カスタム駒パック仕様（v1）のひな形");
    if (!SafePackStorage::writeBytesAtomically(
            destDir.filePath(QStringLiteral("manifest.json")), SafePackStorage::serializeManifest(manifest), errorOut)) {
        return false;
    }

    const QString ext = format == TemplateFormat::Svg ? QStringLiteral("svg") : QStringLiteral("png");
    const QString readme = QStringLiteral(
        "ShogiBoardQ Custom Piece Pack Template (v1)\n"
        "==========================================\n\n"
        "1. Edit the 15 piece files (sente_<piece>.%1).\n"
        "   - Required 14 pieces: ou, hi, kaku, kin, gin, kei, kyou, fu, ryuu, uma, narigin, narikei, narikyou, to\n"
        "   - Optional: gyoku (falls back to ou if omitted)\n"
        "   - Gote pieces (gote_<piece>.%1) are optional; if omitted, Sente images are rotated 180 degrees.\n"
        "2. Recommended canvas: square (1:1), transparent background, no drop shadow (added by the app).\n"
        "   - For PNG/WebP, 360x360 to 512x512 px is recommended (max 2048x2048 px, max 2 MiB/file).\n"
        "3. Edit manifest.json (optional) to set the display name, author, license, and description.\n"
        "4. Validate via CLI: shogiboardq-cli validate-pieces --directory <this-folder>\n"
        "5. Import from ShogiBoardQ: View -> Board Appearance -> Pieces -> Import...\n").arg(ext);
    return SafePackStorage::writeBytesAtomically(destDir.filePath(QStringLiteral("README.txt")), readme.toUtf8(), errorOut);
}
