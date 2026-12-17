/// @file pieceimageplacementview.cpp
/// @brief 画像の駒の配置の欄

#include "pieceimageplacementview.h"

#include "pieceimageface.h"
#include "piecestandardshape.h"
#include "piecesurfacepainter.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace {

/// 欄の高さ（タブの中身が、ダイアログの既定の大きさでスクロールせずに収まる高さ）
constexpr int kViewHeight = 180;
/// 駒の周りの余白
constexpr int kMargin = 6;
/// ホイール1段（QWheelEvent::angleDelta の単位）
constexpr int kWheelStep = 120;

} // namespace

PieceImagePlacementView::PieceImagePlacementView(QWidget* parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void PieceImagePlacementView::setPiece(const PieceSetRecipe& recipe, int pieceIndex,
                                       const QList<QPainterPath>& labelGlyphs)
{
    m_recipe = recipe;
    m_pieceIndex = qBound(0, pieceIndex, PieceSetRecipe::kPieceCount - 1);
    m_labelGlyphs = labelGlyphs;
    m_cacheDirty = true;
    if (!isAdjustable()) m_dragging = false;
    setCursor(isAdjustable() ? (m_dragging ? Qt::ClosedHandCursor : Qt::OpenHandCursor) : Qt::ArrowCursor);
    update();
}

bool PieceImagePlacementView::isAdjustable() const
{
    return !m_recipe.imageFaces[static_cast<std::size_t>(m_pieceIndex)].source.isNull();
}

QImage PieceImagePlacementView::pieceImage(int pixelSize) const
{
    return PieceImageFace::render(m_recipe, m_pieceIndex, false, pixelSize, m_labelGlyphs);
}

QSize PieceImagePlacementView::sizeHint() const
{
    return QSize(kViewHeight, kViewHeight);
}

QSize PieceImagePlacementView::minimumSizeHint() const
{
    return QSize(160, kViewHeight);
}

QRect PieceImagePlacementView::pieceRect() const
{
    const int side = qMax(1, qMin(width(), height()) - kMargin * 2);
    return QRect((width() - side) / 2, (height() - side) / 2, side, side);
}

void PieceImagePlacementView::paintEmptyPiece(QPainter& painter, const QRect& rect) const
{
    // 画像の無い駒: 木地を薄く描き、案内を重ねる
    if (const PieceStandardShape* shape = PieceStandardShape::forPiece(m_pieceIndex, false)) {
        painter.save();
        painter.setOpacity(0.45);
        painter.translate(rect.topLeft());
        PieceSurfacePainter::begin(painter, *shape, rect.width());
        PieceSurfacePainter::paint(painter, m_recipe, *shape, m_pieceIndex, false);
        painter.restore();
    }
    painter.setPen(palette().color(QPalette::Text));
    painter.drawText(rect.adjusted(kMargin * 3, 0, -kMargin * 3, 0), Qt::AlignCenter | Qt::TextWordWrap,
                     tr("画像を選ぶと、ここで位置と大きさを決められます"));
}

void PieceImagePlacementView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(palette().color(QPalette::Mid));
    painter.setBrush(palette().color(QPalette::Base));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);

    const QRect target = pieceRect();
    const qreal ratio = devicePixelRatioF();
    const int pixelSize = qMax(1, qRound(target.width() * ratio));
    if (m_cacheDirty || m_cachedPixelSize != pixelSize || !qFuzzyCompare(m_cachedDpr, ratio)) {
        const QImage piece = pieceImage(pixelSize);
        if (piece.isNull()) {
            m_cachedPiece = QPixmap();
        } else {
            m_cachedPiece = QPixmap::fromImage(piece);
            m_cachedPiece.setDevicePixelRatio(ratio);
        }
        m_cachedPixelSize = pixelSize;
        m_cachedDpr = ratio;
        m_cacheDirty = false;
    }
    if (m_cachedPiece.isNull()) {
        paintEmptyPiece(painter, target);
    } else {
        painter.drawPixmap(target.topLeft(), m_cachedPiece);
    }

    if (hasFocus() && isAdjustable()) {
        painter.setPen(QPen(palette().color(QPalette::Highlight), 2.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 4.0, 4.0);
    }
}

void PieceImagePlacementView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !isAdjustable()) {
        QWidget::mousePressEvent(event);
        return;
    }
    m_dragging = true;
    m_pressPos = event->position().toPoint();
    setCursor(Qt::ClosedHandCursor);
    emit dragStarted();
    event->accept();
}

void PieceImagePlacementView::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragging) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QPointF delta = event->position() - QPointF(m_pressPos);
    emit dragMoved(PieceImageFace::offsetPercentForPixels(m_pieceIndex, delta, pieceRect().width()));
    event->accept();
}

void PieceImagePlacementView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !m_dragging) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    m_dragging = false;
    setCursor(isAdjustable() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    event->accept();
}

void PieceImagePlacementView::wheelEvent(QWheelEvent* event)
{
    // 動かせる画像が無いときは、ページのスクロールに任せる
    if (!isAdjustable()) {
        event->ignore();
        return;
    }
    m_wheelRemainder += event->angleDelta().y();
    const int steps = m_wheelRemainder / kWheelStep;
    m_wheelRemainder -= steps * kWheelStep;
    if (steps != 0) emit zoomed(steps);
    event->accept();
}

void PieceImagePlacementView::keyPressEvent(QKeyEvent* event)
{
    if (!isAdjustable()) {
        QWidget::keyPressEvent(event);
        return;
    }
    switch (event->key()) {
    case Qt::Key_Left: emit nudged(-1, 0); break;
    case Qt::Key_Right: emit nudged(1, 0); break;
    case Qt::Key_Up: emit nudged(0, -1); break;
    case Qt::Key_Down: emit nudged(0, 1); break;
    case Qt::Key_Plus: emit zoomed(1); break;
    case Qt::Key_Minus: emit zoomed(-1); break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    event->accept();
}
