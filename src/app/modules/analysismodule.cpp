/// @file analysismodule.cpp
/// @brief 解析・検討・詰み探索・通信ログモジュールの実装

#include "analysismodule.h"
#include "appcoreservices.h"
#include "recordmodule.h"
#include "ui_mainwindow.h"

#include <QMainWindow>

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "boardarrowactions.h"
#include "considerationpanel.h"
#include "considerationuicontroller.h"
#include "csalogpanel.h"
#include "enginedisplaypresenter.h"
#include "enginestatusmodel.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "kifuanalysiscommentcontroller.h"
#include "kifuanalysiscontroller.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissession.h"
#include "pvboardcontroller.h"
#include "pvvariationcontroller.h"
#include "shogienginethinkingmodel.h"
#include "thinkingpanel.h"
#include "tsumesearchuicontroller.h"
#include "usicommandcontroller.h"
#include "usilogpanel.h"

AnalysisModule::AnalysisModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                               RecordModule& record, BoardArrowActions* boardArrows, ShogiView* shogiView)
    : QObject(nullptr)
{
    createPanels(window, boardArrows);
    createControllers(window, statusBar, core, record, shogiView);
}

AnalysisModule::~AnalysisModule() = default;

void AnalysisModule::createPanels(QMainWindow& window, BoardArrowActions* boardArrows)
{
    m_commLog1 = std::make_unique<EngineStatusModel>();
    m_commLog2 = std::make_unique<EngineStatusModel>();
    m_thinking1 = std::make_unique<ShogiEngineThinkingModel>();
    m_thinking2 = std::make_unique<ShogiEngineThinkingModel>();
    m_consideration = std::make_unique<ShogiEngineThinkingModel>();
    m_model = std::make_unique<KifuAnalysisListModel>();

    m_thinkingPanel = new ThinkingPanel({boardArrows->match(), boardArrows->ponder()}, &window);
    m_thinkingPanel->setModels(m_thinking1.get(), m_thinking2.get(), m_commLog1.get(), m_commLog2.get());
    m_considerationTab = new ConsiderationPanel(boardArrows->consideration(), &window);
    m_considerationTab->setConsiderationThinkingModel(m_consideration.get());
    m_usiLog = new UsiLogPanel(&window);
    m_usiLog->setModels(m_commLog1.get(), m_commLog2.get());
    m_csaLog = new CsaLogPanel(&window);
    m_evalChart = new EvaluationChartWidget(&window);
    m_analysisResults = new AnalysisResultsPanel(&window);
}

void AnalysisModule::createControllers(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                                       RecordModule& record, ShogiView* shogiView)
{
    EngineSlots* engines = core.engines();
    AppActivityState* activity = &core.activity();
    KifuDocument* document = core.document();
    KifuNavigationState* navState = core.navState();

    AnalysisSession::Deps sd;
    sd.engines = engines;
    sd.activity = activity;
    sd.navState = navState;
    m_analysisSession = std::make_unique<AnalysisSession>(sd);

    m_kifuAnalysisSession = std::make_unique<KifuAnalysisSession>(
        KifuAnalysisSession::Deps{engines, activity, nullptr});

    m_evalGraph = std::make_unique<EvaluationGraphPresenter>(
        EvaluationGraphPresenter::Deps{m_evalChart, navState, core.liveGameSession()});

    EngineDisplayPresenter::Deps ed;
    ed.engines = engines;
    ed.analysis = m_analysisSession.get();
    ed.activity = activity;
    ed.document = document;
    ed.commLog1 = m_commLog1.get();
    ed.commLog2 = m_commLog2.get();
    ed.thinking1 = m_thinking1.get();
    ed.thinking2 = m_thinking2.get();
    ed.consideration = m_consideration.get();
    ed.analysisModel = m_model.get();
    ed.thinkingPanel = m_thinkingPanel;
    ed.considerationTab = m_considerationTab;
    ed.evalGraph = m_evalGraph.get();
    ed.usiLog = m_usiLog;
    ed.csaLog = m_csaLog;
    m_engineDisplay = std::make_unique<EngineDisplayPresenter>(ed);

    PvBoardController::Deps pv;
    pv.parentWidget = &window;
    pv.navState = navState;
    pv.document = document;
    pv.activity = activity;
    pv.shogiView = shogiView;
    m_pvBoardController = std::make_unique<PvBoardController>(pv);

    PvVariationController::Deps vd;
    vd.branchEdit = record.branchEdit();
    vd.navState = navState;
    vd.analysisModel = m_model.get();
    vd.statusBar = statusBar;
    m_pvVariation = std::make_unique<PvVariationController>(vd);

    ConsiderationUiController::Deps cw;
    cw.parentWidget = &window;
    cw.considerationPanel = m_considerationTab;
    cw.session = m_analysisSession.get();
    cw.navState = navState;
    m_considerationUi = std::make_unique<ConsiderationUiController>(cw);

    KifuAnalysisController::Deps kd;
    kd.parentWidget = &window;
    kd.session = m_kifuAnalysisSession.get();
    kd.analysisModel = m_model.get();
    kd.resultsPanel = m_analysisResults;
    kd.navState = navState;
    kd.pvBoards = m_pvBoardController.get();
    kd.navController = record.kifuNavController();
    kd.evalGraph = m_evalGraph.get();
    m_kifuAnalysis = std::make_unique<KifuAnalysisController>(kd);

    KifuAnalysisCommentController::Deps cd;
    cd.parentWidget = &window;
    cd.document = document;
    cd.analysisModel = m_model.get();
    cd.analysis = m_kifuAnalysis.get();
    cd.resultsPanel = m_analysisResults;
    cd.policy = core.operationPolicy();
    cd.pendingEditors = &core.pendingEditors();
    cd.statusBar = statusBar;
    m_kifuAnalysisComments = std::make_unique<KifuAnalysisCommentController>(cd);

    m_usiCommand = std::make_unique<UsiCommandController>(UsiCommandController::Deps{engines, m_usiLog});
    m_tsumeSearch = std::make_unique<TsumeSearchUiController>(
        TsumeSearchUiController::Deps{&window, navState, m_analysisSession.get()});
}

void AnalysisModule::attachDocks(QDockWidget* resultsDock, QDockWidget* graphDock)
{
    if (m_kifuAnalysis) m_kifuAnalysis->attachDocks(resultsDock, graphDock);
}

void AnalysisModule::wireInternal()
{
    PvBoardController* pv = m_pvBoardController.get();
    connect(m_thinkingPanel, &ThinkingPanel::pvRowClicked, pv, &PvBoardController::onPvRowClicked);
    connect(m_considerationTab, &ConsiderationPanel::pvRowClicked, pv, &PvBoardController::onPvRowClicked);
    connect(pv, &PvBoardController::pvDialogClosed, m_thinkingPanel, &ThinkingPanel::clearSelection);
    connect(pv, &PvBoardController::pvDialogClosed, m_considerationTab, &ConsiderationPanel::clearViewSelection);

    PvVariationController* variation = m_pvVariation.get();
    connect(m_thinkingPanel, &ThinkingPanel::rowContextMenuAboutToShow,
            variation, &PvVariationController::onThinkingRowContextMenu);
    connect(m_considerationTab, &ConsiderationPanel::rowContextMenuAboutToShow,
            variation, &PvVariationController::onThinkingRowContextMenu);
    connect(m_analysisResults, &AnalysisResultsPanel::rowContextMenuAboutToShow,
            variation, &PvVariationController::onAnalysisRowContextMenu);

    connect(m_analysisResults, &AnalysisResultsPanel::recordRequested,
            m_kifuAnalysisComments.get(), &KifuAnalysisCommentController::openMenu);

    connect(m_usiLog, &UsiLogPanel::usiCommandRequested, m_usiCommand.get(), &UsiCommandController::sendCommand);
}

void AnalysisModule::wireMenuActions(Ui::MainWindow& ui)
{
    connect(ui.actionAnalyzeKifu, &QAction::triggered, m_kifuAnalysis.get(), &KifuAnalysisController::showDialogAndStart);
    connect(ui.actionCancelAnalyzeKifu, &QAction::triggered, m_kifuAnalysis.get(), &KifuAnalysisController::stop);
    connect(ui.actionTsumeShogiSearch, &QAction::triggered, m_tsumeSearch.get(), &TsumeSearchUiController::startTsumeSearch);
    connect(ui.actionStopTsumeSearch, &QAction::triggered, m_analysisSession.get(), &AnalysisSession::stop);
}

ThinkingPanel* AnalysisModule::thinkingPanel() const { return m_thinkingPanel; }
ConsiderationPanel* AnalysisModule::considerationTab() const { return m_considerationTab; }
UsiLogPanel* AnalysisModule::usiLog() const { return m_usiLog; }
CsaLogPanel* AnalysisModule::csaLog() const { return m_csaLog; }
EvaluationChartWidget* AnalysisModule::evalChart() const { return m_evalChart; }
AnalysisResultsPanel* AnalysisModule::analysisResults() const { return m_analysisResults; }
