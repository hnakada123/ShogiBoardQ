/// @file boardrenderer.cpp
/// @brief ステートレス将棋盤描画器の実装

#include "boardrenderer.h"

#include "boardappearance.h"
#include "boardcoordinates.h"
#include "boardsurfacepainter.h"
#include "pieceimageprovider.h"
#include "piecepainter.h"
#include "playercardlayout.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QtMath>

#include <array>
#include <cmath>

namespace {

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

std::pair<QRect, QRect> arrowEnds(const BoardGeometry& geometry, const BoardArrow& arrow)
{
    const QRect from = (arrow.fromFile == 0 || arrow.fromRank == 0)
        ? geometry.standCell(arrow.dropPiece)
        : geometry.square(arrow.fromFile, arrow.fromRank);
    return {from, geometry.square(arrow.toFile, arrow.toRank)};
}

QRect draggingCellRect(const BoardDragOverlay& drag, QSize field)
{
    return {drag.pos.x() - field.width() / 2, drag.pos.y() - field.height() / 2, field.width(), field.height()};
}

bool intersectsDirty(const QRegion& dirty, const QRectF& rect)
{
    return dirty.isEmpty() || dirty.intersects(rect.toAlignedRect());
}

QRect computePieceBoxRect(const BoardGeometry& geometry, bool positionEditMode, int cardHeight, int areaHeight)
{
    if (!positionEditMode) return {};
    return geometry.pieceBox(cardHeight, areaHeight);
}

void drawPieceBoxBackground(QPainter& painter, const BoardRenderState& state, const QRect& box, const QRegion& dirty)
{
    if (box.isEmpty()) return;
    const QRectF surface = state.geometry.standSurface(box);
    const QMarginsF shadow = BoardSurfacePainter::shadowMargins(state.geometry.fieldSize().width());
    if (!intersectsDirty(dirty, surface.marginsAdded(shadow).adjusted(-1, -1, 1, 1))) return;

    BoardSurfacePainter::draw(painter, surface, state.colors.stand, state.visuals.standWoodGrain,
                              state.geometry.fieldSize().width());
    painter.save();
    const QRect label = BoardGeometry::pieceBoxLabel(box);
    QFont labelFont = painter.font();
    labelFont.setPixelSize(qMax(1, label.height() - 2));
    labelFont.setBold(true);
    painter.setFont(labelFont);
    painter.setPen(state.colors.grid);
    painter.drawText(label, Qt::AlignCenter, QCoreApplication::translate("ShogiView", "駒箱"));
    painter.restore();
}

bool segmentIntersectsRect(const QPointF& a, const QPointF& b, const QRectF& rect)
{
    qreal tMin = 0.0;
    qreal tMax = 1.0;
    const qreal dx = b.x() - a.x();
    const qreal dy = b.y() - a.y();
    const auto clipAxis = [&](qreal p, qreal q) {
        if (qFuzzyIsNull(p)) return q >= 0.0;
        const qreal r = q / p;
        if (p < 0.0) {
            if (r > tMax) return false;
            if (r > tMin) tMin = r;
        } else {
            if (r < tMin) return false;
            if (r < tMax) tMax = r;
        }
        return true;
    };
    return clipAxis(-dx, a.x() - rect.left())
        && clipAxis(dx, rect.right() - a.x())
        && clipAxis(-dy, a.y() - rect.top())
        && clipAxis(dy, rect.bottom() - a.y());
}

bool arrowIntersectsDirty(const QRegion& dirty, const QPointF& from, const QPointF& to, int margin)
{
    if (dirty.isEmpty()) return true;
    const QRectF segBounds = QRectF(from, to).normalized().adjusted(-margin, -margin, margin, margin);
    if (!dirty.intersects(segBounds.toAlignedRect())) return false;
    for (const QRect& rect : dirty) {
        if (segmentIntersectsRect(from, to, QRectF(rect).adjusted(-margin, -margin, margin, margin))) {
            return true;
        }
    }
    return false;
}

QIcon resolvePieceIcon(const BoardRenderState& state, const QString& activePieceStyle, Piece piece, bool flipped)
{
    if (state.pieceIconProvider) return state.pieceIconProvider(piece, flipped);
    return PieceImageProvider::instance().iconForStyle(piece, activePieceStyle, flipped);
}

void drawBoardPieces(QPainter& painter, const BoardRenderState& state, const QString& activePieceStyle,
                     const QRegion& dirty)
{
    const bool flipped = state.geometry.flipped();
    const int ranks = state.geometry.ranks();
    const int files = state.geometry.files();
    const QSize field = state.geometry.fieldSize();
    if (field.isEmpty() || ranks <= 0 || files <= 0) return;

    // 影のはみ出し余白は全マス共通のためループ外で 1 度だけ計算する。
    const QRect sampleCell(QPoint(0, 0), field);
    const QRect samplePainted = sampleCell | PiecePainter::paintedRect(sampleCell, state.visuals).toAlignedRect();
    const int padLeft = -samplePainted.left();
    const int padTop = -samplePainted.top();
    const int padRight = samplePainted.right() - sampleCell.right();
    const int padBottom = samplePainted.bottom() - sampleCell.bottom();

    const bool hasDirty = !dirty.isEmpty();
    if (hasDirty) {
        const QRect boardPainted = state.geometry.board().adjusted(-padLeft, -padTop, padRight, padBottom);
        if (!dirty.intersects(boardPainted)) return;
    }

    for (int r = ranks; r > 0; --r) {
        for (int c = 1; c <= files; ++c) {
            const QRect cell = state.geometry.square(c, r);
            if (cell.isEmpty()) continue;
            if (hasDirty && !dirty.intersects(cell.adjusted(-padLeft, -padTop, padRight, padBottom))) continue;

            if (state.drag && state.drag->from == BoardLocation::board(c, r)) continue;
            const Piece pieceValue = state.position.pieceAt(c, r);
            if (pieceValue == Piece::None) continue;
            const QIcon icon = resolvePieceIcon(state, activePieceStyle, pieceValue, flipped);
            if (!icon.isNull()) PiecePainter::draw(painter, icon, cell, state.visuals);
        }
    }
}

void drawCompactStands(QPainter& painter, const BoardRenderState& state, const QString& activePieceStyle)
{
    const bool flipped = state.geometry.flipped();
    const QSize field = state.geometry.fieldSize();
    painter.save();
    QFont font = painter.font();
    font.setPixelSize(qMax(1, qRound(field.width() * 0.58)));
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(state.colors.grid);
    for (const Turn side : {Turn::Black, Turn::White}) {
        const QRect stand = state.geometry.stand(side);
        int row = 0;
        for (const Piece piece : BoardGeometry::standPieces(side)) {
            const int count = state.position.handCount(piece);
            if (count <= 0) continue;
            const QRect line(stand.left(), stand.top() + row * field.height(), stand.width(), field.height());
            const QRect pieceRect(line.left(), line.top(), field.width(), field.height());
            PiecePainter::draw(painter, resolvePieceIcon(state, activePieceStyle, piece, flipped),
                               pieceRect.adjusted(1, 1, -1, -1), state.visuals);
            painter.drawText(line.adjusted(field.width(), 0, -1, 0), Qt::AlignCenter, QString::number(count));
            ++row;
        }
        if (row == 0 && !state.emptyStandText.isEmpty()) {
            painter.drawText(QRect(stand.topLeft(), QSize(stand.width(), field.height())),
                             Qt::AlignCenter, state.emptyStandText);
        }
    }
    painter.restore();
}

void drawStandPieces(QPainter& painter, const BoardRenderState& state, const QString& activePieceStyle,
                     const QRegion& dirty)
{
    if (state.compactStand) {
        drawCompactStands(painter, state, activePieceStyle);
        return;
    }
    const bool flipped = state.geometry.flipped();
    const bool hasDirty = !dirty.isEmpty();
    for (const Turn side : {Turn::Black, Turn::White}) {
        if (hasDirty && !dirty.intersects(state.geometry.stand(side))) continue;
        for (const Piece pieceKey : BoardGeometry::standPieces(side)) {
            const QRect cell = state.geometry.standCell(pieceKey);
            if (cell.isEmpty() || (hasDirty && !dirty.intersects(cell))) continue;
            int count = state.position.handCount(pieceKey);
            if (state.drag && state.drag->from.isStand() && state.drag->from.piece == pieceKey && count > 0) {
                --count;
            }
            if (count <= 0) continue;
            PiecePainter::drawStack(painter, resolvePieceIcon(state, activePieceStyle, pieceKey, flipped), count,
                                    cell.width(), state.geometry.standPieceArea(cell), state.visuals, state.colors);
        }
    }
}

void drawPieceBoxPieces(QPainter& painter, const BoardRenderState& state, const QString& activePieceStyle,
                        const QRect& box, const QRegion& dirty)
{
    if (box.isEmpty()) return;
    if (!intersectsDirty(dirty, box)) return;
    const bool flipped = state.geometry.flipped();
    const auto counts = state.position.pieceBox();
    for (int rank = 1; rank <= 8; ++rank) {
        const Piece boxPiece = BoardCoordinates::pieceBoxPieceAt(rank);
        int count = counts.value(boxPiece);
        if (state.drag && state.drag->from == BoardLocation::pieceBox(boxPiece) && count > 0) --count;
        if (count <= 0) continue;
        const Piece displayPiece = state.pieceBoxSide == Turn::Black ? boxPiece : toWhite(boxPiece);
        const QIcon icon = resolvePieceIcon(state, activePieceStyle, displayPiece, flipped);
        const QRect cell = BoardGeometry::pieceBoxCell(box, rank);
        if (cell.isEmpty() || !intersectsDirty(dirty, cell)) continue;

        const int numberWidth = qMax(1, cell.width() * 3 / 10);
        painter.save();
        painter.setClipRect(cell, Qt::IntersectClip);
        PiecePainter::draw(painter, icon, cell.adjusted(1, 1, -numberWidth, -1), state.visuals);
        if (count >= 2) {
            const QRect numberRect(cell.right() - numberWidth, cell.top(), numberWidth, cell.height() / 2);
            const QString number = QString::number(count);
            QFont countFont = painter.font();
            int pixels = qMax(1, cell.height() / 3);
            countFont.setBold(true);
            countFont.setPixelSize(pixels);
            while (pixels > 1 && QFontMetrics(countFont).horizontalAdvance(number) > numberWidth) {
                countFont.setPixelSize(--pixels);
            }
            painter.setFont(countFont);
            painter.setPen(state.colors.grid);
            painter.drawText(numberRect, Qt::AlignCenter, number);
        }
        painter.restore();
    }
}

void drawRoundedBox(QPainter& painter, const QRect& rect, qreal radius,
                    const QColor& bg, const QColor& border, int borderWidth)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal inset = borderWidth * 0.5;
    const QRectF r = QRectF(rect).adjusted(inset, inset, -inset, -inset);
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);
    painter.fillPath(path, bg);
    if (borderWidth > 0 && border.alpha() > 0) {
        painter.setPen(QPen(border, borderWidth));
        painter.drawPath(path);
    }
    painter.restore();
}

void drawPlayerCards(QPainter& painter, const BoardRenderState& state, QSize areaSize)
{
    if (!state.cards.enabled) return;

    const PlayerCardLayout::Metrics metrics =
        PlayerCardLayout::computeMetrics(state.geometry.fieldSize(), state.baseFont, state.cards.showClocks);
    const int cardHeight = metrics.cardHeight();

    const QString badgeText = QCoreApplication::translate("PlayerCard", "手番");
    const bool flipped = state.geometry.flipped();

    for (const Turn side : {Turn::Black, Turn::White}) {
        const bool black = (side == Turn::Black);
        const bool active = state.cards.showTurnBadge && (state.cards.activeSide == side);
        const QRect cardRect = state.geometry.playerCard(side, cardHeight, areaSize.height());
        if (cardRect.isEmpty()) continue;

        drawRoundedBox(painter, cardRect, 6.0, state.colors.cardBackground,
                       active ? state.colors.activeCardBorder : state.colors.cardBorder, active ? 2 : 1);

        const int x = cardRect.left() + metrics.padding;
        const int contentW = qMax(1, cardRect.width() - metrics.padding * 2);
        int y = cardRect.top() + metrics.padding;

        if (active) {
            const int badgeW = PlayerCardLayout::badgeWidth(metrics.badgeFont, badgeText, metrics.padding, contentW);
            const QRect badgeRect(x, y, badgeW, metrics.badgeHeight);
            drawRoundedBox(painter, badgeRect, 4.0, state.colors.turnBackground, state.colors.turnBorder, 1);
            painter.save();
            painter.setFont(PlayerCardLayout::fitFontToRect(metrics.badgeFont, badgeText, badgeRect));
            painter.setPen(state.colors.turnText);
            painter.drawText(badgeRect, Qt::AlignCenter, badgeText);
            painter.restore();
        }
        y += metrics.badgeHeight + metrics.gap;

        const QRect nameRect(x, y, contentW, metrics.nameHeight);
        drawRoundedBox(painter, nameRect, 2.0, state.colors.nameBackground, state.colors.nameBorder,
                       state.colors.nameBorder.alpha() > 0 ? 1 : 0);
        const QString mark = PlayerCardLayout::turnMark(side, flipped);
        const QString rawName =
            PlayerCardLayout::stripPlayerMarks(black ? state.cards.blackName : state.cards.whiteName);
        painter.save();
        painter.setFont(metrics.nameFont);
        painter.setPen(state.colors.nameText);
        painter.drawText(nameRect.adjusted(2, 1, -2, -1), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap,
                         mark + rawName);
        painter.restore();
        y += metrics.nameHeight + metrics.gap;

        if (state.cards.showClocks) {
            const QRect clockRect(x, y, contentW, metrics.clockHeight);
            drawRoundedBox(painter, clockRect, 2.0, state.colors.clockBackground, state.colors.clockBorder,
                           state.colors.clockBorder.alpha() > 0 ? 1 : 0);
            const QString clockText = black ? state.cards.blackClock : state.cards.whiteClock;
            const QFont clockFont = PlayerCardLayout::makeClockFont(state.baseFont);
            painter.save();
            painter.setFont(PlayerCardLayout::fitFontToRect(clockFont, clockText, clockRect));
            painter.setPen(state.colors.clockText);
            painter.drawText(clockRect, Qt::AlignCenter, clockText);
            painter.restore();
        }
    }
}

} // namespace

namespace BoardRenderer {

QRect locationRect(const BoardGeometry& geometry, const BoardLocation& loc,
                   bool positionEditMode, int cardHeight, int areaHeight)
{
    if (!loc.isValid()) return {};
    if (loc.isPieceBox()) {
        const QRect box = computePieceBoxRect(geometry, positionEditMode, cardHeight, areaHeight);
        return BoardGeometry::pieceBoxCell(box, BoardCoordinates::pieceBoxRankOf(loc.piece));
    }
    if (loc.isStand()) return geometry.standCell(loc.piece);
    return geometry.square(loc.square.file, loc.square.rank);
}

QRect locationPaintRect(const BoardGeometry& geometry, const BoardLocation& loc,
                        const BoardVisuals& visuals, bool positionEditMode,
                        int cardHeight, int areaHeight)
{
    const QRect cell = locationRect(geometry, loc, positionEditMode, cardHeight, areaHeight);
    if (cell.isEmpty() || !loc.isBoard()) return cell;
    return cell | PiecePainter::paintedRect(cell, visuals).toAlignedRect().adjusted(-1, -1, 1, 1);
}

QRect draggingPieceRect(const std::optional<BoardDragOverlay>& drag, QSize field, const BoardVisuals& visuals)
{
    if (!drag || drag->piece == Piece::None) return {};
    return PiecePainter::paintedRect(draggingCellRect(*drag, field), visuals)
        .toAlignedRect().adjusted(-1, -1, 1, 1);
}

void drawHighlights(QPainter& painter, const BoardGeometry& geometry,
                    const QList<BoardHighlightOverlay>& highlights, const QRegion& dirty,
                    bool positionEditMode, int cardHeight, int areaHeight)
{
    if (highlights.isEmpty()) return;

    struct LayerStyle {
        QColor fill;
        QColor border;
        int borderWidth = 2;
    };
    static const std::array<LayerStyle, kBoardHighlightLayerCount> kStyles{{
        {QColor(145, 163, 96, 155), QColor()},                    // LastMoveFrom
        {QColor(238, 147, 68, 165), QColor()},                    // LastMoveTo
        {QColor(238, 147, 68, 165), QColor()},                    // Selection
        {QColor(65, 155, 225, 105), QColor(35, 105, 165, 200)},   // LegalDestinations
        {},                                                        // Hint
    }};

    painter.save();
    for (const BoardHighlightOverlay& overlay : highlights) {
        if (overlay.locations.isEmpty()) continue;
        const LayerStyle style = overlay.layer == BoardHighlightLayer::Hint
            ? LayerStyle{QColor(255, 214, 64, static_cast<int>(70 + 120 * overlay.hintGlow)),
                         QColor(255, 176, 0, static_cast<int>(150 + 105 * overlay.hintGlow)), 3}
            : kStyles[static_cast<std::size_t>(overlay.layer)];
        for (const BoardLocation& loc : overlay.locations) {
            const QRect rect = locationRect(geometry, loc, positionEditMode, cardHeight, areaHeight);
            if (rect.isNull() || !intersectsDirty(dirty, rect)) continue;
            const QRect inner = rect.adjusted(1, 1, -1, -1);
            painter.fillRect(inner, style.fill);
            if (style.border.isValid()) {
                painter.setPen(QPen(style.border, style.borderWidth));
                painter.setBrush(Qt::NoBrush);
                const int inset = (style.borderWidth + 1) / 2;
                painter.drawRect(inner.adjusted(inset, inset, -inset, -inset));
            }
        }
    }
    painter.restore();
}

void drawArrows(QPainter& painter, const BoardGeometry& geometry,
                const QList<BoardArrow>& arrows, const QRegion& dirty)
{
    if (arrows.isEmpty()) return;

    const ArrowMetrics metrics(geometry.squareSize());
    const int arrowWidth = metrics.width;
    const int arrowHeadSize = metrics.headSize;
    const int cullMargin = qMax(metrics.headSize, metrics.circleRadius) + metrics.width + 2;
    bool painterPrepared = false;

    for (const BoardArrow& arrow : arrows) {
        const auto [fromRect, toRect] = arrowEnds(geometry, arrow);
        if (fromRect.isEmpty() || toRect.isEmpty()) continue;

        const QPointF from(fromRect.center());
        const QPointF to(toRect.center());
        if (!arrowIntersectsDirty(dirty, from, to, cullMargin)) continue;

        const QPointF dir = to - from;
        const double length = std::sqrt(dir.x() * dir.x() + dir.y() * dir.y());
        if (length < 1.0) continue;

        if (!painterPrepared) {
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing, true);
            painterPrepared = true;
        }

        const QColor color = arrow.color;
        QPen pen(color);
        pen.setWidth(arrowWidth);
        pen.setCapStyle(Qt::RoundCap);
        pen.setStyle(arrow.penStyle);
        painter.setPen(pen);

        const QPointF unit = dir / length;
        const QPointF lineEnd = to - unit * (arrowHeadSize * 0.7);
        painter.drawLine(from, lineEnd);

        const QPointF perpendicular(-unit.y(), unit.x());
        const QPointF arrowPoint1 = to - unit * arrowHeadSize + perpendicular * (arrowHeadSize * 0.5);
        const QPointF arrowPoint2 = to - unit * arrowHeadSize - perpendicular * (arrowHeadSize * 0.5);

        QPolygonF arrowHead;
        arrowHead << to << arrowPoint1 << arrowPoint2;
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPolygon(arrowHead);

        if (arrow.priority >= 1 && arrows.size() >= 2) {
            const QPointF center((from.x() + to.x()) / 2.0, (from.y() + to.y()) / 2.0);
            QFont font = painter.font();
            font.setPointSize(metrics.labelFontSize);
            font.setBold(true);
            painter.setFont(font);

            const int circleRadius = metrics.circleRadius;
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(255, 255, 255, 230));
            painter.drawEllipse(center, circleRadius, circleRadius);

            painter.setPen(arrow.color);
            const QRectF textRect(center.x() - circleRadius, center.y() - circleRadius,
                                  circleRadius * 2, circleRadius * 2);
            painter.drawText(textRect, Qt::AlignCenter, QString::number(arrow.priority));
        }
    }

    if (painterPrepared) painter.restore();
}

void paint(QPainter& painter, const BoardRenderState& state, const QRegion& dirtyRegion,
           BoardStaticLayer& staticLayer, BoardStaticLayer::SharedCache* sharedCache)
{
    const QSize areaSize = state.targetSize.isEmpty() ? state.geometry.viewSize() : state.targetSize;
    const QRect box = computePieceBoxRect(state.geometry, state.positionEditMode, state.cardHeight, areaSize.height());
    const QString activePieceStyle = state.pieceIconProvider
        ? QString()
        : (state.pieceStyle.isEmpty() ? BoardAppearance::instance().pieceStyle() : state.pieceStyle);

    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    staticLayer.draw(painter, areaSize, state.geometry, state.colors, state.visuals, sharedCache);
    drawPieceBoxBackground(painter, state, box, dirtyRegion);
    drawHighlights(painter, state.geometry, state.highlights, dirtyRegion,
                   state.positionEditMode, state.cardHeight, areaSize.height());
    drawBoardPieces(painter, state, activePieceStyle, dirtyRegion);
    drawStandPieces(painter, state, activePieceStyle, dirtyRegion);
    drawPieceBoxPieces(painter, state, activePieceStyle, box, dirtyRegion);
    drawArrows(painter, state.geometry, state.arrows, dirtyRegion);
    BoardStaticLayer::drawCoordinates(painter, state.geometry, state.colors.grid, dirtyRegion);
    drawPlayerCards(painter, state, areaSize);

    if (state.drag && state.drag->piece != Piece::None) {
        const QIcon icon = resolvePieceIcon(state, activePieceStyle, state.drag->piece, state.geometry.flipped());
        if (!icon.isNull()) {
            PiecePainter::draw(painter, icon, draggingCellRect(*state.drag, state.geometry.fieldSize()), state.visuals);
        }
    }
}

QImage renderToImage(const BoardRenderState& state, BoardStaticLayer& staticLayer,
                     BoardStaticLayer::SharedCache* sharedCache, qreal scale)
{
    const QSize areaSize = state.targetSize.isEmpty() ? state.geometry.viewSize() : state.targetSize;
    if (areaSize.isEmpty()) return {};

    QImage image(areaSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(state.colors.background);
    {
        QPainter painter(&image);
        painter.setFont(state.baseFont);
        paint(painter, state, {}, staticLayer, sharedCache);
    }
    if (!qFuzzyCompare(scale, 1.0)) {
        image = image.scaled(image.size() * scale, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

} // namespace BoardRenderer
