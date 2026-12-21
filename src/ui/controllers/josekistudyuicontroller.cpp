/// @file josekistudyuicontroller.cpp
/// @brief 定跡学習の起動・定跡ファイル暗記・メイン画面連携・駒音連携・操作可否ガード実装

#include "josekistudyuicontroller.h"

#include "appcapabilities.h"
#include "josekibookdrillsetupdialog.h"
#include "josekibooksession.h"
#include "josekibookstudysource.h"
#include "josekicoursedialog.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "kifufilecontroller.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "piecesoundplayer.h"

#include <QFileInfo>
#include <QTimer>

JosekiStudyUiController::JosekiStudyUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
}

void JosekiStudyUiController::setMainWindowHandoffs(std::function<void(Turn)> openShidareMatchFromCurrent,
                                                    std::function<void()> showConsiderationDock)
{
    m_openShidareMatch = std::move(openShidareMatchFromCurrent);
    m_showConsiderationDock = std::move(showConsiderationDock);
}

bool JosekiStudyUiController::canOpenStudy() const
{
    return !m_deps.operationPolicy || m_deps.operationPolicy->capabilities().canOpenJosekiStudy;
}

QString JosekiStudyUiController::currentMainSfen() const
{
    return m_deps.navState ? m_deps.navState->currentSfen() : QString();
}

JosekiStudyDialog::MainWindowHandoff JosekiStudyUiController::buildHandoff()
{
    JosekiStudyDialog::MainWindowHandoff handoff;
    if (m_deps.kifuFileController && m_openShidareMatch) {
        handoff.playFromPosition = [this](const QString& sfen, Turn side) {
            return requestPlayFromPosition(sfen, side);
        };
    }
    if (m_deps.kifuFileController && m_showConsiderationDock) {
        handoff.considerPosition = [this](const QString& sfen) {
            return requestConsiderPosition(sfen);
        };
    }
    return handoff;
}

bool JosekiStudyUiController::applyPositionToMainWindow(const QString& sfen)
{
    if (sfen.isEmpty() || !m_deps.kifuFileController) return false;
    if (m_deps.operationPolicy && !m_deps.operationPolicy->capabilities().canReplaceRecord) return false;
    if (!m_deps.kifuFileController->canReplaceRecord()) return false;
    if (!m_deps.kifuFileController->confirmDiscardUnsaved()) return false;
    return m_deps.kifuFileController->applySfenPosition(sfen);
}

bool JosekiStudyUiController::requestPlayFromPosition(const QString& sfen, Turn learnerSide)
{
    if (!applyPositionToMainWindow(sfen)) return false;
    m_pendingHandoff = PendingHandoff::PlayShidare;
    m_pendingHumanSide = learnerSide;
    QTimer::singleShot(0, this, &JosekiStudyUiController::dispatchPendingHandoff);
    return true;
}

bool JosekiStudyUiController::requestConsiderPosition(const QString& sfen)
{
    if (!applyPositionToMainWindow(sfen)) return false;
    m_pendingHandoff = PendingHandoff::Consider;
    QTimer::singleShot(0, this, &JosekiStudyUiController::dispatchPendingHandoff);
    return true;
}

void JosekiStudyUiController::dispatchPendingHandoff()
{
    const PendingHandoff kind = m_pendingHandoff;
    m_pendingHandoff = PendingHandoff::None;
    if (kind == PendingHandoff::PlayShidare && m_openShidareMatch) {
        m_openShidareMatch(m_pendingHumanSide);
    } else if (kind == PendingHandoff::Consider && m_showConsiderationDock) {
        m_showConsiderationDock();
    }
}

void JosekiStudyUiController::openCourseDialog()
{
    if (!canOpenStudy()) return;

    JosekiCourseDialog dialog(m_deps.parentWidget);
    dialog.setBookDrillContext(m_deps.josekiBook, [this]() { return currentMainSfen(); });
    dialog.setMainWindowHandoff(buildHandoff());
    if (auto* player = m_deps.pieceSoundPlayer) {
        connect(&dialog, &JosekiCourseDialog::movePlayed, player, &PieceSoundPlayer::playMoveSound);
    }
    dialog.exec();
}

void JosekiStudyUiController::openBookDrillFromPosition(const QString& startSfen)
{
    if (!canOpenStudy() || !m_deps.josekiBook || m_deps.josekiBook->isEmpty()) return;

    const QString path = m_deps.josekiBook->filePath();
    const QString title = path.isEmpty() ? tr("開いている定跡") : QFileInfo(path).fileName();
    const QString effectiveStart = startSfen.isEmpty() ? currentMainSfen() : startSfen;

    const JosekiBookView snapshot = m_deps.josekiBook->snapshot();
    JosekiBookDrillSetupDialog setup(snapshot, title, effectiveStart, m_deps.parentWidget);
    if (setup.exec() != QDialog::Accepted) return;

    JosekiStudyProgressRepository progressRepo;
    progressRepo.open();

    JosekiStudyDialog studyDialog(m_deps.parentWidget);
    studyDialog.setMainWindowHandoff(buildHandoff());
    if (auto* player = m_deps.pieceSoundPlayer) {
        connect(&studyDialog, &JosekiStudyDialog::movePlayed, player, &PieceSoundPlayer::playMoveSound);
    }
    auto source = std::make_unique<JosekiBookStudySource>(snapshot, setup.selectedOptions());
    studyDialog.setCustomSource(std::move(source), &progressRepo,
                                JosekiStudySession::Mode::Drill, setup.selectedReplyMode());
    studyDialog.exec();
}
