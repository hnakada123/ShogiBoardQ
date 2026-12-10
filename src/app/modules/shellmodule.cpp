/// @file shellmodule.cpp
/// @brief ウィンドウ外殻・ドック・メニュー・状態ポリシー・通知モジュールの実装

#include "shellmodule.h"
#include "ui_mainwindow.h"

#include <QApplication>
#include <QMainWindow>

#include "appsettings.h"
#include "automationserver.h"
#include "dialoglauncher.h"
#include "docklayoutmanager.h"
#include "errorbus.h"
#include "imageexportcontroller.h"
#include "languagecontroller.h"
#include "mainwindowactions.h"
#include "mainwindowappearancecontroller.h"
#include "menuwindowcontroller.h"
#include "notificationpresenter.h"
#include "settingsresetcontroller.h"
#include "uistatepolicymanager.h"
#ifdef QT_DEBUG
#include "debugscreenshotshortcut.h"
#endif

namespace {
template<class Receiver>
void bindCheck(QAction* action, bool checked, Receiver* receiver, void (Receiver::*slot)(bool))
{
    action->setIconVisibleInMenu(false);
    action->setChecked(checked);
    QObject::connect(action, &QAction::toggled, receiver, slot);
}
} // namespace

ShellModule::ShellModule(QMainWindow& window, Ui::MainWindow& ui,
                         ShogiView* shogiView, TimeDisplayPresenter* timePresenter)
    : QObject(nullptr)
{
    MainWindowAppearanceController::Deps ad;
    ad.window = &window;
    ad.centralWidget = ui.centralwidget;
    ad.toolBar = ui.toolBar;
    ad.shogiView = shogiView;
    ad.timePresenter = timePresenter;
    m_appearance = std::make_unique<MainWindowAppearanceController>(ad);

    m_notifications = std::make_unique<NotificationPresenter>(NotificationPresenter::Deps{&window});
    m_menuWindowController = std::make_unique<MenuWindowController>(
        MenuWindowController::Deps{&window, window.menuBar()});
}

ShellModule::~ShellModule() = default;

void ShellModule::setupDocks(QMainWindow& window, Ui::MainWindow& ui, const DockRegistry::Contents& contents)
{
    m_dockRegistry = std::make_unique<DockRegistry>(&window, ui.Display);
    m_dockRegistry->createAll(contents);
    m_menuWindowController->collectCategoriesFromMenuBar();
    m_menuWindowController->attachDock(m_dockRegistry->dock(DockRegistry::DockId::Menu));
    m_dockLayoutManager = std::make_unique<DockLayoutManager>(&window, m_dockRegistry.get(), ui.menuSavedLayouts);
}

void ShellModule::setupControllers(const ControllerDeps& d)
{
    UiStatePolicyManager::Deps ud;
    ud.ui = d.ui;
    ud.recordPane = d.recordPane;
    ud.evalChart = d.evalChart;
    ud.branchTree = d.branchTree;
    ud.consideration = d.considerationTab;
    ud.joseki = d.josekiWindow;
    ud.policy = d.operationPolicy;
    ud.activity = d.activity;
    m_uiStatePolicy = std::make_unique<UiStatePolicyManager>(ud);

    LanguageController::Deps ld;
    ld.parentWidget = d.window;
    ld.systemLanguage = d.ui->actionLanguageSystem;
    ld.japanese = d.ui->actionLanguageJapanese;
    ld.english = d.ui->actionLanguageEnglish;
    ld.chineseSimplified = d.ui->actionLanguageChineseSimplified;
    ld.chineseTraditional = d.ui->actionLanguageChineseTraditional;
    ld.notationAuto = d.ui->actionNotationAuto;
    ld.notationJapanese = d.ui->actionNotationJapanese;
    ld.notationWestern = d.ui->actionNotationWestern;
    m_languageController = std::make_unique<LanguageController>(ld);

    MainWindowActions::Deps ad;
    ad.window = d.window;
    ad.matchCommands = d.matchCommands;
    ad.localGameUi = d.localGameUi;
    ad.positionEdit = d.positionEdit;
    ad.kifuFileController = d.kifuFileController;
    ad.reset = d.sessionReset;
    ad.analysis = d.analysisSession;
    ad.engines = d.engines;
    m_actions = std::make_unique<MainWindowActions>(ad);

    DialogLauncher::Deps dl;
    dl.parentWidget = d.window;
    dl.shogiView = d.shogiView;
    dl.pieceSoundPlayer = d.pieceSoundPlayer;
    dl.byoyomiSoundPlayer = d.byoyomiSoundPlayer;
    dl.evalChart = d.evalChart;
    m_dialogLauncher = std::make_unique<DialogLauncher>(dl);

    m_images = std::make_unique<ImageExportController>(
        ImageExportController::Deps{d.window, d.shogiView, d.evalChart});
    m_settingsReset = std::make_unique<SettingsResetController>(d.window);
#ifdef QT_DEBUG
    m_debugScreenshot = std::make_unique<DebugScreenshotShortcut>(d.window);
#endif
}

void ShellModule::wireInternal()
{
    connect(&ErrorBus::instance(), &ErrorBus::messagePosted,
            m_notifications.get(), &NotificationPresenter::displayMessage);
}

void ShellModule::wireMenuActions(Ui::MainWindow& ui)
{
    MainWindowActions* acts = m_actions.get();
    DialogLauncher* dialogs = m_dialogLauncher.get();
    ImageExportController* imgs = m_images.get();
    MainWindowAppearanceController* app = m_appearance.get();

    // ファイル・編集（外殻系）
    connect(ui.actionNewGame, &QAction::triggered, acts, &MainWindowActions::resetToInitialState);
    connect(ui.actionSaveBoardImage, &QAction::triggered, imgs, &ImageExportController::saveBoardImage);
    connect(ui.actionSaveEvaluationGraph, &QAction::triggered, imgs, &ImageExportController::saveEvalGraphImage);
    connect(ui.actionQuit, &QAction::triggered, acts, &MainWindowActions::requestQuit);
    connect(ui.actionCopyBoardToClipboard, &QAction::triggered, imgs, &ImageExportController::copyBoardToClipboard);
    connect(ui.actionCopyEvalGraphToClipboard, &QAction::triggered, imgs, &ImageExportController::copyEvalGraphToClipboard);
    connect(ui.actionStartEditPosition, &QAction::triggered, acts, &MainWindowActions::beginPositionEditing);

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
    bindCheck(ui.actionLockDocks, m_dockLayoutManager->docksLocked(),
              m_dockLayoutManager.get(), &DockLayoutManager::setDocksLocked);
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
    m_appearance->installAppToolTips();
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
