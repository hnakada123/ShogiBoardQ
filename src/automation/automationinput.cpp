/// @file automationinput.cpp
/// @brief 自動化 API が送る通常のマウス入力の実装

#include "automationinput.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPointer>
#include <QWidget>

namespace AutomationInput {

namespace {
void send(QWidget* receiver, QEvent::Type type, const QPoint& global, Qt::MouseButton button, Qt::MouseButtons buttons)
{
    QMouseEvent event(type, QPointF(receiver->mapFromGlobal(global)), QPointF(global), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(receiver, &event);
}
} // namespace

void sendClick(QWidget* receiver, const QPoint& pos, Qt::MouseButton button)
{
    // 途中イベントでダイアログや子ウィジェットが破棄された場合の UAF を防ぐ（M18）
    const QPointer<QWidget> guard(receiver);
    if (!guard) return;
    const QPoint global = guard->mapToGlobal(pos);
    send(guard, QEvent::MouseMove, global, Qt::NoButton, Qt::NoButton);
    if (!guard) return;
    send(guard, QEvent::MouseButtonPress, global, button, button);
    if (!guard) return;
    send(guard, QEvent::MouseButtonRelease, global, button, Qt::NoButton);
}

void sendDrag(QWidget* receiver, const QList<QPoint>& globalPath)
{
    const QPointer<QWidget> guard(receiver);
    if (!guard || globalPath.isEmpty()) return;
    send(guard, QEvent::MouseButtonPress, globalPath.constFirst(), Qt::LeftButton, Qt::LeftButton);
    for (qsizetype i = 1; i < globalPath.size(); ++i) {
        if (!guard) return;
        send(guard, QEvent::MouseMove, globalPath.at(i), Qt::NoButton, Qt::LeftButton);
    }
    if (!guard) return;
    send(guard, QEvent::MouseButtonRelease, globalPath.constLast(), Qt::LeftButton, Qt::NoButton);
}

} // namespace AutomationInput
