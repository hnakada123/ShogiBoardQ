/// @file boardresizegrip.cpp
/// @brief 盤の右下の角に置く、ドラッグで盤を拡大・縮小するつまみの実装

#include "boardresizegrip.h"

#include "shogiview.h"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>

namespace {
constexpr int kSmallestSide = 12;
constexpr int kLargestSide = 20;
constexpr int kLines = 3;
} // namespace

BoardResizeGrip::BoardResizeGrip(ShogiView* view)
    : QWidget(view)
    , m_view(view)
{
    setObjectName(QStringLiteral("boardResizeGrip"));
    setCursor(Qt::SizeFDiagCursor);
    setToolTip(tr("ドラッグすると盤を拡大・縮小します"));
    setAccessibleName(tr("盤の大きさの変更"));
    m_view->installEventFilter(this);
    moveToCorner();
    raise();
    show();
}

void BoardResizeGrip::moveToCorner()
{
    const BoardGeometry& geometry = m_view->boardGeometry();
    const int standBottom = qMax(geometry.stand(Turn::Black).bottom(), geometry.stand(Turn::White).bottom());
    const int side = qBound(kSmallestSide, m_view->height() - 1 - standBottom, kLargestSide);
    setGeometry(m_view->width() - side, m_view->height() - side, side, side);
}

bool BoardResizeGrip::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_view && event->type() == QEvent::Resize) moveToCorner();
    return QWidget::eventFilter(watched, event);
}

void BoardResizeGrip::paintEvent(QPaintEvent*)
{
    // 背景の色は利用者が選ぶので、どの色の上でも見えるように濃い線と明るい線を並べる
    const bool strong = underMouse() || m_grabOffset.has_value();
    const QColor dark(0, 0, 0, strong ? 210 : 120);
    const QColor light(255, 255, 255, strong ? 230 : 140);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPointF corner(width() - 3.0, height() - 3.0);
    const qreal step = (width() - 4.0) / kLines;
    for (int i = 1; i <= kLines; ++i) {
        const qreal length = step * i;
        const QLineF line(corner - QPointF(length, 0), corner - QPointF(0, length));
        painter.setPen(QPen(light, 1.2));
        painter.drawLine(line.translated(1, 1));
        painter.setPen(QPen(dark, 1.2));
        painter.drawLine(line);
    }
}

void BoardResizeGrip::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    m_grabOffset = m_view->mapToGlobal(QPoint(m_view->width(), m_view->height())) - event->globalPosition().toPoint();
    update();
}

void BoardResizeGrip::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_grabOffset) {
        event->ignore();
        return;
    }
    emit cornerDragged(event->globalPosition().toPoint() + *m_grabOffset);
}

void BoardResizeGrip::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_grabOffset || event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    m_grabOffset.reset();
    update();
    emit dragFinished();
}

void BoardResizeGrip::enterEvent(QEnterEvent* event)
{
    QWidget::enterEvent(event);
    update();
}

void BoardResizeGrip::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    update();
}
