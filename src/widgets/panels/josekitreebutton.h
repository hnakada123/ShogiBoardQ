#ifndef JOSEKITREEBUTTON_H
#define JOSEKITREEBUTTON_H

/// @file josekitreebutton.h
/// @brief 定跡ツリーのパネルの小さなボタン（操作列とプレビューの見出しで共通の見た目）

#include <QPushButton>

#include "apptheme.h"

namespace JosekiTreeButton {

inline QPushButton *create(const QString &text, const QString &toolTip, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(toolTip);
    AppTheme::setRole(button, AppTheme::Role::PanelToolCompact);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return button;
}

} // namespace JosekiTreeButton

#endif // JOSEKITREEBUTTON_H
