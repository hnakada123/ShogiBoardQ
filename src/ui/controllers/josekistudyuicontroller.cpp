/// @file josekistudyuicontroller.cpp
/// @brief 定跡学習の起動・駒音連携・操作可否ガード実装

#include "josekistudyuicontroller.h"

#include "appcapabilities.h"
#include "josekicoursedialog.h"
#include "operationpolicy.h"
#include "piecesoundplayer.h"

JosekiStudyUiController::JosekiStudyUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
}

void JosekiStudyUiController::openCourseDialog()
{
    if (m_deps.operationPolicy && !m_deps.operationPolicy->capabilities().canOpenJosekiStudy) {
        return;
    }

    JosekiCourseDialog dialog(m_deps.parentWidget);
    if (auto* player = m_deps.pieceSoundPlayer) {
        connect(&dialog, &JosekiCourseDialog::movePlayed, player, &PieceSoundPlayer::playMoveSound);
    }
    dialog.exec();
}
