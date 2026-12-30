/// @file colorschemecontroller.cpp
/// @brief 「画面の配色」のメニューの処理の実装

#include "colorschemecontroller.h"

#include "appsettings.h"
#include "notificationpresenter.h"

#include <QAction>
#include <QActionGroup>
#include <QWidget>

#include <utility>

ColorSchemeController::ColorSchemeController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_group(new QActionGroup(this))
    , m_parentWidget(deps.parentWidget)
{
    const std::pair<QAction*, const char*> schemes[] = {
        {deps.system, "system"}, {deps.light, "light"}, {deps.dark, "dark"}};
    for (const auto& [action, value] : schemes) {
        action->setData(QString::fromLatin1(value));
        action->setIconVisibleInMenu(false);
        m_group->addAction(action);
        action->setChecked(action->data().toString() == AppSettings::colorScheme());
    }
    connect(m_group, &QActionGroup::triggered, this, &ColorSchemeController::onTriggered);
}

void ColorSchemeController::onTriggered(QAction* action)
{
    const QString scheme = action->data().toString();
    if (AppSettings::colorScheme() == scheme) return;
    AppSettings::colorScheme.set(scheme);
    NotificationPresenter::information(
        m_parentWidget, tr("画面の配色"),
        tr("設定を変更しました。\n変更を反映するにはアプリケーションを再起動してください。"));
}
