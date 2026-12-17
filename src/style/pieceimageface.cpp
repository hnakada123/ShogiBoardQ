/// @file pieceimageface.cpp
/// @brief 画像の駒1枚の描画

#include "pieceimageface.h"

#include "piecestandardshape.h"
#include "piecesurfacepainter.h"

#include <QPainter>

#include <cmath>

namespace {

using ImageFace = PieceSetRecipe::ImageFace;

/// 重ねる文字の、1字の枠の1辺（五角形の座標。文字の大きさ 100 % のとき）
constexpr qreal kLabelSide = 9.0;
/// 字と字の間（1字の枠に対する割合）
constexpr qreal kLabelGap = 0.06;
/// 文字を置く高さ（下に置くときの下端・上に置くときの上端）
constexpr qreal kLabelBottomY = 41.3;
constexpr qreal kLabelTopY = 6.0;
/// 文字を並べられる幅（駒は肩から底へ広がる）
constexpr qreal kLabelBottomWidth = 27.0;
constexpr qreal kLabelTopWidth = 19.0;
/// 文字の縁取りの太さ（1字の枠に対する割合）
constexpr qreal kLabelHaloRatio = 0.2;
/// 「木地の駒の上に載せる」画像の枠（五角形の外接矩形から内へ入れる量と上下の端）
constexpr qreal kSurfaceInsetX = 5.5;
constexpr qreal kSurfaceTopY = 8.0;
constexpr qreal kSurfaceBottomY = 41.0;
/// 画像の枠と文字の間
constexpr qreal kSurfaceLabelGap = 0.8;

/// 重ねる文字の配置
struct LabelLayout {
    bool shown = false;
    qreal side = 0.0;      ///< 1字の枠の1辺
    qreal centerY = 0.0;   ///< 字の中心の高さ
};

LabelLayout labelLayout(const ImageFace& face, qsizetype glyphCount)
{
    LabelLayout layout;
    if (!face.showsLabel() || glyphCount <= 0) return layout;
    const bool bottom = face.label == ImageFace::LabelPlace::Bottom;
    const qreal wanted = kLabelSide
        * qBound(ImageFace::kMinLabelSizePercent, face.labelSizePercent, ImageFace::kMaxLabelSizePercent) / 100.0;
    const qreal slotCount = static_cast<qreal>(glyphCount) + kLabelGap * static_cast<qreal>(glyphCount - 1);
    layout.shown = true;
    layout.side = qMin(wanted, (bottom ? kLabelBottomWidth : kLabelTopWidth) / slotCount);
    layout.centerY = bottom ? (kLabelBottomY - layout.side / 2.0) : (kLabelTopY + layout.side / 2.0);
    return layout;
}

/// 画像を描く矩形（五角形の座標）
QRectF imageRect(const ImageFace& face, const QRectF& polyBounds, const LabelLayout& label)
{
    QRectF box = polyBounds;
    if (face.fit == ImageFace::Fit::OnSurface) {
        box = QRectF(QPointF(polyBounds.left() + kSurfaceInsetX, kSurfaceTopY),
                     QPointF(polyBounds.right() - kSurfaceInsetX, kSurfaceBottomY));
        // 文字のある側を空ける
        if (label.shown && face.label == ImageFace::LabelPlace::Bottom) {
            box.setBottom(kLabelBottomY - label.side - kSurfaceLabelGap);
        } else if (label.shown) {
            box.setTop(kLabelTopY + label.side + kSurfaceLabelGap);
        }
    }
    const qreal imageW = static_cast<qreal>(face.source.width());
    const qreal imageH = static_cast<qreal>(face.source.height());
    const qreal fitX = box.width() / imageW;
    const qreal fitY = box.height() / imageH;
    const qreal base = face.fit == ImageFace::Fit::OnSurface ? qMin(fitX, fitY) : qMax(fitX, fitY);
    const qreal scale =
        base * qBound(ImageFace::kMinScalePercent, face.scalePercent, ImageFace::kMaxScalePercent) / 100.0;
    const QPointF center = box.center()
        + QPointF(polyBounds.width() * qBound(ImageFace::kMinOffsetPercent, face.offsetXPercent,
                                              ImageFace::kMaxOffsetPercent) / 100.0,
                  polyBounds.height() * qBound(ImageFace::kMinOffsetPercent, face.offsetYPercent,
                                               ImageFace::kMaxOffsetPercent) / 100.0);
    const QSizeF size(imageW * scale, imageH * scale);
    return QRectF(center.x() - size.width() / 2.0, center.y() - size.height() / 2.0, size.width(), size.height());
}

/// 描く大きさ（画素）に近づけた画像。大きく縮めるときは、描く前になめらかに縮めておく
QImage sourceForDeviceSize(const QImage& source, const QSizeF& deviceSize)
{
    const int width = qMax(1, static_cast<int>(std::lround(deviceSize.width())));
    const int height = qMax(1, static_cast<int>(std::lround(deviceSize.height())));
    if (source.width() <= width * 3 / 2) return source;
    return source.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

void paintImage(QPainter& painter, const ImageFace& face, const PieceStandardShape& shape, bool gote,
                const LabelLayout& label, qreal deviceScale)
{
    const QRectF polyBounds = shape.polygon.boundingRect();
    const QRectF target = imageRect(face, polyBounds, label);
    QPainterPath outline;
    outline.addPolygon(shape.polygon);
    outline.closeSubpath();

    painter.save();
    painter.setClipPath(outline);
    if (gote && face.uprightForGote) {
        const QPointF pivot = face.fit == ImageFace::Fit::Cover ? polyBounds.center() : target.center();
        painter.translate(pivot);
        painter.rotate(180.0);
        painter.translate(-pivot);
    }
    painter.drawImage(target, sourceForDeviceSize(face.source, target.size() * deviceScale));
    painter.restore();
}

/// 文字の色と明るさが逆の、縁取りの色
QColor haloColorFor(const QColor& ink)
{
    QColor halo = ink.lightnessF() < 0.5f ? QColor(255, 253, 245) : QColor(28, 22, 16);
    halo.setAlphaF(0.92f);
    return halo;
}

void paintLabel(QPainter& painter, const PieceSetRecipe& recipe, const PieceStandardShape& shape, int pieceIndex,
                const LabelLayout& label, const QList<QPainterPath>& glyphs)
{
    if (!label.shown) return;
    const qreal step = label.side * (1.0 + kLabelGap);
    const qreal total = step * static_cast<qreal>(glyphs.size()) - label.side * kLabelGap;
    qreal centerX = shape.polygon.boundingRect().center().x() - total / 2.0 + label.side / 2.0;

    QPainterPath text;
    text.setFillRule(Qt::WindingFill);
    for (const QPainterPath& glyph : glyphs) {
        QTransform place;
        place.translate(centerX, label.centerY);
        place.scale(label.side, label.side);
        text.addPath(place.map(glyph));
        centerX += step;
    }

    const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;
    QPainterPath outline;
    outline.addPolygon(shape.polygon);
    outline.closeSubpath();
    painter.save();
    painter.setClipPath(outline);
    painter.strokePath(text, QPen(haloColorFor(ink), label.side * kLabelHaloRatio, Qt::SolidLine, Qt::RoundCap,
                                  Qt::RoundJoin));
    painter.fillPath(text, ink);
    painter.restore();
}

/// 元画像の無い画像の駒: できあがった駒画像を大きさだけ合わせる
QImage fittedFixedImage(const QImage& image, int pixelSize)
{
    QImage canvas(pixelSize, pixelSize, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QImage scaled = image.scaled(pixelSize, pixelSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    painter.drawImage(QPoint((pixelSize - scaled.width()) / 2, (pixelSize - scaled.height()) / 2), scaled);
    return canvas;
}

} // namespace

QImage PieceImageFace::render(const PieceSetRecipe& recipe, int pieceIndex, bool gote, int pixelSize,
                              const QList<QPainterPath>& labelGlyphs)
{
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount || pixelSize <= 0) return {};
    const ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(pieceIndex)];
    if (!face.hasImage()) return {};
    if (face.isFixed()) return fittedFixedImage(gote ? face.fixedGote : face.fixedSente, pixelSize);

    const PieceStandardShape* shape = PieceStandardShape::forPiece(pieceIndex, gote);
    if (!shape) return {};

    QImage canvas(pixelSize, pixelSize, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    PieceSurfacePainter::begin(painter, *shape, pixelSize);
    // 不透明画像が Cover で五角形全面を覆う場合は背面の木地・木目描画を省略する
    const bool opaqueFullCover = (face.fit == ImageFace::Fit::Cover)
        && !face.source.hasAlphaChannel()
        && face.scalePercent >= 100
        && face.offsetXPercent == 0
        && face.offsetYPercent == 0;
    if (!opaqueFullCover) {
        PieceSurfacePainter::paint(painter, recipe, *shape, pieceIndex, gote);
    }

    const LabelLayout label = labelLayout(face, labelGlyphs.size());
    const qreal deviceScale = static_cast<qreal>(pixelSize) / 45.0 * std::abs(shape->transform.m11());
    paintImage(painter, face, *shape, gote, label, deviceScale);

    // 画像に隠れた縁を上から描き直す
    painter.setPen(PieceSurfacePainter::edgePen(recipe));
    painter.setBrush(Qt::NoBrush);
    painter.drawPolygon(shape->polygon);

    paintLabel(painter, recipe, *shape, pieceIndex, label, labelGlyphs);
    painter.end();
    return canvas;
}

QPointF PieceImageFace::offsetPercentForPixels(int pieceIndex, const QPointF& pixelDelta, int pixelSize)
{
    const PieceStandardShape* shape = PieceStandardShape::forPiece(pieceIndex, false);
    if (!shape || pixelSize <= 0) return {};
    const QRectF polyBounds = shape->polygon.boundingRect();
    const qreal deviceScale = static_cast<qreal>(pixelSize) / 45.0 * std::abs(shape->transform.m11());
    if (deviceScale <= 0.0 || polyBounds.isEmpty()) return {};
    return QPointF(pixelDelta.x() / deviceScale / polyBounds.width() * 100.0,
                   pixelDelta.y() / deviceScale / polyBounds.height() * 100.0);
}
