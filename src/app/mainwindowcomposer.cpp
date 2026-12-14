/// @file mainwindowcomposer.cpp
/// @brief 6 つのドメインモジュールを組み立てる合成ルートの実装

#include "mainwindowcomposer.h"
#include "ui_mainwindow.h"

#include <QMainWindow>

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "boardarrowactions.h"
#include "branchtreeeditcontroller.h"
#include "branchtreeview.h"
#include "candidatearrowpresenter.h"
#include "commenteditorpanel.h"
#include "considerationpanel.h"
#include "csagamecoordinator.h"
#include "csagameuicontroller.h"
#include "csalogpanel.h"
#include "dialoglauncher.h"
#include "dockregistry.h"
#include "enginedisplaypresenter.h"
#include "engineslots.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "gameboard.h"
#include "gamechannels.h"
#include "gameinfopane.h"
#include "josekiregistrationcontroller.h"
#include "josekitreewindow.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "localgameuicontroller.h"
#include "mainwindowactions.h"
#include "matchcoordinator.h"
#include "matchrecordsession.h"
#include "menuwindow.h"
#include "menuwindowcontroller.h"
#include "notificationpresenter.h"
#include "positioneditsession.h"
#include "recordpane.h"
#include "thinkingpanel.h"
#include "uistatepolicymanager.h"
#include "usilogpanel.h"

MainWindowComposer::MainWindowComposer(QMainWindow& window, Ui::MainWindow& ui,
                                       std::function<void()> quitWithoutConfirmation)
    : QObject(nullptr)
    , m_window(window)
    , m_ui(ui)
    , m_quitWithoutConfirmation(std::move(quitWithoutConfirmation))
{
}

MainWindowComposer::~MainWindowComposer()
{
    disconnect(&m_activity, &AppActivityState::changed, nullptr, nullptr);
    if (m_match && m_match->channels()) m_match->channels()->setRecordSinkAll(nullptr);
}

void MainWindowComposer::compose()
{
    m_ui.setupUi(&m_window);
    m_window.setDockNestingEnabled(true);

    buildModules();
    finishModuleSetup();
    wireCrossModule();

    m_record->initializeDisplay();
    m_shell->finalizeUi(m_window);
}

void MainWindowComposer::buildModules()
{
    m_engines = std::make_unique<EngineSlots>();
    m_record = std::make_unique<RecordModule>(m_window, m_ui.statusbar);
    m_board = std::make_unique<BoardModule>(
        m_window, m_ui.actionShowJosekiArrows, m_record->navState(), m_record->branchTree()->root()->sfen());
    m_match = std::make_unique<MatchModule>(
        m_engines.get(), m_board->gameBoard(), m_board->clock(),
        &m_activity, m_record->liveGameSession());
    m_analysis = std::make_unique<AnalysisModule>(m_window, m_board->boardArrows());

    m_record->setupControllers(m_window, m_match->operationPolicy(), &m_activity,
                               &m_pendingEditors, m_board->gameBoard()->board());
    m_board->setupMoves(&m_activity, m_match->operationPolicy(), m_match->channels(), m_record->branchEdit());
    m_analysis->setupSessions(m_window, m_engines.get(), &m_activity, m_record->document(),
                              m_record->navState(), m_record->liveGameSession(), m_board->shogiView());

    JosekiModule::Deps jDeps;
    jDeps.window = &m_window;
    jDeps.statusBar = m_ui.statusbar;
    jDeps.josekiArrowsAction = m_board->boardArrows()->joseki();
    jDeps.navState = m_record->navState();
    jDeps.operationPolicy = m_match->operationPolicy();
    jDeps.activity = &m_activity;
    jDeps.boardMoves = m_board->boardMoves();
    jDeps.branchEdit = m_record->branchEdit();
    jDeps.navController = m_record->kifuNavController();
    jDeps.analysisModel = m_analysis->model();
    m_joseki = std::make_unique<JosekiModule>(jDeps);

    m_board->setupPresenters(m_record->document(), &m_activity, m_engines.get(), m_analysis->analysisSession(),
                             {m_analysis->thinking1(), m_analysis->thinking2()}, m_analysis->consideration(),
                             m_joseki->book(), m_joseki->windowController()->displayAction(),
                             m_match->operationPolicy());

    m_shell = std::make_unique<ShellModule>(m_window, m_ui, m_board->shogiView(), m_board->timePresenter());

    DockRegistry::Contents contents{};
    using Id = DockRegistry::DockId;
    const auto put = [&contents](Id id, QWidget* content) { contents.at(static_cast<std::size_t>(id)) = content; };
    put(Id::Record, m_record->recordPane());
    put(Id::GameInfo, m_record->gameInfoPane());
    put(Id::Thinking, m_analysis->thinkingPanel());
    put(Id::Consideration, m_analysis->considerationTab());
    put(Id::UsiLog, m_analysis->usiLog());
    put(Id::CsaLog, m_analysis->csaLog());
    put(Id::Comment, m_record->commentEditor());
    put(Id::BranchTree, m_record->branchTreeView());
    put(Id::EvalChart, m_analysis->evalChart());
    put(Id::Menu, m_shell->menuWindowController()->menuWindow());
    put(Id::Joseki, m_joseki->windowController()->josekiWindow());
    put(Id::JosekiTree, m_joseki->treeController()->treeWindow());
    put(Id::AnalysisResults, m_analysis->analysisResults());
    m_shell->setupDocks(m_window, m_ui, contents);

    DockRegistry* docks = m_shell->dockRegistry();
    m_joseki->attachDocks(docks->dock(Id::Joseki), docks->dock(Id::JosekiTree));
    m_analysis->setupKifuAnalysis(m_window, docks->dock(Id::AnalysisResults),
                                  m_record->navState(), m_record->kifuNavController());
}

void MainWindowComposer::finishModuleSetup()
{
    MatchModule::UiDeps mUi;
    mUi.window = &m_window;
    mUi.statusBar = m_ui.statusbar;
    mUi.activity = &m_activity;
    mUi.document = m_record->document();
    mUi.navState = m_record->navState();
    mUi.liveSession = m_record->liveGameSession();
    mUi.kifuLoader = m_record->kifuLoader();
    mUi.kifuFileController = m_record->kifuFileController();
    mUi.evalGraph = m_analysis->evalGraph();
    mUi.engineDisplay = m_analysis->engineDisplay();
    mUi.pendingEditors = &m_pendingEditors;
    mUi.timePresenter = m_board->timePresenter();
    mUi.shogiView = m_board->shogiView();
    mUi.appearance = m_shell->appearance();
    mUi.josekiBook = m_joseki->book();
    m_match->setupUi(mUi);

    ShellModule::ControllerDeps sDeps;
    sDeps.window = &m_window;
    sDeps.ui = &m_ui;
    sDeps.activity = &m_activity;
    sDeps.operationPolicy = m_match->operationPolicy();
    sDeps.evalChart = m_analysis->evalChart();
    sDeps.matchCommands = m_match->commands();
    sDeps.localGameUi = m_match->localGameUi();
    sDeps.positionEdit = m_board->positionEdit();
    sDeps.kifuFileController = m_record->kifuFileController();
    sDeps.sessionReset = m_match->sessionReset();
    sDeps.analysisSession = m_analysis->analysisSession();
    sDeps.engines = m_engines.get();
    sDeps.shogiView = m_board->shogiView();
    sDeps.pieceSoundPlayer = m_board->pieceSoundPlayer();
    sDeps.byoyomiSoundPlayer = m_board->byoyomiSoundPlayer();
    m_shell->setupControllers(sDeps);

    m_record->wireInternal(m_pendingEditors, m_ui.statusbar);
    m_board->wireInternal();
    m_match->wireInternal();
    m_analysis->wireInternal();
    m_joseki->wireInternal();
    m_shell->wireInternal();

    m_record->wireMenuActions(m_ui);
    m_board->wireMenuActions(m_ui);
    m_match->wireMenuActions(m_ui);
    m_analysis->wireMenuActions(m_ui);
    m_shell->wireMenuActions(m_ui);
}

void MainWindowComposer::wireCrossModule()
{
    KifuNavigationController* nav = m_record->kifuNavController();
    EvaluationChartWidget* chart = m_analysis->evalChart();
    NotificationPresenter* notifications = m_shell->notifications();

    // Record <-> Analysis / Shell / Joseki（UI 状態ポリシーの各パネルへの投影）
    UiStatePolicyManager* uiPolicy = m_shell->uiStatePolicy();
    RecordPane* recordPane = m_record->recordPane();
    BranchTreeView* branchTree = m_record->branchTreeView();
    ConsiderationPanel* considerationTab = m_analysis->considerationTab();
    JosekiWindow* josekiWindow = m_joseki->windowController()->josekiWindow();
    JosekiTreeWindow* josekiTreeWindow = m_joseki->treeController()->treeWindow();

    nav->bindButtons(chart->stepButtons());
    connect(uiPolicy, &UiStatePolicyManager::navigationEnabledChanged,
            nav, &KifuNavigationController::setStepActionsEnabled);
    connect(uiPolicy, &UiStatePolicyManager::navigationEnabledChanged,
            recordPane, &RecordPane::setNavigationEnabled);
    connect(uiPolicy, &UiStatePolicyManager::navigationEnabledChanged,
            chart, &EvaluationChartWidget::setNavigationEnabled);
    connect(uiPolicy, &UiStatePolicyManager::navigationEnabledChanged,
            branchTree, &BranchTreeView::setClickEnabled);
    connect(uiPolicy, &UiStatePolicyManager::navigationEnabledChanged,
            josekiWindow, &JosekiWindow::setDeviationEnabled);
    connect(uiPolicy, &UiStatePolicyManager::navigationEnabledChanged,
            josekiTreeWindow, &JosekiTreeWindow::setNavigationEnabled);
    connect(uiPolicy, &UiStatePolicyManager::considerationStartEnabledChanged,
            considerationTab, &ConsiderationPanel::setStartConsiderationEnabled);
    connect(uiPolicy, &UiStatePolicyManager::recordEditEnabledChanged,
            josekiWindow, &JosekiWindow::setExpandEnabled);

    const bool navEnabled = uiPolicy->isEnabled(UiStatePolicyManager::UiElement::WidgetNavigation);
    nav->setStepActionsEnabled(navEnabled);
    recordPane->setNavigationEnabled(navEnabled);
    chart->setNavigationEnabled(navEnabled);
    branchTree->setClickEnabled(navEnabled);
    josekiWindow->setDeviationEnabled(navEnabled);
    josekiTreeWindow->setNavigationEnabled(navEnabled);
    considerationTab->setStartConsiderationEnabled(
        uiPolicy->isEnabled(UiStatePolicyManager::UiElement::WidgetConsiderationStart));
    josekiWindow->setExpandEnabled(
        uiPolicy->isEnabled(UiStatePolicyManager::UiElement::WidgetJosekiExpand));
    connect(chart, &EvaluationChartWidget::plyClicked, nav, &KifuNavigationController::selectPly);
    connect(chart, &EvaluationChartWidget::analysisPlyClicked, nav, &KifuNavigationController::selectPlyOnLine);

    connect(m_record->document(), &KifuDocument::replaced, m_analysis->evalGraph(), &EvaluationGraphPresenter::clear);
    connect(m_record->document(), &KifuDocument::replaced, m_analysis->engineDisplay(), &EngineDisplayPresenter::clearAll);
    connect(m_record->kifuLoader(), &KifuLoader::errorOccurred, notifications, &NotificationPresenter::displayErrorMessage);
    connect(m_record->kifuLoader(), &KifuLoader::warningOccurred, notifications, &NotificationPresenter::displayWarningMessage);

    // Analysis <-> Shell / Board
    connect(m_shell->dialogLauncher(), &DialogLauncher::engineListChanged,
            m_analysis->considerationTab(), &ConsiderationPanel::reloadEngines);
    connect(chart, &EvaluationChartWidget::settingsRequested,
            m_shell->dialogLauncher(), &DialogLauncher::displayEvaluationChartSettings);
    connect(m_analysis->analysisSession(), &AnalysisSession::messageRequested,
            notifications, &NotificationPresenter::showInformation);
    connect(m_board->arrows(), &CandidateArrowPresenter::displayStateChanged,
            m_analysis->thinkingPanel(), &ThinkingPanel::setArrowDisplayState);

    // Board -> Shell
    connect(m_board->positionEdit(), &PositionEditSession::editingStarted,
            m_shell->actions(), &MainWindowActions::resetRecordForEditedPosition);
    connect(m_board->positionEdit(), &PositionEditSession::editingFinished,
            m_shell->actions(), &MainWindowActions::resetRecordForEditedPosition);

    // Match -> Analysis / Shell
    GameChannels* channels = m_match->channels();
    connect(channels, &GameChannels::engineMovePlayed, m_analysis->evalGraph(), &EvaluationGraphPresenter::plotEngineScore);
    connect(channels, &GameChannels::matchEngineStarted, m_analysis->engineDisplay(), &EngineDisplayPresenter::showMatchEngine);
    connect(channels, &GameChannels::engineStarting, m_analysis->engineDisplay(), &EngineDisplayPresenter::clearEngineLogs);
    connect(m_match->coordinator(), &MatchCoordinator::movesUndone, m_analysis->evalGraph(), &EvaluationGraphPresenter::trimToPly);
    connect(m_match->coordinator(), &MatchCoordinator::resumeAvailabilityChanged,
            m_shell->uiStatePolicy(), &UiStatePolicyManager::refreshResumeAvailability);
    connect(m_match->localGameUi(), &LocalGameUiController::gameStarting,
            m_analysis->engineDisplay(), &EngineDisplayPresenter::clearEngineLogs);
    connect(m_match->csaUi(), &CsaGameUiController::gameStarting,
            m_analysis->engineDisplay(), &EngineDisplayPresenter::clearEngineLogs);

    CsaGameCoordinator* csa = m_match->csaGame();
    CsaLogPanel* csaLog = m_analysis->csaLog();
    connect(csa, &CsaGameCoordinator::connectionStateChanged, csaLog, &CsaLogPanel::setConnected);
    connect(csa, &CsaGameCoordinator::csaCommLogAppended, csaLog, &CsaLogPanel::append);
    connect(csaLog, &CsaLogPanel::csaRawCommandRequested, csa, &CsaGameCoordinator::sendRawCommand);

    // Record / Match / Analysis -> Joseki
    JosekiRegistrationController* reg = m_joseki->registration();
    connect(m_record->branchEdit(), &BranchTreeEditController::boardMoveRecorded,
            reg, &JosekiRegistrationController::recordBoardMove);
    connect(m_match->recordSession(), &MatchRecordSession::gameMoveRecorded,
            reg, &JosekiRegistrationController::recordBoardMove);
    connect(m_analysis->thinkingPanel(), &ThinkingPanel::rowContextMenuAboutToShow,
            reg, &JosekiRegistrationController::onThinkingRowContextMenu);
    connect(m_analysis->considerationTab(), &ConsiderationPanel::rowContextMenuAboutToShow,
            reg, &JosekiRegistrationController::onThinkingRowContextMenu);
    connect(m_analysis->analysisResults(), &AnalysisResultsPanel::rowContextMenuAboutToShow,
            reg, &JosekiRegistrationController::onAnalysisRowContextMenu);
}

void MainWindowComposer::shutdown()
{
    if (m_shutdownDone) return;
    m_shutdownDone = true;
    if (m_shell) m_shell->saveState(m_window);
    if (m_match) m_match->shutdown();
    // 終了の確認は済んだ（自動化からの終了では確認しない）。この後 Qt が切り離したドックを閉じるときに、
    // 定跡の未保存の確認をもう一度出して終了を止めないようにする
    if (m_joseki) m_joseki->shutdown();
}

bool MainWindowComposer::confirmClose()
{
    if (m_record && !m_record->confirmClose()) return false;
    return !m_joseki || m_joseki->confirmClose();
}
