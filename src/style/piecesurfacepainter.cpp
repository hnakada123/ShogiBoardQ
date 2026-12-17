/// @file piecesurfacepainter.cpp
/// @brief 制作する駒の木地の描画

#include "piecesurfacepainter.h"

#include "piecegraingenerator.h"
#include "piecesetrecipe.h"
#include "piecestandardshape.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

void PieceSurfacePainter::begin(QPainter& painter, const PieceStandardShape& shape, int pixelSize)
{
    const qreal scale = static_cast<qreal>(pixelSize) / 45.0;
    painter.scale(scale, scale);
    painter.setTransform(shape.transform, true);
}

QPen PieceSurfacePainter::edgePen(const PieceSetRecipe& recipe)
{
    const qreal edgeW = qBound(PieceSetRecipe::kMinEdgeWidth, recipe.edgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    return edgeW > 0.001 ? QPen(recipe.edgeColor, edgeW) : QPen(Qt::NoPen);
}

void PieceSurfacePainter::paint(QPainter& painter, const PieceSetRecipe& recipe, const PieceStandardShape& shape,
                                int pieceIndex, bool gote)
{
    const QRectF polyBounds = shape.polygon.boundingRect();
    if (recipe.useGradient) {
        // 後手は 180° 回転されるためローカル Y 向きを反転させ、画面上で常に上→下の光源に揃える
        QLinearGradient grad(0.0, gote ? polyBounds.bottom() : polyBounds.top(),
                             0.0, gote ? polyBounds.top() : polyBounds.bottom());
        grad.setColorAt(0.0, recipe.surfaceTop);
        grad.setColorAt(1.0, recipe.surfaceBottom);
        painter.setBrush(grad);
    } else {
        painter.setBrush(recipe.surfaceTop);
    }
    painter.setPen(edgePen(recipe));
    painter.drawPolygon(shape.polygon);

    const QString seedKey = (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
        + PieceSetRecipe::pieceId(pieceIndex) + QStringLiteral("45.svg");
    const auto strokes =
        PieceGrainGenerator::buildStrokes(seedKey, recipe.grainPattern, recipe.grainColor, recipe.grainDensity);
    if (strokes.isEmpty()) return;

    QPainterPath outline;
    outline.addPolygon(shape.polygon);
    outline.closeSubpath();
    painter.save();
    painter.setClipPath(outline);
    for (const auto& s : strokes) {
        QColor col = s.color;
        col.setAlphaF(static_cast<float>(qBound(0.0, s.opacity, 1.0)));
        if (s.strokeWidth > 0.0) {
            QPen pen(col, s.strokeWidth);
            pen.setCapStyle(Qt::FlatCap);
            painter.strokePath(s.path, pen);
        } else {
            painter.fillPath(s.path, col);
        }
    }
    painter.restore();
}
