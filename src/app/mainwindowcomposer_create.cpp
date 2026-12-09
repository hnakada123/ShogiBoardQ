/// @file mainwindowcomposer_create.cpp
/// @brief 部品の生成。依存する部品が先にできている順に、起動時に1回だけ作る

#ifdef SBQ_ENABLE_P2P
#include "p2pgamechannel.h"
#include "p2pgamecoordinator.h"
#include "p2pgameuicontroller.h"
#endif
#include "mainwindowcomposer.h"
#include "ui_mainwindow.h"
#include <QMainWindow>

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "appsettings.h"
#include "boardinteractioncontroller.h"
#include "boardmovecontroller.h"
#include "boardsyncpresenter.h"
#include "branchtreeeditcontroller.h"
#include "branchtreeview.h"
#include "boardarrowactions.h"
#include "candidatearrowpresenter.h"
#include "commentcontroller.h"
#include "commenteditorpanel.h"
#include "consecutivegameseries.h"
#include "considerationpanel.h"
#include "considerationuicontroller.h"
#include "csagamechannel.h"
#include "csagamecoordinator.h"
#include "csagameuicontroller.h"
#include "csalogpanel.h"
#include "dialoglauncher.h"
#include "promotedialog.h"
#include "dockregistry.h"
#include "docklayoutmanager.h"
#include "enginedisplaypresenter.h"
#include "engineslots.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "gameinfopane.h"
#include "gamechannels.h"
#include "localgameuicontroller.h"
#include "matchrecordsession.h"
#include "operationpolicy.h"
#include "imageexportcontroller.h"
#include "josekibooksession.h"
#include "josekiwindow.h"
#include "josekiregistrationcontroller.h"
#include "josekitreewindow.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindowcontroller.h"
#include "kifuanalysiscontroller.h"
#include "kifuanalysissession.h"
#include "kifuanalysislistmodel.h"
#include "kifubranchlistmodel.h"
#include "kifubranchtree.h"
#include "kifudisplaypresenter.h"
#include "kifudocument.h"
#include "kifuclipboardcontroller.h"
#include "kifufilecontroller.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "kifurecordlistmodel.h"
#include "languagecontroller.h"
#include "livegamesession.h"
#include "mainwindowactions.h"
#include "mainwindowappearancecontroller.h"
#include "matchcoordinator.h"
#include "menuwindow.h"
#include "menuwindowcontroller.h"
#include "nyugyokudeclarationhandler.h"
#include "piecesoundplayer.h"
#include "byoyomisoundplayer.h"
#include "playerinfopresenter.h"
#include "positioneditsession.h"
#include "pvboardcontroller.h"
#include "recordpane.h"
#include "sessionresetcoordinator.h"
#include "settingsresetcontroller.h"
#include "sfenutils.h"
#include "shogiclock.h"
#include "shogienginethinkingmodel.h"
#include "gameboard.h"
#include "shogiview.h"
#include "thinkingpanel.h"
#include "timedisplaypresenter.h"
#include "tsumesearchcontroller.h"
#include "notificationpresenter.h"
#include "uistatepolicymanager.h"
#include "usicommandcontroller.h"
#include "enginestatusmodel.h"
#include "usilogpanel.h"
#ifdef QT_DEBUG
#include "debugscreenshotshortcut.h"
#endif

#include <QAction>
#include <QDockWidget>
#include <functional>

// ---------------------------------------------------------------------------
// 棋譜の正本とモデル・画面の骨格
// ---------------------------------------------------------------------------

void MainWindowComposer::createRecordAndModels()
{
    // 棋譜の集約ルート。KifuDocument が分岐ツリー（平手の開始局面）を子 QObject として所有する
    m_c.record.document = new KifuDocument(&m_window);
    m_c.record.branchTree = m_c.record.document->tree();
    m_c.record.navState = new KifuNavigationState(m_c.record.branchTree, &m_window);
    m_c.record.liveGameSession = new LiveGameSession(m_c.record.branchTree, m_c.record.navState,
                                                     &m_ownedCoreControllers);

    m_c.record.kifuRecord = new KifuRecordListModel(m_c.record.branchTree, &m_window);
    m_c.record.kifuBranch = new KifuBranchListModel(m_c.record.branchTree, &m_window);
    m_c.analysis.commLog1 = new EngineStatusModel(&m_window);
    m_c.analysis.commLog2 = new EngineStatusModel(&m_window);
    m_c.analysis.thinking1 = new ShogiEngineThinkingModel(&m_window);
    m_c.analysis.thinking2 = new ShogiEngineThinkingModel(&m_window);
    // 検討タブの思考情報モデル。検討・読み筋表示・矢印が同じものを使う
    m_c.analysis.consideration = new ShogiEngineThinkingModel(&m_window);
    // 棋譜解析の結果。解析を始めるたびに中身を消して使い回す
    m_c.analysis.model = new KifuAnalysisListModel(&m_window);

    m_ui.setupUi(&m_window);
    // 同じエリア内でドックを左右に分割できるようにする
    m_window.setDockNestingEnabled(true);
}

// ---------------------------------------------------------------------------
// 盤・時計・盤の操作
// ---------------------------------------------------------------------------

void MainWindowComposer::createBoard()
{
    // 盤は起動から終了まで1つ。局面は表示中の手（KifuNavigationState）に合わせて入れ替える
    m_c.board.gameBoard = new GameBoard(&m_window);
    m_c.board.gameBoard->newGame(m_c.record.branchTree->root()->sfen());
    m_c.board.shogiView = new ShogiView(&m_window);
    m_c.board.shogiView->setBoard(m_c.board.gameBoard->board());

    m_c.board.clock = new ShogiClock(&m_window);
    m_c.board.timePresenter = new TimeDisplayPresenter(m_c.board.shogiView, m_c.board.clock, &m_ownedCoreControllers);

    // セントラルウィジェットに盤を置き、ツールバーを整える
    MainWindowAppearanceController::Deps ad;
    ad.window = &m_window;
    ad.centralWidget = m_ui.centralwidget;
    ad.toolBar = m_ui.toolBar;
    ad.shogiView = m_c.board.shogiView;
    ad.timePresenter = m_c.board.timePresenter;
    m_c.shell.appearance = new MainWindowAppearanceController(ad, &m_ownedCoreControllers);

    // 成り・不成を選べる着手では、成りダイアログで対局者に選ばせる
    m_c.board.boardController = new BoardInteractionController(
        m_c.board.shogiView, m_c.board.gameBoard->board(),
        std::bind(&PromoteDialog::ask, &m_window), &m_ownedCoreControllers);
}

// ---------------------------------------------------------------------------
// 棋譜欄・ドックの中身・評価値グラフと、棋譜の表示・編集
// ---------------------------------------------------------------------------

void MainWindowComposer::createPanels()
{
    m_c.record.recordPane = new RecordPane(m_c.shell.appearance->central());
    m_c.record.recordPane->setModels(m_c.record.kifuRecord, m_c.record.kifuBranch);

    // 盤の矢印を出すかの切り替え（思考・検討・定跡ウィンドウのチェックと「表示」メニューが結ぶ）
    m_c.board.boardArrows = new BoardArrowActions(m_ui.actionShowJosekiArrows, &m_window);

    // ドックの中身（ドックへの配置は createDocks）
    m_c.analysis.thinkingPanel = new ThinkingPanel(
        {m_c.board.boardArrows->match(), m_c.board.boardArrows->ponder()}, &m_window);
    m_c.analysis.thinkingPanel->setModels(m_c.analysis.thinking1, m_c.analysis.thinking2,
                                          m_c.analysis.commLog1, m_c.analysis.commLog2);
    m_c.analysis.considerationTab = new ConsiderationPanel(m_c.board.boardArrows->consideration(), &m_window);
    m_c.analysis.considerationTab->setConsiderationThinkingModel(m_c.analysis.consideration);
    m_c.analysis.usiLog = new UsiLogPanel(&m_window);
    m_c.analysis.usiLog->setModels(m_c.analysis.commLog1, m_c.analysis.commLog2);
    m_c.analysis.csaLog = new CsaLogPanel(&m_window);
    m_c.record.commentEditor = new CommentEditorPanel(&m_window);
    m_c.record.branchTreeView = new BranchTreeView(&m_window);

    m_c.analysis.evalChart = new EvaluationChartWidget(&m_window);
    m_c.record.gameInfoPane = new GameInfoPane(&m_window);

    KifuDisplayPresenter::Deps dd;
    dd.navState = m_c.record.navState;
    dd.liveSession = m_c.record.liveGameSession;
    dd.recordModel = m_c.record.kifuRecord;
    dd.branchModel = m_c.record.kifuBranch;
    dd.recordView = m_c.record.recordPane->kifuView();
    dd.treeView = m_c.record.branchTreeView;
    m_c.record.kifuDisplay = new KifuDisplayPresenter(dd, &m_ownedCoreControllers);

    // 盤を表示中の手に合わせるプレゼンタ（所有親が管理する自己完結部品）
    BoardSyncPresenter::Deps bs;
    bs.board = m_c.board.gameBoard->board();
    bs.bic = m_c.board.boardController;
    bs.navState = m_c.record.navState;
    new BoardSyncPresenter(bs, &m_ownedCoreControllers);

    CommentController::Deps cd;
    cd.editor = m_c.record.commentEditor;
    cd.navState = m_c.record.navState;
    cd.document = m_c.record.document;
    cd.parentWidget = &m_window;
    cd.statusBar = m_ui.statusbar;
    m_c.record.commentController = new CommentController(cd, &m_ownedCoreControllers);
}

// ---------------------------------------------------------------------------
// 対局・検討・通信対局の司令塔と、盤を操作できるか・棋譜を移って・変えてよいかの判定
// ---------------------------------------------------------------------------

void MainWindowComposer::createMatchAndAnalysis()
{
    // エンジンの枠（E1・E2）は対局と検討で共有する（同時には動かない）
    m_c.match.engines = new EngineSlots(&m_window);

    MatchCoordinator::Deps md;
    md.gameBoard = m_c.board.gameBoard;
    md.clock = m_c.board.clock;
    md.activity = &m_activity;
    md.document = m_c.record.document;
    md.engines = m_c.match.engines;
    m_c.match.coordinator = new MatchCoordinator(md, &m_ownedCoordinators);

    AnalysisSession::Deps sd;
    sd.engines = m_c.match.engines;
    sd.activity = &m_activity;
    sd.navState = m_c.record.navState;
    m_c.analysis.analysisSession = new AnalysisSession(sd, &m_ownedCoordinators);
    m_c.analysis.kifuAnalysisSession = new KifuAnalysisSession(
        {m_c.match.engines, &m_activity, nullptr}, &m_ownedCoordinators);
    m_c.match.consecutiveGames = new ConsecutiveGameSeries(&m_ownedCoordinators);

    CsaGameCoordinator::Deps cd;
    cd.gameBoard = m_c.board.gameBoard;
    cd.clock = m_c.board.clock;
    cd.engines = m_c.match.engines;
    cd.activity = &m_activity;
    m_c.match.csaGame = new CsaGameCoordinator(cd, &m_ownedCoordinators);

    std::unique_ptr<GameChannel> p2pChannel;
#ifdef SBQ_ENABLE_P2P
    // P2P対局の司令塔（通信プロセス・プレイヤー鍵は、利用者が「P2P対局」を開いたときに P2pGameUiController が作る）
    P2pGameCoordinator::Deps p2pGameDeps;
    p2pGameDeps.gameBoard = m_c.board.gameBoard;
    p2pGameDeps.clock = m_c.board.clock;
    p2pGameDeps.activity = &m_activity;
    p2pGameDeps.engines = m_c.match.engines;
    m_c.match.p2pGame = new P2pGameCoordinator(p2pGameDeps, &m_ownedCoordinators);
    p2pChannel = std::make_unique<P2pGameChannel>(m_c.match.p2pGame);
#endif
    m_c.match.channels = std::make_unique<GameChannels>(
        &m_activity,
        std::make_unique<LocalGameChannel>(m_c.match.coordinator),
        std::make_unique<CsaGameChannel>(m_c.match.csaGame),
        std::move(p2pChannel));

    // 盤の手の行き先と、棋譜を移って・変えてよいか（棋譜を移る・変える入口はすべてこれを通す）
    OperationPolicy::Deps hd;
    hd.activity = &m_activity;
    hd.channels = m_c.match.channels.get();
    hd.liveSession = m_c.record.liveGameSession;
    m_c.match.operationPolicy = std::make_unique<OperationPolicy>(hd);

    // 利用者の操作で棋譜を移る前の確認をコンストラクタ注入（破棄順契約のため所有親は m_ownedCoreControllers）
    KifuNavigationController::Guards navGuards;
    navGuards.canBrowse = std::bind(&OperationPolicy::canBrowseRecord, m_c.match.operationPolicy.get());
    navGuards.leaveGuards.append(std::bind(&CommentController::confirmLeaveEditingMove, m_c.record.commentController));
    m_c.record.kifuNavController = new KifuNavigationController(
        m_c.record.navState, std::move(navGuards), &m_ownedCoreControllers);

    // 分岐の編集・盤の手の記録・定跡の展開（棋譜を変えてよいかは OperationPolicy::canEditRecord）
    BranchTreeEditController::Deps ed;
    ed.tree = m_c.record.branchTree;
    ed.navState = m_c.record.navState;
    ed.navController = m_c.record.kifuNavController;
    ed.policy = m_c.match.operationPolicy.get();
    ed.parentWidget = &m_window;
    m_c.record.branchEdit = new BranchTreeEditController(ed, &m_ownedCoordinators);

    PositionEditSession::Deps pd;
    pd.view = m_c.board.shogiView;
    pd.board = m_c.board.boardController;
    pd.currentSfen = [nav = m_c.record.navState]() { return nav->currentSfen(); };
    pd.activity = &m_activity;
    m_c.board.positionEdit = new PositionEditSession(pd, &m_ownedCoordinators);

    // 盤で指した手の行き先（動作状態ごとに、受け付けるか・どう処理するかを決める）
    BoardMoveController::Deps bd;
    bd.gameBoard = m_c.board.gameBoard;
    bd.board = m_c.board.boardController;
    bd.activity = &m_activity;
    bd.positionEdit = m_c.board.positionEdit;
    bd.branchEdit = m_c.record.branchEdit;
    bd.operationPolicy = m_c.match.operationPolicy.get();
    bd.channels = m_c.match.channels.get();
    m_c.board.boardMoves = new BoardMoveController(bd, &m_ownedCoordinators);
}

// ---------------------------------------------------------------------------
// 表示（評価値グラフ・矢印・対局者情報）とドック
// ---------------------------------------------------------------------------

void MainWindowComposer::createPresentersAndDocks()
{
    m_c.analysis.evalGraph = new EvaluationGraphPresenter(
        {m_c.analysis.evalChart, m_c.record.navState, m_c.record.liveGameSession}, &m_ownedPresenters);

    // エンジンの表示（思考・検討・通信ログ・2つ目のエンジン欄・評価値グラフの系列名）
    EngineDisplayPresenter::Deps ed;
    ed.engines = m_c.match.engines;
    ed.analysis = m_c.analysis.analysisSession;
    ed.activity = &m_activity;
    ed.document = m_c.record.document;
    ed.commLog1 = m_c.analysis.commLog1;
    ed.commLog2 = m_c.analysis.commLog2;
    ed.thinking1 = m_c.analysis.thinking1;
    ed.thinking2 = m_c.analysis.thinking2;
    ed.consideration = m_c.analysis.consideration;
    ed.analysisModel = m_c.analysis.model;
    ed.thinkingPanel = m_c.analysis.thinkingPanel;
    ed.considerationTab = m_c.analysis.considerationTab;
    ed.evalGraph = m_c.analysis.evalGraph;
    ed.usiLog = m_c.analysis.usiLog;
    ed.csaLog = m_c.analysis.csaLog;
    m_c.analysis.engineDisplay = new EngineDisplayPresenter(ed, &m_ownedPresenters);

    // 開いている定跡（定跡ウィンドウが表示・編集し、盤の矢印と対局でも使う）。前回の履歴を戻し、
    // 自動読込なら前回のファイルは定跡ウィンドウを初めて表示したときに読み込む
    m_c.joseki.book = new JosekiBookSession(&m_window);
    m_c.joseki.book->restoreSaved();

    // 定跡ウィンドウ。定跡手を指せるかは盤のクリックと同じ判定を使う
    JosekiWindowController::Deps jd;
    jd.parentWidget = &m_window;
    jd.book = m_c.joseki.book;
    jd.boardArrows = m_c.board.boardArrows->joseki();
    jd.navState = m_c.record.navState;
    jd.operationPolicy = m_c.match.operationPolicy.get();
    jd.activity = &m_activity;
    jd.boardMoves = m_c.board.boardMoves;
    jd.branchEdit = m_c.record.branchEdit;
    jd.navController = m_c.record.kifuNavController;
    m_c.joseki.windowController = new JosekiWindowController(jd, &m_ownedPresenters);

    // 定跡ツリードック（JosekiBookSession を共有し、前面表示中のみ非同期構築）
    JosekiTreeWindowController::Deps jtd;
    jtd.parentWidget = &m_window;
    jtd.book = m_c.joseki.book;
    jtd.josekiDisplay = m_c.joseki.windowController->displayAction();
    jtd.navState = m_c.record.navState;
    jtd.operationPolicy = m_c.match.operationPolicy.get();
    jtd.activity = &m_activity;
    jtd.boardMoves = m_c.board.boardMoves;
    jtd.branchEdit = m_c.record.branchEdit;
    jtd.navController = m_c.record.kifuNavController;
    m_c.joseki.treeController = new JosekiTreeWindowController(jtd, &m_ownedPresenters);

    CandidateArrowPresenter::Deps ad;
    ad.view = m_c.board.shogiView;
    ad.engines = m_c.match.engines;
    ad.thinking = {m_c.analysis.thinking1, m_c.analysis.thinking2};
    ad.activity = &m_activity;
    ad.analysis = m_c.analysis.analysisSession;
    ad.consideration = m_c.analysis.consideration;
    ad.arrows = m_c.board.boardArrows;
    ad.josekiBook = m_c.joseki.book;
    ad.josekiDisplay = m_c.joseki.windowController->displayAction();
    ad.operationPolicy = m_c.match.operationPolicy.get();
    m_c.board.arrows = new CandidateArrowPresenter(ad, &m_ownedPresenters);

    // 盤の対局者名プレゼンタ（所有親が管理する自己完結部品）
    PlayerInfoPresenter::Deps pd;
    pd.document = m_c.record.document;
    pd.activity = &m_activity;
    pd.shogiView = m_c.board.shogiView;
    new PlayerInfoPresenter(pd, &m_ownedPresenters);

    m_c.shell.menuWindowController = new MenuWindowController({&m_window, m_window.menuBar()}, &m_ownedPresenters);

    // 思考の表・棋譜解析の結果と盤で指した手から定跡に登録する（定跡を変えられるときだけ）
    JosekiRegistrationController::Deps rd;
    rd.book = m_c.joseki.book;
    rd.recordBoardMoves = m_c.joseki.windowController->recordBoardMovesAction();
    rd.analysisModel = m_c.analysis.model;
    rd.parentWidget = &m_window;
    rd.statusBar = m_ui.statusbar;
    m_c.joseki.registration = new JosekiRegistrationController(rd, &m_ownedPresenters);

    m_c.analysis.analysisResults = new AnalysisResultsPanel(&m_window);

    createDocks();
}

void MainWindowComposer::createDocks()
{
    using Id = DockRegistry::DockId;
    // ドックの名前・規定の配置・保存は DockRegistry の表で決まる。ここでは中身の部品を渡すだけ
    DockRegistry::Contents contents{};
    const auto put = [&contents](Id id, QWidget* content) { contents.at(static_cast<std::size_t>(id)) = content; };
    put(Id::Record, m_c.record.recordPane);
    put(Id::GameInfo, m_c.record.gameInfoPane);
    put(Id::Thinking, m_c.analysis.thinkingPanel);
    put(Id::Consideration, m_c.analysis.considerationTab);
    put(Id::UsiLog, m_c.analysis.usiLog);
    put(Id::CsaLog, m_c.analysis.csaLog);
    put(Id::Comment, m_c.record.commentEditor);
    put(Id::BranchTree, m_c.record.branchTreeView);
    put(Id::EvalChart, m_c.analysis.evalChart);
    put(Id::Menu, m_c.shell.menuWindowController->menuWindow());
    put(Id::Joseki, m_c.joseki.windowController->josekiWindow());
    put(Id::JosekiTree, m_c.joseki.treeController->treeWindow());
    put(Id::AnalysisResults, m_c.analysis.analysisResults);
    m_c.shell.dockRegistry = new DockRegistry(&m_window, m_ui.Display, &m_ownedPresenters);
    DockRegistry* docks = m_c.shell.dockRegistry;
    docks->createAll(contents);
    // メニューウィンドウの分類に、ドックの表示の切り替えも入れる。ツールバーの「メニュー」はドックの表示を切り替える
    m_c.shell.menuWindowController->collectCategoriesFromMenuBar();
    m_c.shell.menuWindowController->attachDock(docks->dock(Id::Menu));

    // 定跡ウィンドウはドックが前面に出ている間だけ更新する（閉じるときは未保存の変更を確かめる）
    m_c.joseki.windowController->attachDock(docks->dock(Id::Joseki));
    m_c.joseki.treeController->attachDock(docks->dock(Id::JosekiTree));

    // 保存した固定の状態にし、保存済みレイアウトメニューもコンストラクタで初期化する
    m_c.shell.dockLayoutManager = new DockLayoutManager(&m_window, docks, m_ui.menuSavedLayouts, &m_ownedPresenters);
}

// ---------------------------------------------------------------------------
// 共通基盤・棋譜のファイル・対局のセッション
// ---------------------------------------------------------------------------

void MainWindowComposer::createSessions()
{
    // UI 状態ポリシー。能力の算出は OperationPolicy / AppCapabilities へ一元委譲する
    UiStatePolicyManager::Deps ud;
    ud.ui = &m_ui;
    ud.recordPane = m_c.record.recordPane;
    ud.evalChart = m_c.analysis.evalChart;
    ud.branchTree = m_c.record.branchTreeView;
    ud.consideration = m_c.analysis.considerationTab;
    ud.joseki = m_c.joseki.windowController->josekiWindow();
    ud.policy = m_c.match.operationPolicy.get();
    ud.activity = &m_activity;
    m_c.shell.uiStatePolicy = new UiStatePolicyManager(ud, &m_ownedUiControllers);
    m_c.shell.notifications = new NotificationPresenter({&m_window}, &m_ownedCoreControllers);
    m_c.board.pieceSoundPlayer = new PieceSoundPlayer(&m_ownedCoreControllers);
    m_c.board.byoyomiSoundPlayer = new ByoyomiSoundPlayer(m_c.board.clock, &m_ownedCoreControllers);

    // 棋譜の読み込み・保存
    m_c.record.kifuLoader = new KifuLoader(m_c.record.document, &m_ownedCoreControllers);

    SessionResetCoordinator::Deps rd;
    rd.document = m_c.record.document;
    rd.liveSession = m_c.record.liveGameSession;
    rd.kifuLoader = m_c.record.kifuLoader;
    rd.evalGraph = m_c.analysis.evalGraph;
    rd.engineDisplay = m_c.analysis.engineDisplay;
    rd.pendingEditors = &m_pendingEditors;
    m_c.match.sessionReset = std::make_unique<SessionResetCoordinator>(rd);

    KifuFileController::Deps fd;
    fd.parentWidget = &m_window;
    fd.document = m_c.record.document;
    fd.loader = m_c.record.kifuLoader;
    fd.activity = &m_activity;
    fd.operationPolicy = m_c.match.operationPolicy.get();
    fd.pendingEditors = &m_pendingEditors;
    m_c.record.kifuFileController = new KifuFileController(fd, &m_ownedUiControllers);
    m_c.record.kifuClipboard = new KifuClipboardController(
        {m_c.record.document, m_c.board.gameBoard->board(), m_c.record.navState, &m_pendingEditors},
        &m_ownedUiControllers);

    // 全対局共用の棋譜の受け手・共通操作と、ローカル対局の画面操作コントローラ
    auto* nyugyokuHandler = new NyugyokuDeclarationHandler(&m_window, m_c.record.document, &m_ownedUiControllers);
    MatchRecordSession::Deps rsd;
    rsd.channels = m_c.match.channels.get();
    rsd.reset = m_c.match.sessionReset.get();
    rsd.liveSession = m_c.record.liveGameSession;
    rsd.document = m_c.record.document;
    rsd.kifuFileController = m_c.record.kifuFileController;
    rsd.parentWidget = &m_window;
    rsd.nyugyoku = nyugyokuHandler;
    rsd.pendingEditors = &m_pendingEditors;
    m_c.match.recordSession = new MatchRecordSession(rsd, &m_ownedUiControllers);
    m_c.match.channels->setRecordSinkAll(m_c.match.recordSession);

    LocalGameUiController::Deps lgd;
    lgd.match = m_c.match.coordinator;
    lgd.recordSession = m_c.match.recordSession;
    lgd.consecutive = m_c.match.consecutiveGames;
    lgd.reset = m_c.match.sessionReset.get();
    lgd.navState = m_c.record.navState;
    lgd.liveSession = m_c.record.liveGameSession;
    lgd.document = m_c.record.document;
    lgd.timePresenter = m_c.board.timePresenter;
    lgd.kifuFileController = m_c.record.kifuFileController;
    lgd.shogiView = m_c.board.shogiView;
    lgd.appearance = m_c.shell.appearance;
    lgd.josekiBook = m_c.joseki.book;
    m_c.match.localGameUi = new LocalGameUiController(lgd, &m_ownedUiControllers);

    CsaGameUiController::Deps cd;
    cd.coordinator = m_c.match.csaGame;
    cd.appearance = m_c.shell.appearance;
    cd.statusBar = m_ui.statusbar;
    cd.parentWidget = &m_window;
    cd.kifuFiles = m_c.record.kifuFileController;
    m_c.match.csaUi = new CsaGameUiController(cd, &m_ownedUiControllers);
#ifdef SBQ_ENABLE_P2P
    P2pGameUiController::Deps p2pDeps;
    p2pDeps.game = m_c.match.p2pGame;
    p2pDeps.activity = &m_activity;
    p2pDeps.parentWidget = &m_window;
    p2pDeps.appearance = m_c.shell.appearance;
    p2pDeps.resignAction = m_ui.actionResign;
    p2pDeps.breakOffAction = m_ui.actionBreakOffGame;
    p2pDeps.kifuFiles = m_c.record.kifuFileController;
    m_c.match.p2pUi = new P2pGameUiController(p2pDeps, &m_ownedUiControllers);
#endif
}

// ---------------------------------------------------------------------------
// 利用者の操作（メニュー・検討・読み筋・ダイアログ）
// ---------------------------------------------------------------------------

void MainWindowComposer::createControllers()
{
    LanguageController::Deps ld;
    ld.parentWidget = &m_window;
    ld.systemLanguage = m_ui.actionLanguageSystem;
    ld.japanese = m_ui.actionLanguageJapanese;
    ld.english = m_ui.actionLanguageEnglish;
    ld.chineseSimplified = m_ui.actionLanguageChineseSimplified;
    ld.chineseTraditional = m_ui.actionLanguageChineseTraditional;
    ld.notationAuto = m_ui.actionNotationAuto;
    ld.notationJapanese = m_ui.actionNotationJapanese;
    ld.notationWestern = m_ui.actionNotationWestern;
    m_c.shell.languageController = new LanguageController(ld, &m_ownedUiControllers);

    PvBoardController::Deps pv;
    pv.parentWidget = &m_window;
    pv.navState = m_c.record.navState;
    pv.document = m_c.record.document;
    pv.activity = &m_activity;
    pv.shogiView = m_c.board.shogiView;
    m_c.analysis.pvBoardController = new PvBoardController(pv, &m_ownedUiControllers);
    m_c.analysis.usiCommandController = new UsiCommandController(
        {m_c.match.engines, m_c.analysis.usiLog}, &m_ownedUiControllers);

    // 検討タブ操作コントローラ（所有親が管理する自己完結部品）
    ConsiderationUiController::Deps cw;
    cw.parentWidget = &m_window;
    cw.considerationPanel = m_c.analysis.considerationTab;
    cw.session = m_c.analysis.analysisSession;
    cw.navState = m_c.record.navState;
    new ConsiderationUiController(cw, &m_ownedUiControllers);

    // 棋譜解析・詰み探索（メニューから始める）
    KifuAnalysisController::Deps kd;
    kd.parentWidget = &m_window;
    kd.session = m_c.analysis.kifuAnalysisSession;
    kd.analysisModel = m_c.analysis.model;
    kd.resultsPanel = m_c.analysis.analysisResults;
    kd.resultsDock = m_c.shell.dockRegistry->dock(DockRegistry::DockId::AnalysisResults);
    kd.navState = m_c.record.navState;
    kd.pvBoards = m_c.analysis.pvBoardController;
    kd.navController = m_c.record.kifuNavController;
    kd.evalGraph = m_c.analysis.evalGraph;
    m_c.analysis.kifuAnalysis = new KifuAnalysisController(kd, &m_ownedUiControllers);
    m_c.analysis.tsumeSearch = new TsumeSearchController(
        {&m_window, m_c.record.navState, m_c.analysis.analysisSession}, &m_ownedUiControllers);

    // 複数の部品にまたがる利用者の操作（局面編集の開始・新規・終了）
    MainWindowActions::Deps ad;
    ad.window = &m_window;
    ad.recordSession = m_c.match.recordSession;
    ad.localGameUi = m_c.match.localGameUi;
    ad.positionEdit = m_c.board.positionEdit;
    ad.kifuFileController = m_c.record.kifuFileController;
    ad.reset = m_c.match.sessionReset.get();
    ad.analysis = m_c.analysis.analysisSession;
    ad.engines = m_c.match.engines;
    m_c.shell.actions = new MainWindowActions(ad, &m_ownedUiControllers);

    // メニューから開くダイアログ
    DialogLauncher::Deps dl;
    dl.parentWidget = &m_window;
    dl.shogiView = m_c.board.shogiView;
    dl.pieceSoundPlayer = m_c.board.pieceSoundPlayer;
    dl.byoyomiSoundPlayer = m_c.board.byoyomiSoundPlayer;
    dl.evalChart = m_c.analysis.evalChart;
    m_c.shell.dialogLauncher = new DialogLauncher(dl, &m_ownedUiControllers);

    m_c.shell.images = new ImageExportController(
        {&m_window, m_c.board.shogiView, m_c.analysis.evalChart}, &m_ownedUiControllers);
    m_c.shell.settingsReset = new SettingsResetController(&m_window);
#ifdef QT_DEBUG
    // デバッグ用スクリーンショット（F12 でキャッシュのフォルダの screenshots/ に PNG 保存）
    new DebugScreenshotShortcut(&m_window, &m_ownedUiControllers);
#endif
}
