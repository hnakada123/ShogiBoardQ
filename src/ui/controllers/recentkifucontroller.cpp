/// @file recentkifucontroller.cpp
/// @brief 「最近開いた棋譜」のメニューの実装

#include "recentkifucontroller.h"

#include <QFileInfo>
#include <QMenu>

#include "gamesettings.h"
#include "kifufilecontroller.h"
#include "notificationpresenter.h"
#include "recentfilesmenu.h"

RecentKifuController::RecentKifuController(QMenu* menu, KifuFileController* files, QWidget* dialogParent,
                                           QObject* parent)
    : QObject(parent)
    , m_files(files)
    , m_dialogParent(dialogParent)
    , m_menu(new RecentFilesMenu(menu))
{
    m_recent.setFiles(GameSettings::recentKifuFiles());
    m_menu->setFiles(m_recent.files());
    connect(m_files, &KifuFileController::kifuFileUsed, this, &RecentKifuController::onFileUsed);
    connect(m_menu, &RecentFilesMenu::fileTriggered, this, &RecentKifuController::onFileTriggered);
    connect(m_menu, &RecentFilesMenu::clearTriggered, this, &RecentKifuController::onClearTriggered);
}

void RecentKifuController::onFileUsed(const QString& filePath)
{
    m_recent.add(QFileInfo(filePath).absoluteFilePath());
    publish();
}

void RecentKifuController::onFileTriggered(const QString& filePath)
{
    // 選んだ項目のメニューを作り直すので、値を写しておく
    const QString path = filePath;
    if (QFileInfo::exists(path)) {
        m_files->openKifuFromPath(path);
        return;
    }
    if (m_recent.remove(path)) publish();
    NotificationPresenter::warning(m_dialogParent, tr("最近開いた棋譜"),
                                   tr("ファイルが見つからないため、一覧から除きました。\n%1").arg(path));
}

void RecentKifuController::onClearTriggered()
{
    m_recent.clear();
    publish();
}

void RecentKifuController::publish()
{
    GameSettings::recentKifuFiles.set(m_recent.files());
    m_menu->setFiles(m_recent.files());
}
