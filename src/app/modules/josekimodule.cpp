/// @file josekimodule.cpp
/// @brief 定跡サブシステムモジュールの実装

#include "josekimodule.h"
#include "analysismodule.h"
#include "appcoreservices.h"
#include "boardmodule.h"
#include "recordmodule.h"
#include "ui_mainwindow.h"

#include <QMainWindow>

#include "analysisresultspanel.h"
#include "boardarrowactions.h"
#include "josekibooksession.h"
#include "josekiopeningpresenter.h"
#include "josekiregistrationcontroller.h"
#include "josekistudyuicontroller.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "kifumistakedrillcontroller.h"
#include "mistakereviewcontroller.h"

JosekiModule::JosekiModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                           RecordModule& record, BoardModule& board, AnalysisModule& analysis)
    : QObject(nullptr)
    , m_core(core)
    , m_analysis(analysis)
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

    JosekiStudyUiController::Deps sd;
    sd.parentWidget = &window;
    sd.pieceSoundPlayer = board.pieceSoundPlayer();
    sd.operationPolicy = m_core.operationPolicy();
    sd.josekiBook = bookSession;
    sd.navState = m_core.navState();
    sd.kifuFileController = record.kifuFileController();
    m_studyController = std::make_unique<JosekiStudyUiController>(sd);

    MistakeReviewController::Deps mrd;
    mrd.parentWidget = &window;
    mrd.document = m_core.document();
    mrd.analysisModel = analysis.model();
    mrd.analysis = analysis.kifuAnalysisSession();
    mrd.studyUi = m_studyController.get();
    mrd.operationPolicy = m_core.operationPolicy();
    mrd.statusBar = statusBar;
    m_mistakeReview = std::make_unique<MistakeReviewController>(mrd);

    KifuMistakeDrillController::Deps mdd;
    mdd.parentWidget = &window;
    mdd.analysisModel = analysis.model();
    mdd.resultsPanel = analysis.analysisResults();
    mdd.studyUi = m_studyController.get();
    mdd.review = m_mistakeReview.get();
    mdd.operationPolicy = m_core.operationPolicy();
    mdd.activity = &m_core.activity();
    m_mistakeDrill = std::make_unique<KifuMistakeDrillController>(mdd);

    JosekiOpeningPresenter::Deps od;
    od.statusBar = statusBar;
    od.navState = m_core.navState();
    od.operationPolicy = m_core.operationPolicy();
    od.activity = &m_core.activity();
    m_openingPresenter = std::make_unique<JosekiOpeningPresenter>(od);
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
    connect(m_windowController->josekiWindow(), &JosekiWindow::studyRequested,
            m_studyController.get(), &JosekiStudyUiController::openCourseDialog);
    connect(m_treeController.get(), &JosekiTreeWindowController::studyFromPositionRequested,
            m_studyController.get(), &JosekiStudyUiController::openBookDrillFromPosition);
    connect(m_openingPresenter.get(), &JosekiOpeningPresenter::courseRequested,
            m_studyController.get(), &JosekiStudyUiController::openCourseDialogForCourse);
    connect(m_studyController.get(), &JosekiStudyUiController::courseCatalogChanged,
            m_openingPresenter.get(), &JosekiOpeningPresenter::reloadCourses);
    if (AnalysisResultsPanel* results = m_analysis.analysisResults()) {
        connect(results, &AnalysisResultsPanel::drillRequested,
                m_mistakeDrill.get(), &KifuMistakeDrillController::openDrillMenu);
        connect(results, &AnalysisResultsPanel::rowContextMenuAboutToShow,
                m_mistakeDrill.get(), &KifuMistakeDrillController::onAnalysisRowContextMenu);
    }
}

void JosekiModule::wireMenuActions(Ui::MainWindow& ui)
{
    connect(ui.actionJosekiStudy, &QAction::triggered,
            m_studyController.get(), &JosekiStudyUiController::openCourseDialog);
    connect(ui.actionMistakeReview, &QAction::triggered,
            m_mistakeReview.get(), &MistakeReviewController::openReview);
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
