/// @file josekimodule.cpp
/// @brief 定跡サブシステムモジュールの実装

#include "josekimodule.h"
#include "analysismodule.h"
#include "appcoreservices.h"
#include "boardmodule.h"
#include "recordmodule.h"

#include <QMainWindow>

#include "boardarrowactions.h"
#include "josekibooksession.h"
#include "josekiregistrationcontroller.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"

JosekiModule::JosekiModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                           RecordModule& record, BoardModule& board, AnalysisModule& analysis)
    : QObject(nullptr)
    , m_core(core)
{
    JosekiBookSession* bookSession = m_core.josekiBook();

    JosekiWindowController::Deps jd;
    jd.parentWidget = &window;
    jd.book = bookSession;
    jd.boardArrows = board.boardArrows()->joseki();
    jd.navState = m_core.navState();
    jd.operationPolicy = m_core.operationPolicy();
    jd.activity = &m_core.activity();
    jd.boardMoves = board.boardMoves();
    jd.branchEdit = record.branchEdit();
    jd.navController = record.kifuNavController();
    m_windowController = std::make_unique<JosekiWindowController>(jd);

    JosekiTreeWindowController::Deps jtd;
    jtd.parentWidget = &window;
    jtd.book = bookSession;
    jtd.josekiDisplay = m_windowController->displayAction();
    jtd.navState = m_core.navState();
    jtd.operationPolicy = m_core.operationPolicy();
    jtd.activity = &m_core.activity();
    jtd.boardMoves = board.boardMoves();
    jtd.branchEdit = record.branchEdit();
    jtd.navController = record.kifuNavController();
    jtd.statusBar = statusBar;
    m_treeController = std::make_unique<JosekiTreeWindowController>(jtd);

    JosekiRegistrationController::Deps rd;
    rd.book = bookSession;
    rd.recordBoardMoves = m_windowController->recordBoardMovesAction();
    rd.analysisModel = analysis.model();
    rd.parentWidget = &window;
    rd.statusBar = statusBar;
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

JosekiBookSession* JosekiModule::book() const { return m_core.josekiBook(); }
