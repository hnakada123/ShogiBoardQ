/// @file shogitreegraphicsview.cpp
/// @brief 分岐ツリー・定跡ツリー共通 QGraphicsView 基底の実装

#include "shogitreegraphicsview.h"

#include <QAction>
#include <QCoreApplication>
#include <QEvent>
#include <QGraphicsRectItem>
#include <QKeyEvent>
#include <QMenu>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QTimer>
#include <QTransform>
#include <QWheelEvent>

#include <cmath>
#include <memory>

namespace {

QString trZoom(const char *source)
{
    return QCoreApplication::translate("BranchTreeView", source);
}

} // namespace

ShogiTreeGraphicsView::ShogiTreeGraphicsView(QWidget *parent)
    : QGraphicsView(parent)
    , m_scene(new QGraphicsScene(this))
{
    setRenderHint(QPainter::Antialiasing, true);
    setRenderHint(QPainter::TextAntialiasing, true);
    setRenderHint(QPainter::SmoothPixmapTransform, true);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setAlignment(Qt::AlignLeft | Qt::AlignTop);
    setFocusPolicy(Qt::StrongFocus);
    setScene(m_scene);
}

ShogiTreeGraphicsView::~ShogiTreeGraphicsView() = default;

bool ShogiTreeGraphicsView::isNavigationKey(int key)
{
    switch (key) {
    case Qt::Key_Right:
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Home:
    case Qt::Key_End:
        return true;
    default:
        return false;
    }
}

bool ShogiTreeGraphicsView::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (!(key->modifiers() & ~Qt::KeypadModifier) && isNavigationKey(key->key())) {
            key->accept();
            return true;
        }
    }
    return QGraphicsView::event(event);
}

void ShogiTreeGraphicsView::configureZoom(int minPercent, int maxPercent, int defaultPercent, int initialPercent)
{
    m_minZoomPercent = minPercent;
    m_maxZoomPercent = maxPercent;
    m_defaultZoomPercent = defaultPercent;
    m_zoomPercent = qBound(minPercent, initialPercent, maxPercent);
    applyZoomTransform();
}

bool ShogiTreeGraphicsView::setZoomClamped(int percent)
{
    const int clamped = qBound(m_minZoomPercent, percent, m_maxZoomPercent);
    if (clamped == m_zoomPercent) return false;
    m_zoomPercent = clamped;
    applyZoomTransform();
    return true;
}

void ShogiTreeGraphicsView::applyZoomTransform()
{
    const qreal scale = static_cast<qreal>(m_zoomPercent) / 100.0;
    setTransform(QTransform::fromScale(scale, scale));
    updateStickyHeader();
}

void ShogiTreeGraphicsView::resetStickyHeader()
{
    m_headerBand = nullptr;
    m_stickyHeaderHeight = 0.0;
}

void ShogiTreeGraphicsView::setStickyHeaderHeight(qreal height)
{
    m_stickyHeaderHeight = qMax<qreal>(0.0, height);
    if (m_stickyHeaderHeight <= 0.0) {
        if (m_headerBand && m_scene) {
            m_scene->removeItem(m_headerBand);
            const std::unique_ptr<QGraphicsRectItem> oldBand(m_headerBand);
            m_headerBand = nullptr;
        }
        return;
    }
    if (!m_headerBand && m_scene) {
        // 子アイテムを持たない単一の背景帯のみシーンに配置し、手数ラベルは前景で可視列のみ描く
        m_headerBand = m_scene->addRect(QRectF(0, 0, 1, m_stickyHeaderHeight), Qt::NoPen,
                                        palette().color(QPalette::Base));
        m_headerBand->setZValue(40);
    } else if (m_headerBand) {
        QRectF r = m_headerBand->rect();
        r.setHeight(m_stickyHeaderHeight);
        m_headerBand->setRect(r);
    }
    updateStickyHeader();
}

void ShogiTreeGraphicsView::updateSceneRectAndHeader(qreal width, qreal height, qreal headerHeight)
{
    m_scene->setSceneRect(QRectF(0, 0, width, height));
    setStickyHeaderHeight(headerHeight);
    if (m_headerBand) m_headerBand->setRect(QRectF(0, 0, width, m_stickyHeaderHeight));
    updateStickyHeader();
}

qreal ShogiTreeGraphicsView::stickyHeaderTop() const
{
    return qMax<qreal>(0.0, mapToScene(QPoint(0, 0)).y());
}

void ShogiTreeGraphicsView::updateStickyHeader()
{
    if (m_stickyHeaderHeight <= 0.0) return;
    if (m_headerBand) m_headerBand->setY(stickyHeaderTop());
    if (!viewport()) return;
    const qreal scale = static_cast<qreal>(m_zoomPercent) / 100.0;
    const int headerPx = static_cast<int>(std::ceil(m_stickyHeaderHeight * scale)) + 2;
    viewport()->update(0, 0, viewport()->width(), headerPx);
}

bool ShogiTreeGraphicsView::isPointInHeaderBand(const QPointF &scenePt) const
{
    if (m_stickyHeaderHeight <= 0.0) return false;
    const qreal top = stickyHeaderTop();
    return scenePt.y() >= top && scenePt.y() <= top + m_stickyHeaderHeight;
}

void ShogiTreeGraphicsView::drawStickyHeaderLabels(QPainter *, const QRectF &, qreal)
{
}

void ShogiTreeGraphicsView::drawForeground(QPainter *painter, const QRectF &rect)
{
    if (m_stickyHeaderHeight <= 0.0) return;
    const qreal top = stickyHeaderTop();
    if (rect.bottom() < top || rect.top() > top + m_stickyHeaderHeight) return;

    painter->save();
    painter->fillRect(QRectF(rect.left(), top, rect.width(), m_stickyHeaderHeight),
                      palette().color(QPalette::Base));
    drawStickyHeaderLabels(painter, rect, top);
    painter->restore();
}

void ShogiTreeGraphicsView::scrollToGraphicsItem(const QGraphicsItem *item, bool center, bool snapLeftToOrigin)
{
    if (!item || !isVisible()) return;
    QRectF area = item->mapRectToScene(item->boundingRect() | item->childrenBoundingRect());
    const qreal scale = static_cast<qreal>(m_zoomPercent) / 100.0;
    if ((area.bottom() + 8.0) * scale <= static_cast<qreal>(viewport()->height())) {
        area.setTop(m_scene->sceneRect().top());
    }
    if (snapLeftToOrigin && (area.right() + 16.0) * scale <= static_cast<qreal>(viewport()->width())) {
        area.setLeft(m_scene->sceneRect().left());
    }
    const QRectF visible = mapToScene(viewport()->rect()).boundingRect();
    if (center || !visible.contains(area)) {
        centerOn(area.center());
        ensureVisible(area, 40, 8);
    }
    updateStickyHeader();
}

ShogiTreeGraphicsView::ZoomMenuActions ShogiTreeGraphicsView::appendZoomMenuActions(QMenu &menu) const
{
    ZoomMenuActions actions;
    actions.zoomIn = menu.addAction(trZoom(QT_TRANSLATE_NOOP("BranchTreeView", "拡大")));
    actions.zoomIn->setEnabled(m_zoomPercent < m_maxZoomPercent);
    actions.zoomOut = menu.addAction(trZoom(QT_TRANSLATE_NOOP("BranchTreeView", "縮小")));
    actions.zoomOut->setEnabled(m_zoomPercent > m_minZoomPercent);
    actions.zoomReset = menu.addAction(trZoom(QT_TRANSLATE_NOOP("BranchTreeView", "標準の大きさ（100%）")));
    actions.zoomReset->setEnabled(m_zoomPercent != m_defaultZoomPercent);
    return actions;
}

bool ShogiTreeGraphicsView::handleZoomMenuAction(QAction *chosen, const ZoomMenuActions &actions)
{
    if (!chosen) return false;
    if (chosen == actions.zoomIn) {
        setZoomPercent(m_zoomPercent + kZoomStep);
        return true;
    }
    if (chosen == actions.zoomOut) {
        setZoomPercent(m_zoomPercent - kZoomStep);
        return true;
    }
    if (chosen == actions.zoomReset) {
        setZoomPercent(m_defaultZoomPercent);
        return true;
    }
    return false;
}

void ShogiTreeGraphicsView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta != 0) setZoomPercent(m_zoomPercent + (delta > 0 ? kZoomStep : -kZoomStep));
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

bool ShogiTreeGraphicsView::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::NativeGesture) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            setZoomPercent(m_zoomPercent + qRound(gesture->value() * 100.0));
            return true;
        }
    }
    return QGraphicsView::viewportEvent(event);
}

void ShogiTreeGraphicsView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
    QTimer::singleShot(0, this, &ShogiTreeGraphicsView::onDeferredScrollToFocus);
}

void ShogiTreeGraphicsView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    QTimer::singleShot(0, this, &ShogiTreeGraphicsView::onDeferredScrollToFocus);
}

void ShogiTreeGraphicsView::changeEvent(QEvent *event)
{
    QGraphicsView::changeEvent(event);
    if (event->type() != QEvent::FontChange || !m_scene || m_rebuilding) return;
    const int x = horizontalScrollBar()->value();
    const int y = verticalScrollBar()->value();
    rebuildForFontChange();
    horizontalScrollBar()->setValue(x);
    verticalScrollBar()->setValue(y);
}

void ShogiTreeGraphicsView::scrollContentsBy(int dx, int dy)
{
    QGraphicsView::scrollContentsBy(dx, dy);
    if (m_stickyHeaderHeight > 0.0 && dy != 0) {
        if (m_headerBand) m_headerBand->setY(stickyHeaderTop());
        if (viewport()) {
            const qreal scale = static_cast<qreal>(m_zoomPercent) / 100.0;
            const int headerPx = static_cast<int>(std::ceil(m_stickyHeaderHeight * scale)) + 4;
            // 下方向スクロール（dy > 0）時は旧位置にずれた見出し帯もまとめて再描画する
            viewport()->update(0, 0, viewport()->width(), headerPx + qMax(0, dy));
        }
    }
}

void ShogiTreeGraphicsView::onDeferredScrollToFocus()
{
    scrollToFocusItem();
}
