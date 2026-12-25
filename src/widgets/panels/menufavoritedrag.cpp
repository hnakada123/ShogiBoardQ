/// @file menufavoritedrag.cpp
/// @brief メニューウィンドウのお気に入りのドラッグの実装

#include "menufavoritedrag.h"

#include <QApplication>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>

namespace {
constexpr auto kFavoriteMimeType = "application/x-shogiboardq-menu-action";
}

MenuFavoriteDrag::MenuFavoriteDrag(QPushButton* button, QWidget* card)
    : QObject(card)
    , m_button(button)
{
    button->installEventFilter(this);
}

bool MenuFavoriteDrag::isFarFromStart(const QPoint& pos) const
{
    return (pos - m_startPosition).manhattanLength() >= QApplication::startDragDistance();
}

void MenuFavoriteDrag::press(const QPoint& pos)
{
    if (m_enabled) m_startPosition = pos;
}

void MenuFavoriteDrag::move(const QPoint& pos)
{
    if (m_enabled && isFarFromStart(pos)) emit dragRequested();
}

bool MenuFavoriteDrag::eventFilter(QObject* watched, QEvent* event)
{
    // QPushButton が受け取るマウス操作からも、お気に入りをドラッグできるようにする。
    if (watched == m_button && m_enabled) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                m_startPosition = mouse->pos();
                m_pending = true;
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (m_pending && (mouse->buttons() & Qt::LeftButton) && isFarFromStart(mouse->pos())) {
                m_pending = false;
                m_button->setDown(false);
                emit dragRequested();
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            m_pending = false;
        }
    }
    return QObject::eventFilter(watched, event);
}

void MenuFavoriteDrag::exec(QWidget* card, const QString& actionName)
{
    QPointer<QDrag> drag = new QDrag(card);
    auto* mimeData = new QMimeData;
    mimeData->setData(kFavoriteMimeType, actionName.toUtf8());
    drag->setMimeData(mimeData);
    drag->setPixmap(card->grab());
    drag->exec(Qt::MoveAction);
    if (drag) drag->deleteLater();
}

bool MenuFavoriteDrag::canDecode(const QMimeData* mimeData)
{
    return mimeData->hasFormat(kFavoriteMimeType);
}

QString MenuFavoriteDrag::actionName(const QMimeData* mimeData)
{
    return QString::fromUtf8(mimeData->data(kFavoriteMimeType));
}
