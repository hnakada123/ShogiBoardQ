/// @file analysismodule.cpp
/// @brief 解析・検討・詰み探索・通信ログモジュールの実装

#include "analysismodule.h"
#include "appcoreservices.h"
#include "ui_mainwindow.h"

#include <QMainWindow>
#include <QTimer>

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "boardarrowactions.h"
#include "considerationpanel.h"
#include "considerationuicontroller.h"
#include "csalogpanel.h"
#include "enginedisplaypresenter.h"
#include "engineslots.h"
#include "enginestatusmodel.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "kifuanalysiscontroller.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissession.h"
#include "kifunavigationstate.h"
#include "logcategories.h"
#include "matesearchposition.h"
#include "notificationpresenter.h"
#include "pvboardcontroller.h"
#include "shogienginethinkingmodel.h"
#include "thinkingpanel.h"
#include "tsumeshogisearchdialog.h"
#include "usi.h"
#include "usilogpanel.h"

AnalysisModule::AnalysisModule(QMainWindow& window, AppCoreServices& core, BoardArrowActions* boardArrows,
                               ShogiView* shogiView, KifuNavigationController* navController)
    : QObject(nullptr)
    , m_window(window)
    , m_core(core)
{
    createPanels(window, boardArrows);
    createControllers(window, shogiView, navController);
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

void AnalysisModule::createControllers(QMainWindow& window, ShogiView* shogiView,
                                       KifuNavigationController* navController)
{
    EngineSlots* engines = m_core.engines();
    AppActivityState* activity = &m_core.activity();
    KifuDocument* document = m_core.document();
    KifuNavigationState* navState = m_core.navState();

    AnalysisSession::Deps sd;
    sd.engines = engines;
    sd.activity = activity;
    sd.navState = navState;
    m_analysisSession = std::make_unique<AnalysisSession>(sd);

    m_kifuAnalysisSession = std::make_unique<KifuAnalysisSession>(
        KifuAnalysisSession::Deps{engines, activity, nullptr});

    m_evalGraph = std::make_unique<EvaluationGraphPresenter>(
        EvaluationGraphPresenter::Deps{m_evalChart, navState, m_core.liveGameSession()});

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
    kd.resultsDock = nullptr;
    kd.navState = navState;
    kd.pvBoards = m_pvBoardController.get();
    kd.navController = navController;
    kd.evalGraph = m_evalGraph.get();
    m_kifuAnalysis = std::make_unique<KifuAnalysisController>(kd);
}

void AnalysisModule::attachResultsDock(QDockWidget* resultsDock)
{
    if (m_kifuAnalysis) m_kifuAnalysis->attachDock(resultsDock);
}

void AnalysisModule::wireInternal()
{
    PvBoardController* pv = m_pvBoardController.get();
    connect(m_thinkingPanel, &ThinkingPanel::pvRowClicked, pv, &PvBoardController::onPvRowClicked);
    connect(m_considerationTab, &ConsiderationPanel::pvRowClicked, pv, &PvBoardController::onPvRowClicked);
    connect(pv, &PvBoardController::pvDialogClosed, m_thinkingPanel, &ThinkingPanel::clearSelection);
    connect(pv, &PvBoardController::pvDialogClosed, m_considerationTab, &ConsiderationPanel::clearViewSelection);

    connect(m_usiLog, &UsiLogPanel::usiCommandRequested, this, &AnalysisModule::sendUsiCommand);
}

void AnalysisModule::wireMenuActions(Ui::MainWindow& ui)
{
    connect(ui.actionAnalyzeKifu, &QAction::triggered, m_kifuAnalysis.get(), &KifuAnalysisController::showDialogAndStart);
    connect(ui.actionCancelAnalyzeKifu, &QAction::triggered, m_kifuAnalysis.get(), &KifuAnalysisController::stop);
    connect(ui.actionTsumeShogiSearch, &QAction::triggered, this, &AnalysisModule::startTsumeSearch);
    connect(ui.actionStopTsumeSearch, &QAction::triggered, m_analysisSession.get(), &AnalysisSession::stop);
}

void AnalysisModule::sendUsiCommand(int target, const QString& command)
{
    qCDebug(lcUi).noquote() << "sendUsiCommand: target=" << target << "command=" << command;

    EngineSlots* engines = m_core.engines();
    Usi* usi1 = engines ? engines->engineInSlot(1) : nullptr;
    Usi* usi2 = engines ? engines->engineInSlot(2) : nullptr;

    const auto sendIfReady = [this, &command](Usi* engine, const QString& label) {
        if (engine && engine->isRunning()) {
            engine->sendConsoleCommand(command);
            qCDebug(lcUi).noquote() << "Sent to" << label << ":" << command;
        } else {
            qCDebug(lcUi).noquote() << label << "is not available or not running";
            if (m_usiLog) {
                m_usiLog->appendStatus(tr("%1: エンジンが起動していません").arg(label));
            }
        }
    };

    if (target == 0 || target == 2) sendIfReady(usi1, QStringLiteral("E1"));
    if (target == 1 || target == 2) sendIfReady(usi2, QStringLiteral("E2"));
}

std::optional<UsiPosition> AnalysisModule::positionForMate() const
{
    const KifuNavigationState* navState = m_core.navState();
    if (!navState) return std::nullopt;
    return MateSearchPosition::forLine(navState->currentRecordLine(), navState->currentSfen());
}

void AnalysisModule::startTsumeSearch()
{
    if (m_pendingTsume.has_value()) return;
    const std::optional<UsiPosition> position = positionForMate();
    if (!position) {
        NotificationPresenter::warning(
            &m_window,
            tr("詰み探索"),
            tr("詰み探索用の局面（SFEN）が取得できません。棋譜を読み込むか局面を指定してください。"));
        return;
    }

    AnalysisOptions options;
    {
        TsumeShogiSearchDialog dialog(&m_window);
        if (dialog.exec() != QDialog::Accepted) return;
        const std::optional<EngineEntry> engine = dialog.engine();
        if (!engine) {
            NotificationPresenter::warning(
                &m_window,
                tr("詰み探索"),
                tr("詰み探索エンジンの選択が不正です。"));
            return;
        }
        options.mode = AnalysisOptions::Mode::Tsume;
        options.enginePath = engine->path;
        options.engineName = engine->name;
        options.position = *position;
        options.byoyomiMs = dialog.timeLimitMs();
    }
    m_pendingTsume = std::move(options);
    QTimer::singleShot(0, this, &AnalysisModule::startPendingTsumeSearch);
}

void AnalysisModule::startPendingTsumeSearch()
{
    if (!m_pendingTsume.has_value()) return;
    AnalysisOptions options = std::move(*m_pendingTsume);
    m_pendingTsume.reset();
    if (const std::optional<UsiPosition> livePosition = positionForMate()) {
        options.position = *livePosition;
    }
    if (m_analysisSession) m_analysisSession->start(options);
}

ThinkingPanel* AnalysisModule::thinkingPanel() const { return m_thinkingPanel; }
ConsiderationPanel* AnalysisModule::considerationTab() const { return m_considerationTab; }
UsiLogPanel* AnalysisModule::usiLog() const { return m_usiLog; }
CsaLogPanel* AnalysisModule::csaLog() const { return m_csaLog; }
EvaluationChartWidget* AnalysisModule::evalChart() const { return m_evalChart; }
AnalysisResultsPanel* AnalysisModule::analysisResults() const { return m_analysisResults; }
