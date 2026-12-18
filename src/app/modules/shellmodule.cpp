/// @file shellmodule.cpp
/// @brief ウィンドウ外殻・ドック・メニュー・状態ポリシー・通知・候補手矢印モジュールの実装

#include "shellmodule.h"
#include "analysismodule.h"
#include "appcoreservices.h"
#include "boardmodule.h"
#include "josekimodule.h"
#include "matchmodule.h"
#include "recordmodule.h"
#include "ui_mainwindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QMainWindow>
#ifdef QT_DEBUG
#include <QShortcut>
#endif

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "appsettings.h"
#include "automationserver.h"
#include "branchtreeview.h"
#include "candidatearrowpresenter.h"
#include "commenteditorpanel.h"
#include "considerationpanel.h"
#include "csalogpanel.h"
#include "dialoglauncher.h"
#include "docklayoutmanager.h"
#include "engineslots.h"
#include "errorbus.h"
#include "evaluationchartwidget.h"
#include "gameinfopane.h"
#include "imageexportcontroller.h"
#include "josekitreewindow.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "kifufilecontroller.h"
#include "languagecontroller.h"
#include "localgameuicontroller.h"
#include "mainwindowappearancecontroller.h"
#include "matchcommandcontroller.h"
#include "menuwindow.h"
#include "menuwindowcontroller.h"
#include "notificationpresenter.h"
#include "positioneditsession.h"
#include "recordpane.h"
#ifdef QT_DEBUG
#include "screenshotservice.h"
#endif
#include "sessionresetcoordinator.h"
#include "settingsresetcontroller.h"
#include "sfenutils.h"
#include "thinkingpanel.h"
#include "uistatepolicymanager.h"
#include "usilogpanel.h"

namespace {
template<class Receiver>
void bindCheck(QAction* action, bool checked, Receiver* receiver, void (Receiver::*slot)(bool))
{
    action->setIconVisibleInMenu(false);
    action->setChecked(checked);
    QObject::connect(action, &QAction::toggled, receiver, slot);
}
} // namespace

ShellModule::ShellModule(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                         RecordModule& record, BoardModule& board, AnalysisModule& analysis,
                         MatchModule& match, JosekiModule& joseki)
    : QObject(nullptr)
    , m_window(window)
    , m_core(core)
    , m_record(record)
    , m_board(board)
    , m_analysis(analysis)
    , m_match(match)
    , m_joseki(joseki)
{
    m_notifications = std::make_unique<NotificationPresenter>(NotificationPresenter::Deps{&window});
    m_menuWindowController = std::make_unique<MenuWindowController>(
        MenuWindowController::Deps{&window, window.menuBar()});

    createDocks(window, ui, record, analysis, joseki);
    createControllers(window, ui);
}

ShellModule::~ShellModule() = default;

void ShellModule::createDocks(QMainWindow& window, Ui::MainWindow& ui, RecordModule& record,
                              AnalysisModule& analysis, JosekiModule& joseki)
{
    DockRegistry::Contents contents{};
    using Id = DockRegistry::DockId;
    const auto put = [&contents](Id id, QWidget* content) { contents.at(static_cast<std::size_t>(id)) = content; };
    put(Id::Record, record.recordPane());
    put(Id::GameInfo, record.gameInfoPane());
    put(Id::Thinking, analysis.thinkingPanel());
    put(Id::Consideration, analysis.considerationTab());
    put(Id::UsiLog, analysis.usiLog());
    put(Id::CsaLog, analysis.csaLog());
    put(Id::Comment, record.commentEditor());
    put(Id::BranchTree, record.branchTreeView());
    put(Id::EvalChart, analysis.evalChart());
    put(Id::Menu, m_menuWindowController->menuWindow());
    put(Id::Joseki, joseki.windowController()->josekiWindow());
    put(Id::JosekiTree, joseki.treeController()->treeWindow());
    put(Id::AnalysisResults, analysis.analysisResults());

    m_dockRegistry = std::make_unique<DockRegistry>(&window, ui.Display);
    m_dockRegistry->createAll(contents);
    m_menuWindowController->attachDock(m_dockRegistry->dock(Id::Menu));
    m_dockLayoutManager = std::make_unique<DockLayoutManager>(&window, m_dockRegistry.get(), ui.menuSavedLayouts);
}

void ShellModule::createControllers(QMainWindow& window, Ui::MainWindow& ui)
{
    UiStatePolicyManager::Deps ud;
    ud.ui = &ui;
    ud.policy = m_core.operationPolicy();
    ud.activity = &m_core.activity();
    m_uiStatePolicy = std::make_unique<UiStatePolicyManager>(ud);

    LanguageController::Deps ld;
    ld.parentWidget = &window;
    ld.systemLanguage = ui.actionLanguageSystem;
    ld.japanese = ui.actionLanguageJapanese;
    ld.english = ui.actionLanguageEnglish;
    ld.chineseSimplified = ui.actionLanguageChineseSimplified;
    ld.chineseTraditional = ui.actionLanguageChineseTraditional;
    ld.notationAuto = ui.actionNotationAuto;
    ld.notationJapanese = ui.actionNotationJapanese;
    ld.notationWestern = ui.actionNotationWestern;
    m_languageController = std::make_unique<LanguageController>(ld);

    DialogLauncher::Deps dl;
    dl.parentWidget = &window;
    dl.shogiView = m_board.shogiView();
    dl.pieceSoundPlayer = m_board.pieceSoundPlayer();
    dl.byoyomiSoundPlayer = m_board.byoyomiSoundPlayer();
    dl.evalChart = m_analysis.evalChart();
    m_dialogLauncher = std::make_unique<DialogLauncher>(dl);

    m_images = std::make_unique<ImageExportController>(
        ImageExportController::Deps{&window, m_board.shogiView(), m_analysis.evalChart()});
    m_settingsReset = std::make_unique<SettingsResetController>(&window);

    CandidateArrowPresenter::Deps ad;
    ad.view = m_board.shogiView();
    ad.engines = m_core.engines();
    ad.thinking = {m_analysis.thinking1(), m_analysis.thinking2()};
    ad.activity = &m_core.activity();
    ad.analysis = m_analysis.analysisSession();
    ad.consideration = m_analysis.consideration();
    ad.arrows = m_board.boardArrows();
    ad.josekiBook = m_core.josekiBook();
    ad.josekiDisplay = m_joseki.windowController()->displayAction();
    ad.operationPolicy = m_core.operationPolicy();
    m_arrows = std::make_unique<CandidateArrowPresenter>(ad);

#ifdef QT_DEBUG
    m_debugScreenshot = std::make_unique<ScreenshotService>(&window);
    auto* shortcut = new QShortcut(Qt::Key_F12, &window);
    connect(shortcut, &QShortcut::activated, this, &ShellModule::onDebugScreenshotActivated);
#endif
}

void ShellModule::wireInternal()
{
    connect(&ErrorBus::instance(), &ErrorBus::messagePosted,
            m_notifications.get(), &NotificationPresenter::displayMessage);
}

void ShellModule::wireMenuActions(Ui::MainWindow& ui)
{
    DialogLauncher* dialogs = m_dialogLauncher.get();
    ImageExportController* imgs = m_images.get();
    MainWindowAppearanceController* app = m_board.appearance();

    // ファイル・編集（外殻系）
    connect(ui.actionNewGame, &QAction::triggered, this, &ShellModule::resetToInitialState);
    connect(ui.actionSaveBoardImage, &QAction::triggered, imgs, &ImageExportController::saveBoardImage);
    connect(ui.actionSaveEvaluationGraph, &QAction::triggered, imgs, &ImageExportController::saveEvalGraphImage);
    connect(ui.actionQuit, &QAction::triggered, this, &ShellModule::requestQuit);
    connect(ui.actionCopyBoardToClipboard, &QAction::triggered, imgs, &ImageExportController::copyBoardToClipboard);
    connect(ui.actionCopyEvalGraphToClipboard, &QAction::triggered, imgs, &ImageExportController::copyEvalGraphToClipboard);
    connect(ui.actionStartEditPosition, &QAction::triggered, this, &ShellModule::beginPositionEditing);

    // 対局メニューの独立ダイアログ
    connect(ui.actionTsumePlay, &QAction::triggered, dialogs, &DialogLauncher::displayTsumePlayDialog);
    connect(ui.actionTsumeshogiGenerator, &QAction::triggered, dialogs, &DialogLauncher::displayTsumeshogiGeneratorDialog);
    connect(ui.actionJishogiScore, &QAction::triggered, dialogs, &DialogLauncher::displayJishogiScoreDialog);

    // 表示メニュー・ドック配置・ツールバー
    connect(ui.actionFlipBoard, &QAction::triggered, app, &MainWindowAppearanceController::flipBoard);
    connect(ui.actionEnlargeBoard, &QAction::triggered, app, &MainWindowAppearanceController::onActionEnlargeBoardTriggered);
    connect(ui.actionShrinkBoard, &QAction::triggered, app, &MainWindowAppearanceController::onActionShrinkBoardTriggered);
    connect(ui.actionBoardAppearance, &QAction::triggered, dialogs, &DialogLauncher::displayBoardAppearanceDialog);
    connect(ui.actionFontSettings, &QAction::triggered, dialogs, &DialogLauncher::displayFontSettingsDialog);
    bindCheck(ui.actionToolBar, app->isToolBarVisible(), app, &MainWindowAppearanceController::onToolBarVisibilityToggled);
    connect(ui.actionResetDockLayout, &QAction::triggered, m_dockRegistry.get(), &DockRegistry::resetToDefault);
    connect(ui.actionSaveDockLayout, &QAction::triggered, m_dockLayoutManager.get(), &DockLayoutManager::saveLayoutAs);
    m_dockLayoutManager->bindLockAction(ui.actionLockDocks);
    connect(ui.actionMenuWindow, &QAction::triggered, m_menuWindowController.get(), &MenuWindowController::toggleWindow);

    // 設定・ヘルプメニュー
    connect(ui.actionEngineSettings, &QAction::triggered, dialogs, &DialogLauncher::displayEngineSettingsDialog);
    connect(ui.actionPieceSoundSettings, &QAction::triggered, dialogs, &DialogLauncher::displayPieceSoundSettingsDialog);
    connect(ui.actionByoyomiSoundSettings, &QAction::triggered, dialogs, &DialogLauncher::displayByoyomiSoundSettingsDialog);
    connect(ui.actionResetSettings, &QAction::triggered, m_settingsReset.get(), &SettingsResetController::confirmAndQuit);
    bindCheck(ui.actionNotationOrigin, m_languageController->notationOrigin(),
              m_languageController.get(), &LanguageController::onOriginTriggered);
    connect(ui.actionNotationHelp, &QAction::triggered, m_languageController.get(), &LanguageController::showNotationHelp);
    connect(ui.actionVersionInfo, &QAction::triggered, dialogs, &DialogLauncher::displayVersionInformation);
    connect(ui.actionOpenWebsite, &QAction::triggered, dialogs, &DialogLauncher::openProjectWebsite);
    connect(ui.actionAboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);
}

void ShellModule::finalizeUi(QMainWindow& window)
{
    const QSize windowSize = AppSettings::mainWindowSize();
    if (windowSize.width() > 100 && windowSize.height() > 100) window.resize(windowSize);
    m_dockLayoutManager->restoreStartupLayoutIfSet();
    m_board.appearance()->installAppToolTips();
}

void ShellModule::saveState(const QMainWindow& window)
{
    AppSettings::mainWindowSize.set(window.size());
    if (m_dockRegistry) m_dockRegistry->saveStates();
}

void ShellModule::setAutomationServer(std::unique_ptr<AutomationServer> server)
{
    m_automationServer = std::move(server);
}

MainWindowAppearanceController* ShellModule::appearance() const
{
    return m_board.appearance();
}

void ShellModule::beginPositionEditing()
{
    // 編集を始めると棋譜は開始局面だけになるため、未保存の棋譜は先に保存するか確認する。
    // やめたときは中断した対局も残す
    if (!m_record.kifuFileController()->confirmDiscardUnsaved()) return;
    m_match.localGameUi()->discardInterruptedGame();
    m_board.positionEdit()->begin();
}

void ShellModule::resetRecordForEditedPosition(const QString& sfen)
{
    m_match.sessionReset()->resetToNewRecord(sfen);
}

void ShellModule::resetToInitialState()
{
    if (!m_record.kifuFileController()->confirmDiscardUnsaved()) return;
    startNewRecord();
}

void ShellModule::startNewRecord()
{
    // 動作状態は、止めた検討・通信対局・解析がそれぞれ手放す（「新規」は待機中と、通信対局の局と局の間だけ）
    if (AnalysisSession* analysis = m_analysis.analysisSession()) analysis->stop();
    m_match.commands()->abandonChannels();
    m_match.localGameUi()->abandonLocalGame();
    // 対局・棋譜解析のエンジンも止める（思考情報の表示は作り直しで消す）
    if (EngineSlots* engines = m_core.engines()) engines->destroyEngines(false);
    // 前の対局者・持ち時間・上書き保存先も残さない（対局情報の対局者名は空になり、盤には「先手」「後手」と補って出す）
    m_match.sessionReset()->resetToNewRecord(SfenUtils::hirateSfen());
}

void ShellModule::requestQuit()
{
    // 閉じる確認と終了処理は MainWindow::closeEvent が行う
    if (m_window.close()) QCoreApplication::quit();
}

#ifdef QT_DEBUG
void ShellModule::onDebugScreenshotActivated()
{
    if (m_debugScreenshot) m_debugScreenshot->captureMainWindow();
}
#endif
