/// @file kifulibraryuicontroller.cpp
/// @brief 棋譜ライブラリ・個人戦績ダイアログのモードレス管理とメイン画面連携実装

#include "kifulibraryuicontroller.h"

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "dialogutils.h"
#include "gamesettings.h"
#include "josekicoursecatalog.h"
#include "josekiopeningdetector.h"
#include "kifufilecontroller.h"
#include "kifulibrarydialog.h"
#include "kifulibraryrepository.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "playersetupwidget.h"

#include <QFileInfo>

namespace {

bool isPathInConfiguredFolders(const QString& filePath)
{
    const QStringList folders = GameSettings::kifuLibraryFolderList();
    if (folders.isEmpty()) return false;
    const QString canonical = QFileInfo(filePath).canonicalFilePath();
    if (canonical.isEmpty()) return false;
    for (const QString& dir : folders) {
        const QString prefix = dir.endsWith(QLatin1Char('/')) ? dir : (dir + QLatin1Char('/'));
        if (canonical == dir || canonical.startsWith(prefix)) return true;
    }
    return false;
}

} // namespace

KifuLibraryUiController::KifuLibraryUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    if (m_deps.navState) {
        connect(m_deps.navState, &KifuNavigationState::changed,
                this, &KifuLibraryUiController::syncCurrentPosition);
    }
    if (m_deps.activity) {
        connect(m_deps.activity, &AppActivityState::changed,
                this, &KifuLibraryUiController::syncOpenPermission);
    }
    if (m_deps.kifuFileController) {
        connect(m_deps.kifuFileController, &KifuFileController::kifuSaved,
                this, &KifuLibraryUiController::onKifuSaved);
    }
}

bool KifuLibraryUiController::canReplaceMainRecord() const
{
    return OperationPolicy::resolveCapabilities(m_deps.operationPolicy, m_deps.activity).canReplaceRecord;
}

void KifuLibraryUiController::openLibraryDialog()
{
    if (m_dialog) {
        m_dialog->raise();
        m_dialog->activateWindow();
        return;
    }

    m_dialog = new KifuLibraryDialog(QString(), m_deps.parentWidget);
    m_dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_dialog->setCurrentBoardSfen(m_deps.navState ? m_deps.navState->currentSfen() : QString());
    m_dialog->setOpenRecordAllowed(canReplaceMainRecord());
    m_dialog->setOwnPlayerName(PlayerSetupWidget::ownName());
    if (m_deps.kifuFileController) {
        connect(m_dialog, &KifuLibraryDialog::kifuOpenRequested,
                m_deps.kifuFileController, &KifuFileController::openKifuFromPath);
    }
    DialogUtils::showWindow(m_dialog);
}

void KifuLibraryUiController::reloadOpeningCatalog()
{
    if (m_dialog) m_dialog->reloadOpeningCatalog();
}

void KifuLibraryUiController::syncCurrentPosition()
{
    if (m_dialog && m_deps.navState) {
        m_dialog->setCurrentBoardSfen(m_deps.navState->currentSfen());
    }
}

void KifuLibraryUiController::syncOpenPermission()
{
    if (m_dialog) {
        m_dialog->setOpenRecordAllowed(canReplaceMainRecord());
    }
}

void KifuLibraryUiController::onKifuSaved(const QString& filePath)
{
    if (m_dialog) {
        m_dialog->notifyFileSaved(filePath);
        return;
    }
    if (!isPathInConfiguredFolders(filePath)) return;

    JosekiCourseCatalog catalog;
    catalog.reload();
    JosekiOpeningDetector detector;
    detector.buildFromCatalog(catalog);

    KifuLibraryRepository repo;
    repo.upsertSingleFile(filePath, detector);
}
