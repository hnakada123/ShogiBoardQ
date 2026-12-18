/// @file boardmodule.cpp
/// @brief 盤面・時計表示・外観制御・盤上操作・効果音モジュールの実装

#include "boardmodule.h"
#include "appcoreservices.h"
#include "ui_mainwindow.h"

#include <QAction>
#include <QMainWindow>
#include <functional>

#include "boardarrowactions.h"
#include "boardinteractioncontroller.h"
#include "boardmovecontroller.h"
#include "boardsynccontroller.h"
#include "byoyomisoundplayer.h"
#include "gameboard.h"
#include "kifunavigationstate.h"
#include "mainwindowappearancecontroller.h"
#include "piecesoundplayer.h"
#include "playerinfopresenter.h"
#include "positioneditsession.h"
#include "promotedialog.h"
#include "shogiclock.h"
#include "shogiview.h"
#include "timedisplaypresenter.h"

namespace {
template<class Receiver>
void bindCheck(QAction* action, bool checked, Receiver* receiver, void (Receiver::*slot)(bool))
{
    action->setIconVisibleInMenu(false);
    action->setChecked(checked);
    QObject::connect(action, &QAction::toggled, receiver, slot);
}
} // namespace

BoardModule::ShogiViewBoardGuard::ShogiViewBoardGuard(ShogiView* v)
    : view(v)
{
}

BoardModule::ShogiViewBoardGuard::~ShogiViewBoardGuard()
{
    if (view) view->setBoard(nullptr);
}

BoardModule::BoardModule(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                         BranchTreeEditController* branchEdit)
    : QObject(nullptr)
    , m_core(core)
    , m_shogiView(new ShogiView(&window))
    , m_shogiViewBoardGuard(m_shogiView)
{
    m_shogiView->setBoard(m_core.gameBoard()->board());

    m_timePresenter = std::make_unique<TimeDisplayPresenter>(m_shogiView, m_core.clock());

    MainWindowAppearanceController::Deps apd;
    apd.window = &window;
    apd.centralWidget = ui.centralwidget;
    apd.toolBar = ui.toolBar;
    apd.shogiView = m_shogiView;
    apd.timePresenter = m_timePresenter.get();
    m_appearance = std::make_unique<MainWindowAppearanceController>(apd);

    m_boardController = std::make_unique<BoardInteractionController>(
        m_shogiView, m_core.gameBoard()->board(), std::bind(&PromoteDialog::ask, &window));
    m_boardArrows = std::make_unique<BoardArrowActions>(ui.actionShowJosekiArrows);
    m_pieceSoundPlayer = std::make_unique<PieceSoundPlayer>();
    m_byoyomiSoundPlayer = std::make_unique<ByoyomiSoundPlayer>(m_core.clock());

    PositionEditSession::Deps pd;
    pd.view = m_shogiView;
    pd.board = m_boardController.get();
    pd.currentSfen = [nav = m_core.navState()]() { return nav->currentSfen(); };
    pd.activity = &m_core.activity();
    m_positionEdit = std::make_unique<PositionEditSession>(pd);

    BoardMoveController::Deps bd;
    bd.gameBoard = m_core.gameBoard();
    bd.board = m_boardController.get();
    bd.activity = &m_core.activity();
    bd.positionEdit = m_positionEdit.get();
    bd.branchEdit = branchEdit;
    bd.operationPolicy = m_core.operationPolicy();
    bd.channels = m_core.channels();
    m_boardMoves = std::make_unique<BoardMoveController>(bd);

    PlayerInfoPresenter::Deps pid;
    pid.document = m_core.document();
    pid.activity = &m_core.activity();
    pid.shogiView = m_shogiView;
    m_playerInfo = std::make_unique<PlayerInfoPresenter>(pid);

    m_boardSync = std::make_unique<BoardSyncController>(
        BoardSyncController::Deps{m_core.navState(), m_core.gameBoard()->board(), m_boardController.get()});
}

BoardModule::~BoardModule() = default;

void BoardModule::wireInternal()
{
    connect(m_shogiView, &ShogiView::clicked, m_boardController.get(), &BoardInteractionController::onLeftClick);
    connect(m_shogiView, &ShogiView::rightClicked, m_boardController.get(), &BoardInteractionController::onRightClick);
    connect(m_core.gameBoard(), &GameBoard::piecePlaced, m_pieceSoundPlayer.get(), &PieceSoundPlayer::playMoveSound);
    connect(m_core.navState(), &KifuNavigationState::changed,
            m_boardSync.get(), &BoardSyncController::syncToCurrentNode);
}

void BoardModule::wireMenuActions(Ui::MainWindow& ui)
{
    PositionEditSession* edit = m_positionEdit.get();
    connect(ui.actionEndEditPosition, &QAction::triggered, edit, &PositionEditSession::finish);
    connect(ui.actionReturnAllPiecesToStand, &QAction::triggered, edit, &PositionEditSession::returnAllPiecesToBox);
    connect(ui.actionSetHiratePosition, &QAction::triggered, edit, &PositionEditSession::setHiratePosition);
    connect(ui.actionSetTsumePosition, &QAction::triggered, edit, &PositionEditSession::setTsumePosition);
    connect(ui.actionChangeTurn, &QAction::triggered, edit, &PositionEditSession::toggleSideToMove);

    bindCheck(ui.actionLegalMoves, m_boardController->legalMovesVisible(),
              m_boardController.get(), &BoardInteractionController::setLegalMovesVisible);
    bindCheck(ui.actionPieceSound, m_pieceSoundPlayer->isEnabled(),
              m_pieceSoundPlayer.get(), &PieceSoundPlayer::setEnabled);
    bindCheck(ui.actionByoyomiSound, m_byoyomiSoundPlayer->isEnabled(),
              m_byoyomiSoundPlayer.get(), &ByoyomiSoundPlayer::setEnabled);
}

GameBoard* BoardModule::gameBoard() const { return m_core.gameBoard(); }
ShogiClock* BoardModule::clock() const { return m_core.clock(); }
ShogiView* BoardModule::shogiView() const { return m_shogiView; }
