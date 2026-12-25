/// @file josekicoursepackcontroller.cpp
/// @brief 定跡学習の「コース管理」の実装

#include "josekicoursepackcontroller.h"

#include "dialogutils.h"
#include "josekicoursedialog.h"
#include "josekicoursepackstorage.h"
#include "josekistudyprogressrepository.h"
#include "notificationpresenter.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QUrl>

JosekiCoursePackController::JosekiCoursePackController(JosekiCourseDialog* dialog, QObject* parent)
    : QObject(parent)
    , m_dialog(dialog)
{
    connect(m_dialog, &JosekiCourseDialog::importRequested, this, &JosekiCoursePackController::onImportRequested);
    connect(m_dialog, &JosekiCourseDialog::exportRequested, this, &JosekiCoursePackController::onExportRequested);
    connect(m_dialog, &JosekiCourseDialog::deleteRequested, this, &JosekiCoursePackController::onDeleteRequested);
    connect(m_dialog, &JosekiCourseDialog::openFolderRequested, this, &JosekiCoursePackController::onOpenFolderRequested);
}

QString JosekiCoursePackController::courseTitle(const QString& storageId) const
{
    const JosekiCourse* course = m_dialog->library().find(storageId);
    return course ? course->translate(course->titleKey, JosekiCourseText::currentLocaleCode()) : storageId;
}

void JosekiCoursePackController::onImportRequested()
{
    const QString dir = QFileDialog::getExistingDirectory(m_dialog, tr("取り込む定跡コースフォルダを選択"));
    if (!dir.isEmpty()) importFrom(dir);
}

void JosekiCoursePackController::importFrom(const QString& sourceDir)
{
    QString error;
    QStringList issues;
    const QString importedId = JosekiCoursePackStorage::importFromDirectory(sourceDir, &error, &issues);
    if (importedId.isEmpty()) {
        const QString detail = issues.size() > 1 ? issues.mid(0, 5).join(QLatin1Char('\n')) : error;
        NotificationPresenter::warning(m_dialog, tr("定跡コースの取り込み"),
                                       tr("コースフォルダを取り込めませんでした。\n%1").arg(detail));
        return;
    }
    m_dialog->reloadCatalog();
    m_dialog->selectCourseByStorageId(importedId);
    NotificationPresenter::information(m_dialog, tr("定跡コースの取り込み"),
                                       tr("カスタム定跡コース「%1」を取り込みました。").arg(courseTitle(importedId)));
}

void JosekiCoursePackController::onExportRequested(const QString& storageId)
{
    const QString dir = QFileDialog::getExistingDirectory(m_dialog, tr("コースの書き出し先フォルダを選択"));
    if (!dir.isEmpty()) exportTo(storageId, dir);
}

void JosekiCoursePackController::exportTo(const QString& storageId, const QString& destParentDir)
{
    const JosekiCourse* course = m_dialog->library().find(storageId);
    if (!course) return;
    QString exportedDir;
    QString error;
    if (!JosekiCoursePackStorage::exportCourse(*course, destParentDir, &exportedDir, &error)) {
        NotificationPresenter::warning(m_dialog, tr("定跡コースの書き出し"), error);
        return;
    }
    NotificationPresenter::information(m_dialog, tr("定跡コースの書き出し"),
                                       tr("定跡コースを書き出しました。\n%1").arg(exportedDir));
}

void JosekiCoursePackController::onDeleteRequested(const QString& storageId)
{
    if (!JosekiCoursePackStorage::isCustomStorageId(storageId)) return;
    if (DialogUtils::confirmAction(
            m_dialog, tr("カスタムコースの削除"),
            tr("カスタムコース「%1」を削除しますか？\nコースフォルダと学習履歴が削除され、元に戻せません。")
                .arg(courseTitle(storageId)),
            tr("削除する"), QMessageBox::Warning)) {
        remove(storageId);
    }
}

void JosekiCoursePackController::remove(const QString& storageId)
{
    QString error;
    if (!JosekiCoursePackStorage::removeCustomCourse(storageId, &error)) {
        NotificationPresenter::warning(m_dialog, tr("カスタムコースの削除"), error);
        return;
    }
    m_dialog->progress().resetCourseProgress(storageId);
    m_dialog->reloadCatalog();
}

void JosekiCoursePackController::onOpenFolderRequested()
{
    QString error;
    const QString directory = JosekiCoursePackStorage::ensureCustomCoursesDirectory(&error);
    if (directory.isEmpty()) {
        NotificationPresenter::warning(m_dialog, tr("カスタムコースフォルダを開く"), error);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
}
