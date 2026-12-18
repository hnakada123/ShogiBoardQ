/// @file piecesvgserializer.cpp
/// @brief 駒面のパス化 SVG シリアライズと単一駒のライブプレビュー描画の実装

#include "piecesvgserializer.h"

#include "piecegraingenerator.h"
#include "piecelettering.h"
#include "piecesetrecipe.h"
#include "piecestandardshape.h"
#include "piecesurfacepainter.h"

#include <QPainter>
#include <QPixmap>
#include <QTextStream>

#include <cstddef>

namespace PieceSvgSerializer {

QPen thickeningPen(const QColor& ink, qreal width)
{
    if (width <= 0.0) return Qt::NoPen;
    return QPen(ink, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

QString painterPathToSvgData(const QPainterPath& path)
{
    QString data;
    QTextStream out(&data);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out.setRealNumberPrecision(3);
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            out << "M" << e.x << " " << e.y;
        } else if (e.isLineTo()) {
            out << "L" << e.x << " " << e.y;
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            const QPainterPath::Element c = path.elementAt(++i);
            const QPainterPath::Element end = path.elementAt(++i);
            out << "C" << e.x << " " << e.y << " " << c.x << " " << c.y << " " << end.x << " " << end.y;
        }
    }
    out.flush();
    return data;
}

QIcon renderSinglePreview(const PieceSetRecipe& recipe, const PieceStandardShape& shape,
                          const QPainterPath& glyphPath, int pieceIndex, bool gote, int pixelSize)
{
    QPixmap pixmap(pixelSize, pixelSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    PieceSurfacePainter::begin(painter, shape, pixelSize);
    PieceSurfacePainter::paint(painter, recipe, shape, pieceIndex, gote);

    if (!glyphPath.isEmpty()) {
        const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;
        painter.setPen(thickeningPen(ink, PieceLettering::thickeningWidth(recipe)));
        painter.setBrush(ink);
        painter.drawPath(glyphPath);
    }
    painter.end();
    return QIcon(pixmap);
}

QByteArray serializeSvgPiece(const PieceSetRecipe& recipe, const PieceStandardShape& shape,
                             const QPainterPath& glyphPath, int pieceIndex, bool gote)
{
    const QString pieceId = PieceSetRecipe::pieceId(pieceIndex);
    const QString label = recipe.labels[static_cast<std::size_t>(pieceIndex)].trimmed();
    const QString titleText = ((gote ? QStringLiteral("後手 ") : QStringLiteral("先手 ")) + label).toHtmlEscaped();

    const QString seedKey = (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
        + pieceId + QStringLiteral("45.svg");
    const auto strokes =
        PieceGrainGenerator::buildStrokes(seedKey, recipe.grainPattern, recipe.grainColor, recipe.grainDensity);
    const auto clippedGrain = PieceGrainGenerator::clipToPolygon(strokes, shape.polygon);

    const qreal edgeW = qBound(PieceSetRecipe::kMinEdgeWidth, recipe.edgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;

    QByteArray data;
    QTextStream out(&data);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"45\" height=\"45\" viewBox=\"0 0 45 45\">\n"
        << "  <title>" << titleText << "</title>\n";

    if (recipe.useGradient) {
        // 後手は 180° 回転変換が入るため y1="100%" y2="0%" とし、画面上で上→下の光源方向を先手と統一する
        out << "  <defs>\n"
            << "    <linearGradient id=\"surface\" x1=\"0%\" y1=\"" << (gote ? "100%" : "0%")
            << "\" x2=\"0%\" y2=\"" << (gote ? "0%" : "100%") << "\">\n"
            << "      <stop offset=\"0%\" stop-color=\"" << recipe.surfaceTop.name(QColor::HexRgb) << "\" />\n"
            << "      <stop offset=\"100%\" stop-color=\"" << recipe.surfaceBottom.name(QColor::HexRgb) << "\" />\n"
            << "    </linearGradient>\n"
            << "  </defs>\n";
    }

    for (const QString& trAttr : shape.transformAttrs) {
        out << "  <g transform=\"" << trAttr.toHtmlEscaped() << "\">\n";
    }

    out << "    <polygon points=\"" << shape.pointsText.toHtmlEscaped()
        << "\" fill=\"" << (recipe.useGradient ? QStringLiteral("url(#surface)") : recipe.surfaceTop.name(QColor::HexRgb))
        << "\"";
    if (edgeW > 0.001) {
        out.setRealNumberPrecision(2);
        out << " stroke=\"" << recipe.edgeColor.name(QColor::HexRgb) << "\" stroke-width=\"" << edgeW << "\"";
    } else {
        out << " stroke=\"none\"";
    }
    out << " />\n";

    if (!clippedGrain.isEmpty()) {
        out << "    <g>\n";
        out.setRealNumberPrecision(4);
        for (const auto& g : clippedGrain) {
            out << "      <path d=\"" << g.svgPathData << "\" fill=\"" << g.color.name(QColor::HexRgb)
                << "\" opacity=\"" << g.opacity << "\" />\n";
        }
        out << "    </g>\n";
    }

    const QString glyphData = painterPathToSvgData(glyphPath);
    out << "    <path fill=\"" << ink.name(QColor::HexRgb) << "\" fill-rule=\"nonzero\"";
    const qreal thickening = PieceLettering::thickeningWidth(recipe);
    if (thickening > 0.0) {
        out.setRealNumberPrecision(3);
        out << " stroke=\"" << ink.name(QColor::HexRgb) << "\" stroke-width=\"" << thickening
            << "\" stroke-linejoin=\"round\" stroke-linecap=\"round\"";
    }
    out << " d=\"" << glyphData << "\" />\n";

    for (qsizetype i = 0; i < shape.transformAttrs.size(); ++i) {
        out << "  </g>\n";
    }
    out << "</svg>\n";
    out.flush();
    return data;
}

} // namespace PieceSvgSerializer
