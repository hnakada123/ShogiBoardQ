/// @file josekimodule.cpp
/// @brief 定跡サブシステムモジュールの実装

#include "josekimodule.h"

#include <QMainWindow>

#include "josekibooksession.h"
#include "josekiregistrationcontroller.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"

JosekiModule::JosekiModule(const Deps& d)
    : QObject(nullptr)
{
    m_book = std::make_unique<JosekiBookSession>();
    m_book->restoreSaved();

    JosekiWindowController::Deps jd;
    jd.parentWidget = d.window;
    jd.book = m_book.get();
    jd.boardArrows = d.josekiArrowsAction;
    jd.navState = d.navState;
    jd.operationPolicy = d.operationPolicy;
    jd.activity = d.activity;
    jd.boardMoves = d.boardMoves;
    jd.branchEdit = d.branchEdit;
    jd.navController = d.navController;
    m_windowController = std::make_unique<JosekiWindowController>(jd);

    JosekiTreeWindowController::Deps jtd;
    jtd.parentWidget = d.window;
    jtd.book = m_book.get();
    jtd.josekiDisplay = m_windowController->displayAction();
    jtd.navState = d.navState;
    jtd.operationPolicy = d.operationPolicy;
    jtd.activity = d.activity;
    jtd.boardMoves = d.boardMoves;
    jtd.branchEdit = d.branchEdit;
    jtd.navController = d.navController;
    jtd.statusBar = d.statusBar;
    m_treeController = std::make_unique<JosekiTreeWindowController>(jtd);

    JosekiRegistrationController::Deps rd;
    rd.book = m_book.get();
    rd.recordBoardMoves = m_windowController->recordBoardMovesAction();
    rd.analysisModel = d.analysisModel;
    rd.parentWidget = d.window;
    rd.statusBar = d.statusBar;
    m_registration = std::make_unique<JosekiRegistrationController>(rd);
}

JosekiModule::~JosekiModule() = default;

void JosekiModule::attachDocks(QDockWidget* josekiDock, QDockWidget* josekiTreeDock)
{
    m_windowController->attachDock(josekiDock);
    m_treeController->attachDock(josekiTreeDock);
}

void JosekiModule::wireInternal()
{
    connect(m_windowController->josekiWindow(), &JosekiWindow::treeRequested,
            m_treeController.get(), &JosekiTreeWindowController::showAndRaiseDock);
}

bool JosekiModule::confirmClose()
{
    return !m_windowController || m_windowController->confirmClose();
}

void JosekiModule::shutdown()
{
    if (m_windowController) m_windowController->releaseDock();
}
