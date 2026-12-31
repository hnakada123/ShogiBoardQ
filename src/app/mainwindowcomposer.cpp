/// @file mainwindowcomposer.cpp
/// @brief 2 層 DAG（AppCoreServices + 6 モジュール）を組み立てる合成ルートの実装

#include "mainwindowcomposer.h"
#include "themeicons.h"
#include "ui_mainwindow.h"

#include <QDockWidget>
#include <QMainWindow>

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "branchtreeeditcontroller.h"
#include "branchtreeview.h"
#include "candidatearrowpresenter.h"
#include "commenteditorpanel.h"
#include "considerationpanel.h"
#include "csagamecoordinator.h"
#include "csalogpanel.h"
#include "dialoglauncher.h"
#include "kifufilecontroller.h"
#include "dockregistry.h"
#include "enginedisplaypresenter.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "gamechannels.h"
#include "josekiregistrationcontroller.h"
#include "josekistudyuicontroller.h"
#include "josekitreewindow.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "kifuanalysiscommentcontroller.h"
#include "kifudocument.h"
#include "kifulibraryuicontroller.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "livegamesession.h"
#include "localgameuicontroller.h"
#include "mainwindowactionpolicy.h"
#include "mainwindowactions.h"
#include "matchcoordinator.h"
#include "matchrecordsession.h"
#include "notificationpresenter.h"
#include "positioneditsession.h"
#include "recordpane.h"
#include "thinkingpanel.h"
#include "uistatepolicymanager.h"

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
    if (m_core) {
        disconnect(&m_core->activity(), &AppActivityState::changed, nullptr, nullptr);
    }
}

void MainWindowComposer::compose()
{
    m_ui.setupUi(&m_window);
    AppTheme::shadeActionIcons(&m_window);
    MainWindowActionPolicy::apply(m_ui);
    m_window.setDockNestingEnabled(true);

    buildModules();
    wireModules();

    m_record->initializeDisplay();
    m_shell->finalizeUi();
}

void MainWindowComposer::buildModules()
{
    m_core = std::make_unique<AppCoreServices>();
    m_record = std::make_unique<RecordModule>(m_window, m_ui.statusbar, *m_core);
    m_board = std::make_unique<BoardModule>(m_window, m_ui, *m_core, m_record->branchEdit());
    m_analysis = std::make_unique<AnalysisModule>(
        m_window, m_ui.statusbar, *m_core, *m_record, m_board->boardArrows(), m_board->shogiView());
    m_match = std::make_unique<MatchModule>(m_window, m_ui.statusbar, *m_core, *m_record, *m_board, *m_analysis);
    m_joseki = std::make_unique<JosekiModule>(m_window, m_ui.statusbar, *m_core, *m_record, *m_board, *m_analysis);
    m_shell = std::make_unique<ShellModule>(
        m_window, m_ui, *m_core, *m_record, *m_board, *m_analysis, *m_match, *m_joseki);

    DockRegistry* docks = m_shell->dockRegistry();
    using Id = DockRegistry::DockId;
    m_joseki->attachDocks(docks->dock(Id::Joseki), docks->dock(Id::JosekiTree));
    m_analysis->attachDocks(docks->dock(Id::AnalysisResults), docks->dock(Id::EvalChart));
}

void MainWindowComposer::wireModules()
{
    m_record->wireInternal(m_ui.statusbar);
    m_board->wireInternal();
    m_analysis->wireInternal();
    m_match->wireInternal();
    m_joseki->wireInternal();
    m_shell->wireInternal();

    m_record->wireMenuActions(m_ui);
    m_board->wireMenuActions(m_ui);
    m_analysis->wireMenuActions(m_ui);
    m_match->wireMenuActions(m_ui);
    m_joseki->wireMenuActions(m_ui);
    m_shell->wireMenuActions(m_ui);

    wireUiPolicyProjections();
    wireCrossModule();
}

void MainWindowComposer::wireUiPolicyProjections()
{
    UiStatePolicyManager* uiPolicy = m_shell->uiStatePolicy();
    KifuNavigationController* nav = m_record->kifuNavController();
    RecordPane* recordPane = m_record->recordPane();
    BranchTreeView* branchTree = m_record->branchTreeView();
    EvaluationChartWidget* chart = m_analysis->evalChart();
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
    connect(uiPolicy, &UiStatePolicyManager::recordEditEnabledChanged,
            m_analysis->analysisResults(), &AnalysisResultsPanel::setRecordAllowed);

    connect(uiPolicy, &UiStatePolicyManager::recordAnnotationEnabledChanged,
            m_record->commentEditor(), &CommentEditorPanel::setEditingEnabled);
    connect(uiPolicy, &UiStatePolicyManager::recordAnnotationEnabledChanged,
            recordPane, &RecordPane::setBookmarkEditEnabled);

    uiPolicy->syncWidgetPolicies();
}

void MainWindowComposer::wireCrossModule()
{
    KifuNavigationController* nav = m_record->kifuNavController();
    EvaluationChartWidget* chart = m_analysis->evalChart();
    NotificationPresenter* notifications = m_shell->notifications();

    // Record <-> Analysis / Shell
    connect(chart, &EvaluationChartWidget::plyClicked, nav, &KifuNavigationController::selectPly);
    connect(chart, &EvaluationChartWidget::analysisPlyClicked, nav, &KifuNavigationController::selectPlyOnLine);
    connect(m_core->document(), &KifuDocument::replaced, m_analysis->evalGraph(), &EvaluationGraphPresenter::clear);
    connect(m_core->document(), &KifuDocument::replaced, m_analysis->engineDisplay(), &EngineDisplayPresenter::clearAll);
    // 開いた棋譜のコメントに残してある解析結果を出す（前の棋譜の結果・エンジン名を消し終えた後の知らせで）
    connect(m_core->document(), &KifuDocument::recordOpened,
            m_analysis->kifuAnalysisComments(), &KifuAnalysisCommentController::showRecordedResults);
    connect(m_record->kifuLoader(), &KifuLoader::errorOccurred, notifications, &NotificationPresenter::displayErrorMessage);
    connect(m_record->kifuLoader(), &KifuLoader::warningOccurred, notifications, &NotificationPresenter::displayWarningMessage);

    // Shell -> Record
    connect(m_shell->dialogLauncher(), &DialogLauncher::kifuSaved,
            m_record->kifuFileController(), &KifuFileController::announceSavedElsewhere);

    // Analysis <-> Shell
    connect(m_shell->dialogLauncher(), &DialogLauncher::engineListChanged,
            m_analysis->considerationTab(), &ConsiderationPanel::reloadEngines);
    connect(chart, &EvaluationChartWidget::settingsRequested,
            m_shell->dialogLauncher(), &DialogLauncher::displayEvaluationChartSettings);
    connect(m_analysis->analysisSession(), &AnalysisSession::messageRequested,
            notifications, &NotificationPresenter::showInformation);
    connect(m_shell->arrows(), &CandidateArrowPresenter::displayStateChanged,
            m_analysis->thinkingPanel(), &ThinkingPanel::setArrowDisplayState);

    // Board -> Shell
    connect(m_board->positionEdit(), &PositionEditSession::editingStarted,
            m_shell->actions(), &MainWindowActions::resetRecordForEditedPosition);
    connect(m_board->positionEdit(), &PositionEditSession::editingFinished,
            m_shell->actions(), &MainWindowActions::resetRecordForEditedPosition);

    // Match -> Analysis / Shell
    GameChannels* channels = m_core->channels();
    connect(channels, &GameChannels::engineMovePlayed, m_analysis->evalGraph(), &EvaluationGraphPresenter::plotEngineScore);
    connect(channels, &GameChannels::matchEngineStarted, m_analysis->engineDisplay(), &EngineDisplayPresenter::showMatchEngine);
    connect(channels, &GameChannels::engineStarting, m_analysis->engineDisplay(), &EngineDisplayPresenter::clearEngineLogs);
    connect(m_core->coordinator(), &MatchCoordinator::movesUndone, m_analysis->evalGraph(), &EvaluationGraphPresenter::trimToPly);
    connect(m_core->coordinator(), &MatchCoordinator::resumeAvailabilityChanged,
            m_shell->uiStatePolicy(), &UiStatePolicyManager::refreshResumeAvailability);
    connect(m_core->liveGameSession(), &LiveGameSession::activeChanged,
            m_shell->uiStatePolicy(), &UiStatePolicyManager::refreshRecordEditAvailability);

    CsaGameCoordinator* csa = m_core->csaGame();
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
    connect(m_joseki->studyController(), &JosekiStudyUiController::courseCatalogChanged,
            m_record->kifuLibraryUi()->library(), &KifuLibrarySession::reloadOpenings);

    // JosekiStudy -> Match / Analysis (この局面から Shidare と対局 / メイン画面で検討)
    LocalGameUiController* localGameUi = m_match->localGameUi();
    QDockWidget* considerationDock = m_shell->dockRegistry()->dock(DockRegistry::DockId::Consideration);
    m_joseki->studyController()->setMainWindowHandoffs(
        [localGameUi](Turn humanSide) {
            if (localGameUi) localGameUi->startGameFromCurrentPositionWithShidare(humanSide);
        },
        [considerationDock]() {
            if (!considerationDock) return;
            considerationDock->show();
            considerationDock->raise();
        });
}

void MainWindowComposer::shutdown()
{
    if (m_shutdownDone) return;
    m_shutdownDone = true;
    if (m_shell) m_shell->saveState();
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
