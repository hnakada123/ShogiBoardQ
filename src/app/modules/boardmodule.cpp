/// @file boardmodule.cpp
/// @brief 盤面・時計・操作・矢印・効果音モジュールの実装

#include "boardmodule.h"
#include "ui_mainwindow.h"

#include <QAction>
#include <QMainWindow>
#include <functional>

#include "boardarrowactions.h"
#include "boardcoordinates.h"
#include "boardinteractioncontroller.h"
#include "boardmovecontroller.h"
#include "byoyomisoundplayer.h"
#include "candidatearrowpresenter.h"
#include "gameboard.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "piecesoundplayer.h"
#include "playerinfopresenter.h"
#include "positioneditsession.h"
#include "promotedialog.h"
#include "shogiboard.h"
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

BoardModule::BoardModule(QMainWindow& window, QAction* josekiArrowsAction,
                         KifuNavigationState* navState, const QString& initialSfen)
    : QObject(nullptr)
    , m_navState(navState)
{
    m_gameBoard = std::make_unique<GameBoard>();
    m_gameBoard->newGame(initialSfen);
    m_shogiView = new ShogiView(&window);
    m_shogiView->setBoard(m_gameBoard->board());

    m_clock = std::make_unique<ShogiClock>();
    m_timePresenter = std::make_unique<TimeDisplayPresenter>(m_shogiView, m_clock.get());
    m_boardController = std::make_unique<BoardInteractionController>(
        m_shogiView, m_gameBoard->board(), std::bind(&PromoteDialog::ask, &window));
    m_boardArrows = std::make_unique<BoardArrowActions>(josekiArrowsAction);
    m_pieceSoundPlayer = std::make_unique<PieceSoundPlayer>();
    m_byoyomiSoundPlayer = std::make_unique<ByoyomiSoundPlayer>(m_clock.get());

    Q_ASSERT(m_navState);
    connect(m_navState, &KifuNavigationState::changed, this, &BoardModule::syncToCurrentNode);
}

BoardModule::~BoardModule()
{
    disconnect(m_navState, nullptr, this, nullptr);
    m_arrows.reset();
    m_playerInfo.reset();
    m_boardMoves.reset();
    m_positionEdit.reset();
    m_boardController.reset();
    m_timePresenter.reset();
    if (m_shogiView) m_shogiView->setBoard(nullptr);
}

void BoardModule::setupMoves(AppActivityState* activity, OperationPolicy* policy,
                             GameChannels* channels, BranchTreeEditController* branchEdit)
{
    PositionEditSession::Deps pd;
    pd.view = m_shogiView;
    pd.board = m_boardController.get();
    pd.currentSfen = [nav = m_navState]() { return nav->currentSfen(); };
    pd.activity = activity;
    m_positionEdit = std::make_unique<PositionEditSession>(pd);

    BoardMoveController::Deps bd;
    bd.gameBoard = m_gameBoard.get();
    bd.board = m_boardController.get();
    bd.activity = activity;
    bd.positionEdit = m_positionEdit.get();
    bd.branchEdit = branchEdit;
    bd.operationPolicy = policy;
    bd.channels = channels;
    m_boardMoves = std::make_unique<BoardMoveController>(bd);
}

void BoardModule::setupPresenters(const KifuDocument* document, AppActivityState* activity,
                                  EngineSlots* engines, AnalysisSession* analysis,
                                  const std::array<const ShogiEngineThinkingModel*, 2>& thinking,
                                  ShogiEngineThinkingModel* consideration,
                                  JosekiBookSession* josekiBook, QAction* josekiDisplay,
                                  OperationPolicy* policy)
{
    PlayerInfoPresenter::Deps pd;
    pd.document = document;
    pd.activity = activity;
    pd.shogiView = m_shogiView;
    m_playerInfo = std::make_unique<PlayerInfoPresenter>(pd);

    CandidateArrowPresenter::Deps ad;
    ad.view = m_shogiView;
    ad.engines = engines;
    ad.thinking = thinking;
    ad.activity = activity;
    ad.analysis = analysis;
    ad.consideration = consideration;
    ad.arrows = m_boardArrows.get();
    ad.josekiBook = josekiBook;
    ad.josekiDisplay = josekiDisplay;
    ad.operationPolicy = policy;
    m_arrows = std::make_unique<CandidateArrowPresenter>(ad);
}

void BoardModule::wireInternal()
{
    connect(m_shogiView, &ShogiView::clicked, m_boardController.get(), &BoardInteractionController::onLeftClick);
    connect(m_shogiView, &ShogiView::rightClicked, m_boardController.get(), &BoardInteractionController::onRightClick);
    connect(m_gameBoard.get(), &GameBoard::piecePlaced, m_pieceSoundPlayer.get(), &PieceSoundPlayer::playMoveSound);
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

void BoardModule::syncToCurrentNode()
{
    const KifuBranchNode* node = m_navState->currentNode();
    ShogiBoard* board = m_gameBoard->board();
    if (!node) return;

    const QString sfen = node->sfen();
    if (!sfen.isEmpty() && board->toSfen() != sfen) board->setSfen(sfen);

    m_boardController->cancelPendingClick();
    if (node->isActualMove()) {
        const ShogiMove move = node->move();
        m_boardController->showMoveHighlights(BoardCoordinates::fromLocation(move.move, move.mover()),
                                              BoardCoordinates::toLocation(move.move));
    } else {
        m_boardController->clearAllHighlights();
    }
}

ShogiView* BoardModule::shogiView() const { return m_shogiView; }
