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
#include <QMainWindow>
#include <QScreen>

#include <algorithm>

#include "analysisresultspanel.h"
#include "appsettings.h"
#include "automationserver.h"
#include "boardsquaresize.h"
#include "branchtreeview.h"
#include "candidatearrowpresenter.h"
#include "thinkingconcealpresenter.h"
#include "commenteditorpanel.h"
#include "considerationpanel.h"
#include "csalogpanel.h"
#ifdef QT_DEBUG
#include "debugscreenshotshortcut.h"
#endif
#include "dialoglauncher.h"
#include "docklayoutmanager.h"
#include "errorbus.h"
#include "evaluationchartwidget.h"
#include "gameinfopane.h"
#include "imageexportcontroller.h"
#include "josekitreewindow.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "colorschemecontroller.h"
#include "languagecontroller.h"
#include "mainwindowactions.h"
#include "matchcoordinator.h"
#include "mainwindowappearancecontroller.h"
#include "menuwindow.h"
#include "menuwindowcontroller.h"
#include "notificationpresenter.h"
#include "recordpane.h"
#include "settingsresetcontroller.h"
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

/// 起動時のウィンドウの大きさ。保存した大きさ（どの画面にも入らなければ、今の画面の大きさまで）。
/// 初めての起動では、標準の大きさの盤とドックが入る大きさにする
QSize startupWindowSize(const QSize& standard, const QSize& available)
{
    constexpr int kExtraDockHeight = 80; // 下の欄を最小より高く開く分
    if (!AppSettings::mainWindowSize.isSaved()) return (standard + QSize(0, kExtraDockHeight)).boundedTo(available);
    const QSize saved = AppSettings::mainWindowSize();
    const QList<QScreen*> screens = QGuiApplication::screens();
    const bool fitsSomeScreen = std::any_of(screens.cbegin(), screens.cend(), [&saved](const QScreen* screen) {
        const QSize size = screen->availableSize();
        return saved.width() <= size.width() && saved.height() <= size.height();
    });
    return fitsSomeScreen ? saved : saved.boundedTo(available);
}
} // namespace

ShellModule::ShellModule(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                         RecordModule& record, BoardModule& board, AnalysisModule& analysis,
                         MatchModule& match, JosekiModule& joseki)
    : QObject(nullptr)
    , m_record(record)
    , m_board(board)
{
    m_notifications = std::make_unique<NotificationPresenter>(NotificationPresenter::Deps{&window});
    m_menuWindowController = std::make_unique<MenuWindowController>(
        MenuWindowController::Deps{&window, window.menuBar()});

    createDocks(window, ui, record, analysis, joseki);
    createControllers(window, ui, core, record, board, analysis, match, joseki);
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

void ShellModule::createControllers(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                                    RecordModule& record, BoardModule& board, AnalysisModule& analysis,
                                    MatchModule& match, JosekiModule& joseki)
{
    UiStatePolicyManager::Deps ud;
    ud.ui = &ui;
    ud.policy = core.operationPolicy();
    ud.activity = &core.activity();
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
    m_colorScheme = std::make_unique<ColorSchemeController>(ColorSchemeController::Deps{
        &window, ui.actionColorSchemeSystem, ui.actionColorSchemeLight, ui.actionColorSchemeDark});

    DialogLauncher::Deps dl;
    dl.parentWidget = &window;
    dl.shogiView = board.shogiView();
    dl.pieceSoundPlayer = board.pieceSoundPlayer();
    dl.byoyomiSoundPlayer = board.byoyomiSoundPlayer();
    dl.evalChart = analysis.evalChart();
    m_dialogLauncher = std::make_unique<DialogLauncher>(dl);

    m_images = std::make_unique<ImageExportController>(
        ImageExportController::Deps{&window, board.shogiView(), analysis.evalChart()});
    m_settingsReset = std::make_unique<SettingsResetController>(&window);

    CandidateArrowPresenter::Deps ad;
    ad.view = board.shogiView();
    ad.engines = core.engines();
    ad.thinking = {analysis.thinking1(), analysis.thinking2()};
    ad.activity = &core.activity();
    ad.analysis = analysis.analysisSession();
    ad.consideration = analysis.consideration();
    ad.arrows = board.boardArrows();
    ad.josekiBook = core.josekiBook();
    ad.josekiDisplay = joseki.windowController()->displayAction();
    ad.operationPolicy = core.operationPolicy();
    m_arrows = std::make_unique<CandidateArrowPresenter>(ad);
    m_thinkingConceal = std::make_unique<ThinkingConcealPresenter>(
        ThinkingConcealPresenter::Deps{&core.activity(), m_arrows.get(),
                                       {analysis.thinkingPanel(), analysis.evalChart()}},
        ThinkingConcealPresenter::Hooks{
            [coordinator = core.coordinator()] { return coordinator->options().hideThinking; }});

    MainWindowActions::Deps actDeps;
    actDeps.window = &window;
    actDeps.matchCommands = match.commands();
    actDeps.localGameUi = match.localGameUi();
    actDeps.positionEdit = board.positionEdit();
    actDeps.kifuFileController = record.kifuFileController();
    actDeps.reset = match.sessionReset();
    actDeps.analysis = analysis.analysisSession();
    actDeps.engines = core.engines();
    m_actions = std::make_unique<MainWindowActions>(actDeps);

#ifdef QT_DEBUG
    m_debugScreenshot = std::make_unique<DebugScreenshotShortcut>(&window);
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
    MainWindowActions* actions = m_actions.get();

    // ファイル・編集（外殻系）
    connect(ui.actionNewGame, &QAction::triggered, actions, &MainWindowActions::resetToInitialState);
    connect(ui.actionSaveBoardImage, &QAction::triggered, imgs, &ImageExportController::saveBoardImage);
    connect(ui.actionSaveEvaluationGraph, &QAction::triggered, imgs, &ImageExportController::saveEvalGraphImage);
    connect(ui.actionQuit, &QAction::triggered, actions, &MainWindowActions::requestQuit);
    connect(ui.actionCopyBoardToClipboard, &QAction::triggered, imgs, &ImageExportController::copyBoardToClipboard);
    connect(ui.actionCopyEvalGraphToClipboard, &QAction::triggered, imgs, &ImageExportController::copyEvalGraphToClipboard);
    connect(ui.actionStartEditPosition, &QAction::triggered, actions, &MainWindowActions::beginPositionEditing);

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
    connect(ui.actionOpenGuide, &QAction::triggered, dialogs, &DialogLauncher::openGuide);
    connect(ui.actionShortcutList, &QAction::triggered, dialogs, &DialogLauncher::displayShortcutList);
    connect(ui.actionOpenWebsite, &QAction::triggered, dialogs, &DialogLauncher::openProjectWebsite);
    connect(ui.actionAboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);
}

void ShellModule::finalizeUi(QMainWindow& window)
{
    MainWindowAppearanceController* appearance = m_board.appearance();
    // 表の列の幅は表示するまで決まらないので、先に測っておく
    m_record.recordPane()->measureColumns();
    const QSize available = appearance->availableWindowSize();
    const QSize standard = appearance->minimumWindowSizeFor(
        qMin(appearance->preferredSquareSize(), int(BoardSquareSize::kDefault)));
    // 画面が低く、下に欄を並べると盤が標準より1割を超えて小さくなるPCでは、下の欄を右の列へ移す
    const int acceptable = qMin(appearance->preferredSquareSize(), BoardSquareSize::kDefault * 9 / 10);
    const bool compact = appearance->minimumWindowSizeFor(acceptable).height() > available.height();
    if (compact) m_dockRegistry->setArrangement(DockRegistry::Arrangement::Compact);
    m_record.recordPane()->setNarrowAllowed(compact || standard.width() > available.width());
    // 先に盤を縮められる大きさまでウィンドウの最小を下げてから、大きさを決める
    appearance->fitBoardToWindow();
    window.resize(startupWindowSize(standard, available));
    appearance->fitBoardToWindow();
    if (compact) m_dockRegistry->applyDefaultSizes();
    m_dockLayoutManager->restoreStartupLayoutIfSet();
    appearance->fitBoardToWindow();
    appearance->installAppToolTips();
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
