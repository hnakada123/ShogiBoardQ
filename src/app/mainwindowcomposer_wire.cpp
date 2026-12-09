/// @file mainwindowcomposer_wire.cpp
/// @brief 部品どうしのシグナル接続（部品は全部できている）

#include "mainwindowcomposer.h"
#include "ui_mainwindow.h"
#ifdef SBQ_ENABLE_P2P
#include "p2pgamecoordinator.h"
#endif

#include "analysissession.h"
#include "branchtreeeditcontroller.h"
#include "branchtreeview.h"
#include "candidatearrowpresenter.h"
#include "commentcontroller.h"
#include "commenteditorpanel.h"
#include "consecutivegameseries.h"
#include "considerationpanel.h"
#include "considerationuicontroller.h"
#include "csagamecoordinator.h"
#include "csalogpanel.h"
#include "dialoglauncher.h"
#include "errorbus.h"
#include "docklayoutmanager.h"
#include "dockregistry.h"
#include "evaluationchartwidget.h"
#include "csagameuicontroller.h"
#include "enginedisplaypresenter.h"
#include "evaluationgraphpresenter.h"
#include "gameinfopane.h"
#include "localgameuicontroller.h"
#include "matchrecordsession.h"
#include "boardinteractioncontroller.h"
#include "boardmovecontroller.h"
#include "analysisresultspanel.h"
#include "josekiregistrationcontroller.h"
#include "josekitreewindowcontroller.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "kifudisplaypresenter.h"
#include "kifudocument.h"
#include "kifuclipboardcontroller.h"
#include "kifufilecontroller.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "kifurecordlistmodel.h"
#include "mainwindowactions.h"
#include "mainwindowappearancecontroller.h"
#include "matchcoordinator.h"
#include "menuactionswiring.h"
#include "piecesoundplayer.h"
#include "positioneditsession.h"
#include "pvboardcontroller.h"
#include "recordpane.h"
#include "gameboard.h"
#include "shogiview.h"
#include "thinkingpanel.h"
#include "notificationpresenter.h"
#include "uistatepolicymanager.h"
#include "usicommandcontroller.h"
#include "usilogpanel.h"

#include <QStatusBar>

// ---------------------------------------------------------------------------
// 棋譜（移動・分岐・コメント・読み込み）
// ---------------------------------------------------------------------------

void MainWindowComposer::connectRecord()
{
    KifuNavigationController* nav = m_c.record.kifuNavController;
    RecordPane* pane = m_c.record.recordPane;
    EvaluationChartWidget* chart = m_c.analysis.evalChart;

    // 棋譜を移る操作（棋譜欄と評価値グラフのボタン・行・分岐候補・分岐ツリー・グラフの点）
    // 局面送りのボタンは2組とも同じ QAction に結び付ける（有効・無効も QAction に従う）
    nav->bindButtons(pane->stepButtons());
    nav->bindButtons(chart->stepButtons());
    connect(m_c.shell.uiStatePolicy, &UiStatePolicyManager::navigationEnabledChanged,
            nav, &KifuNavigationController::setStepActionsEnabled);
    nav->setStepActionsEnabled(m_c.shell.uiStatePolicy->isEnabled(UiStatePolicyManager::UiElement::WidgetNavigation));
    connect(pane, &RecordPane::mainRowChanged, nav, &KifuNavigationController::selectRecordRow);
    connect(pane, &RecordPane::branchRowActivated, nav, &KifuNavigationController::selectBranchCandidateRow);
    BranchTreeView* tree = m_c.record.branchTreeView;
    connect(tree, &BranchTreeView::nodeActivated, nav, &KifuNavigationController::selectBranchTreeNode);
    connect(chart, &EvaluationChartWidget::plyClicked, nav, &KifuNavigationController::selectPly);
    // 棋譜解析の点は、解析した手順の手へ移る（分岐を足しても手順の末尾の手で探す）
    connect(chart, &EvaluationChartWidget::analysisPlyClicked, nav, &KifuNavigationController::selectPlyOnLine);
    // 移るのをやめたら、クリックした行の強調を表示中の手に戻す（選択の変更の処理を抜けてから）
    connect(nav, &KifuNavigationController::navigationRejected,
            m_c.record.kifuDisplay, &KifuDisplayPresenter::refresh, Qt::QueuedConnection);

    // 分岐の編集（分岐ツリーと分岐候補欄の右クリック）
    connect(tree, &BranchTreeView::nodeContextMenuAboutToShow,
            m_c.record.branchEdit, &BranchTreeEditController::onNodeContextMenuAboutToShow);
    connect(pane, &RecordPane::branchContextMenuRequested,
            m_c.record.branchEdit, &BranchTreeEditController::onCandidateContextMenuRequested);

    // コメント・しおり（棋譜欄の行は書いたノードの行だけ描き直す）
    connect(m_c.record.commentEditor, &CommentEditorPanel::commentUpdated,
            m_c.record.commentController, &CommentController::onCommentUpdated);
    connect(pane, &RecordPane::bookmarkEditRequested,
            m_c.record.commentController, &CommentController::onBookmarkEditRequested);
    KifuDocument* document = m_c.record.document;
    connect(document, &KifuDocument::commentChanged, m_c.record.kifuRecord, &KifuRecordListModel::refreshNode);
    connect(document, &KifuDocument::commentChanged, tree, &BranchTreeView::refreshNode);
    connect(document, &KifuDocument::bookmarkChanged, m_c.record.kifuRecord, &KifuRecordListModel::refreshNode);

    // 対局情報（対局情報欄は文書の対局情報を編集する画面）
    GameInfoPane* gameInfo = m_c.record.gameInfoPane;
    // 入力中の編集（対局情報欄のセル・コメント欄の本文）は UI 層のガードへ登録し、保存・書き出し・対局開始前に確定する
    m_pendingEditors.add(gameInfo, std::bind(&GameInfoPane::commitPendingEditor, gameInfo),
                         std::bind(&GameInfoPane::hasPendingEditor, gameInfo));
    m_pendingEditors.add(m_c.record.commentController,
                         std::bind(&CommentController::commitPendingComment, m_c.record.commentController),
                         std::bind(&CommentController::hasPendingComment, m_c.record.commentController));
    // 文書を置き換えたら、ツリーから作られない表示（評価値グラフ・エンジンの表示・解析結果）を消す。
    // 通信ログは対局を始めるときに消す（通信対局はログインとエンジンの起動の後に棋譜を作り直す）
    connect(document, &KifuDocument::replaced, m_c.analysis.evalGraph, &EvaluationGraphPresenter::clear);
    connect(document, &KifuDocument::replaced, m_c.analysis.engineDisplay, &EngineDisplayPresenter::clearAll);
    connect(document, &KifuDocument::headerReset, gameInfo, &GameInfoPane::setGameInfo);
    connect(document, &KifuDocument::headerValueSet, gameInfo, &GameInfoPane::updateGameInfoValue);
    connect(gameInfo, &GameInfoPane::gameInfoEdited, document, &KifuDocument::editHeader);

    // 読み込み・書き出し
    KifuLoader* loader = m_c.record.kifuLoader;
    connect(loader, &KifuLoader::errorOccurred,
            m_c.shell.notifications, &NotificationPresenter::displayErrorMessage);
    connect(loader, &KifuLoader::warningOccurred,
            m_c.shell.notifications, &NotificationPresenter::displayWarningMessage);
    connect(m_c.shell.dialogLauncher, &DialogLauncher::engineListChanged,
            m_c.analysis.considerationTab, &ConsiderationPanel::reloadEngines);
    connect(chart, &EvaluationChartWidget::settingsRequested,
            m_c.shell.dialogLauncher, &DialogLauncher::displayEvaluationChartSettings);
    connect(m_c.record.kifuFileController, &KifuFileController::statusMessage,
            m_ui.statusbar, &QStatusBar::showMessage);
    connect(m_c.record.kifuClipboard, &KifuClipboardController::statusMessage,
            m_ui.statusbar, &QStatusBar::showMessage);
}

// ---------------------------------------------------------------------------
// 盤（クリック・着手・局面編集・定跡手）
// ---------------------------------------------------------------------------

void MainWindowComposer::connectBoard()
{
    BoardInteractionController* board = m_c.board.boardController;
    connect(m_c.board.shogiView, &ShogiView::clicked, board, &BoardInteractionController::onLeftClick);
    connect(m_c.board.shogiView, &ShogiView::rightClicked, board, &BoardInteractionController::onRightClick);
    connect(m_c.board.gameBoard, &GameBoard::piecePlaced,
            m_c.board.pieceSoundPlayer, &PieceSoundPlayer::playMoveSound);

    // 局面編集（棋譜は編集した局面だけになる）
    PositionEditSession* edit = m_c.board.positionEdit;
    connect(edit, &PositionEditSession::editingStarted, m_c.shell.actions, &MainWindowActions::resetRecordForEditedPosition);
    connect(edit, &PositionEditSession::editingFinished, m_c.shell.actions, &MainWindowActions::resetRecordForEditedPosition);
}

// ---------------------------------------------------------------------------
// 対局（時計・評価値・終局・連続対局・通信対局）
// ---------------------------------------------------------------------------

void MainWindowComposer::connectGame()
{
    MatchCoordinator* match = m_c.match.coordinator;
    LocalGameUiController* localUi = m_c.match.localGameUi;

    connect(match, &MatchCoordinator::engineMovePlayed, m_c.analysis.evalGraph, &EvaluationGraphPresenter::plotEngineScore);
    connect(match, &MatchCoordinator::movesUndone, m_c.analysis.evalGraph, &EvaluationGraphPresenter::trimToPly);
    connect(match, &MatchCoordinator::resumeAvailabilityChanged,
            m_c.shell.uiStatePolicy, &UiStatePolicyManager::refreshResumeAvailability);

    connect(match, &MatchCoordinator::gameEnded, localUi, &LocalGameUiController::onGameEnded);
    connect(match, &MatchCoordinator::gameOverMessage, localUi, &LocalGameUiController::showGameOverMessage);
    connect(match, &MatchCoordinator::gameEndProcessed, localUi, &LocalGameUiController::onGameEndProcessed);
    connect(match, &MatchCoordinator::gameInterrupted, localUi, &LocalGameUiController::onGameInterrupted);

    connect(m_c.match.consecutiveGames, &ConsecutiveGameSeries::nextGameReady,
            localUi, &LocalGameUiController::startNextGame);
    connect(localUi, &LocalGameUiController::gameStarting,
            m_c.analysis.engineDisplay, &EngineDisplayPresenter::clearEngineLogs);

    // 通信対局（棋譜と動作状態は司令塔が受け手と動作状態に書く。開始・終局の画面は CsaGameUiController）。
    CsaGameCoordinator* csa = m_c.match.csaGame;
    connect(csa, &CsaGameCoordinator::engineMovePlayed, m_c.analysis.evalGraph, &EvaluationGraphPresenter::plotEngineScore);
    connect(csa, &CsaGameCoordinator::matchEngineStarted,
            m_c.analysis.engineDisplay, &EngineDisplayPresenter::showMatchEngine);
    connect(m_c.match.csaUi, &CsaGameUiController::gameStarting,
            m_c.analysis.engineDisplay, &EngineDisplayPresenter::clearEngineLogs);
    connect(csa, &CsaGameCoordinator::errorOccurred, m_c.match.csaUi, &CsaGameUiController::showError);
    CsaLogPanel* csaLog = m_c.analysis.csaLog;
    connect(csa, &CsaGameCoordinator::connectionStateChanged, csaLog, &CsaLogPanel::setConnected);
    connect(csa, &CsaGameCoordinator::csaCommLogAppended, csaLog, &CsaLogPanel::append);
    connect(csaLog, &CsaLogPanel::csaRawCommandRequested, csa, &CsaGameCoordinator::sendRawCommand);

#ifdef SBQ_ENABLE_P2P
    // P2P対局で自分の手を指すエンジン（通信対局と同じく、評価値・思考の表・通信ログへつなぐ）
    P2pGameCoordinator* p2p = m_c.match.p2pGame;
    connect(p2p, &P2pGameCoordinator::engineMovePlayed, m_c.analysis.evalGraph, &EvaluationGraphPresenter::plotEngineScore);
    connect(p2p, &P2pGameCoordinator::matchEngineStarted,
            m_c.analysis.engineDisplay, &EngineDisplayPresenter::showMatchEngine);
    connect(p2p, &P2pGameCoordinator::engineStarting,
            m_c.analysis.engineDisplay, &EngineDisplayPresenter::clearEngineLogs);
#endif
}

// ---------------------------------------------------------------------------
// 検討・思考・通信ログのドック・メニュー・通知
// ---------------------------------------------------------------------------

void MainWindowComposer::connectAnalysisAndUi()
{
    ConsiderationPanel* consideration = m_c.analysis.considerationTab;
    ThinkingPanel* thinking = m_c.analysis.thinkingPanel;
    AnalysisSession* analysis = m_c.analysis.analysisSession;

    // 検討タブの操作は ConsiderationUiController、表示は EngineDisplayPresenter が自分でつなぐ
    connect(analysis, &AnalysisSession::messageRequested,
            m_c.shell.notifications, &NotificationPresenter::showInformation);

    // 候補手の矢印の表示状態（検討中か・先読みの説明）を思考ドックの設定欄に出す
    connect(m_c.board.arrows, &CandidateArrowPresenter::displayStateChanged,
            thinking, &ThinkingPanel::setArrowDisplayState);
    // 盤で指した手と対局で指された手（定跡ウィンドウの「盤の手を登録」がオンなら定跡に登録する）
    connect(m_c.joseki.windowController->josekiWindow(), &JosekiWindow::treeRequested,
            m_c.joseki.treeController, &JosekiTreeWindowController::showAndRaiseDock);
    JosekiRegistrationController* registration = m_c.joseki.registration;
    connect(m_c.record.branchEdit, &BranchTreeEditController::boardMoveRecorded,
            registration, &JosekiRegistrationController::recordBoardMove);
    connect(m_c.match.recordSession, &MatchRecordSession::gameMoveRecorded,
            registration, &JosekiRegistrationController::recordBoardMove);
    // 思考の表・検討の表・棋譜解析の結果の表の右クリックに「定跡に登録」を足す
    connect(thinking, &ThinkingPanel::rowContextMenuAboutToShow,
            registration, &JosekiRegistrationController::onThinkingRowContextMenu);
    connect(consideration, &ConsiderationPanel::rowContextMenuAboutToShow,
            registration, &JosekiRegistrationController::onThinkingRowContextMenu);
    connect(m_c.analysis.analysisResults, &AnalysisResultsPanel::rowContextMenuAboutToShow,
            registration, &JosekiRegistrationController::onAnalysisRowContextMenu);

    // 読み筋のクリック（思考の表と検討の表）。読み筋ダイアログを閉じたら、その表の選択を外す
    PvBoardController* pv = m_c.analysis.pvBoardController;
    connect(thinking, &ThinkingPanel::pvRowClicked, pv, &PvBoardController::onPvRowClicked);
    connect(consideration, &ConsiderationPanel::pvRowClicked, pv, &PvBoardController::onPvRowClicked);
    connect(pv, &PvBoardController::pvDialogClosed, thinking, &ThinkingPanel::clearSelection);
    connect(pv, &PvBoardController::pvDialogClosed, consideration, &ConsiderationPanel::clearViewSelection);

    // USI コマンドの手入力
    connect(m_c.analysis.usiLog, &UsiLogPanel::usiCommandRequested,
            m_c.analysis.usiCommandController, &UsiCommandController::sendCommand);

    // ドックのドラッグ中は横幅を固定し直さず、浮動のドックを戻せるだけの余白を作る
    connect(m_c.shell.dockRegistry, &DockRegistry::dockDragStarted,
            m_c.shell.appearance, &MainWindowAppearanceController::beginDockDrag);
    connect(m_c.shell.dockRegistry, &DockRegistry::dockDragFinished,
            m_c.shell.appearance, &MainWindowAppearanceController::endDockDrag);

    // メニュー・ツールバー
    MenuActionsWiring::Deps md;
    md.ui = &m_ui;
    md.actions = m_c.shell.actions;
    md.dialogs = m_c.shell.dialogLauncher;
    md.kifuFiles = m_c.record.kifuFileController;
    md.clipboard = m_c.record.kifuClipboard;
    md.recordSession = m_c.match.recordSession;
    md.localGameUi = m_c.match.localGameUi;
    md.csaUi = m_c.match.csaUi;
    md.p2pUi = m_c.match.p2pUi;
    md.menuWindow = m_c.shell.menuWindowController;
    md.analysis = analysis;
    md.positionEdit = m_c.board.positionEdit;
    md.kifuAnalysis = m_c.analysis.kifuAnalysis;
    md.tsumeSearch = m_c.analysis.tsumeSearch;
    md.appearance = m_c.shell.appearance;
    md.images = m_c.shell.images;
    md.boardController = m_c.board.boardController;
    md.pieceSound = m_c.board.pieceSoundPlayer;
    md.byoyomiSound = m_c.board.byoyomiSoundPlayer;
    md.settingsReset = m_c.shell.settingsReset;
    md.dockLayout = m_c.shell.dockLayoutManager;
    md.docks = m_c.shell.dockRegistry;
    md.language = m_c.shell.languageController;
    MenuActionsWiring::wire(md);

    connect(&ErrorBus::instance(), &ErrorBus::messagePosted,
            m_c.shell.notifications, &NotificationPresenter::displayMessage);
}
