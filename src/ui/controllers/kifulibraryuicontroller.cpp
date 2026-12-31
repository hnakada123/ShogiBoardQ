/// @file kifulibraryuicontroller.cpp
/// @brief 棋譜ライブラリ・個人戦績ダイアログのモードレス管理とメイン画面連携実装

#include "kifulibraryuicontroller.h"

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "dialogutils.h"
#include "kifufilecontroller.h"
#include "kifulibrarydialog.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "ownplayernames.h"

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
                &m_library, &KifuLibrarySession::addSavedFile);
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

    m_dialog = new KifuLibraryDialog(&m_library, m_deps.parentWidget);
    m_dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_dialog->setCurrentBoardSfen(m_deps.navState ? m_deps.navState->currentSfen() : QString());
    m_dialog->setOpenRecordAllowed(canReplaceMainRecord());
    m_dialog->setOwnPlayerName(OwnPlayerNames::startGameName());
    if (m_deps.kifuFileController) {
        connect(m_dialog, &KifuLibraryDialog::kifuOpenRequested,
                m_deps.kifuFileController, &KifuFileController::openKifuFromPath);
    }
    DialogUtils::showWindow(m_dialog);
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
