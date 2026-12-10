/// @file matchmodule.cpp
/// @brief 対局サブシステムモジュールの実装

#ifdef SBQ_ENABLE_P2P
#include "p2pgamechannel.h"
#include "p2pgamecoordinator.h"
#include "p2pgameuicontroller.h"
#endif

#include "matchmodule.h"
#include "ui_mainwindow.h"

#include <QMainWindow>

#include "consecutivegameseries.h"
#include "csagamechannel.h"
#include "csagamecoordinator.h"
#include "csagameuicontroller.h"
#include "engineslots.h"
#include "gamechannels.h"
#include "localgameuicontroller.h"
#include "matchcommandcontroller.h"
#include "matchcoordinator.h"
#include "matchrecordsession.h"
#include "operationpolicy.h"
#include "sessionresetcoordinator.h"

MatchModule::MatchModule(EngineSlots* engines, GameBoard* gameBoard, ShogiClock* clock,
                         AppActivityState* activity, KifuDocument* document, LiveGameSession* liveSession)
    : QObject(nullptr)
    , m_engines(engines)
{
    MatchCoordinator::Deps md;
    md.gameBoard = gameBoard;
    md.clock = clock;
    md.activity = activity;
    md.document = document;
    md.engines = engines;
    m_coordinator = std::make_unique<MatchCoordinator>(md);

    m_consecutiveGames = std::make_unique<ConsecutiveGameSeries>();

    CsaGameCoordinator::Deps cd;
    cd.gameBoard = gameBoard;
    cd.clock = clock;
    cd.engines = engines;
    cd.activity = activity;
    m_csaGame = std::make_unique<CsaGameCoordinator>(cd);

    std::unique_ptr<GameChannel> p2pChannel;
#ifdef SBQ_ENABLE_P2P
    P2pGameCoordinator::Deps p2pDeps;
    p2pDeps.gameBoard = gameBoard;
    p2pDeps.clock = clock;
    p2pDeps.activity = activity;
    p2pDeps.engines = engines;
    m_p2pGame = std::make_unique<P2pGameCoordinator>(p2pDeps);
    p2pChannel = std::make_unique<P2pGameChannel>(m_p2pGame.get());
#endif

    m_channels = std::make_unique<GameChannels>(
        activity,
        std::make_unique<LocalGameChannel>(m_coordinator.get()),
        std::make_unique<CsaGameChannel>(m_csaGame.get()),
        std::move(p2pChannel));

    OperationPolicy::Deps hd;
    hd.activity = activity;
    hd.channels = m_channels.get();
    hd.liveSession = liveSession;
    m_operationPolicy = std::make_unique<OperationPolicy>(hd);
}

MatchModule::~MatchModule()
{
    if (m_channels) m_channels->setRecordSinkAll(nullptr);
}

void MatchModule::setupUi(const UiDeps& d)
{
    SessionResetCoordinator::Deps rd;
    rd.document = d.document;
    rd.liveSession = d.liveSession;
    rd.kifuLoader = d.kifuLoader;
    rd.evalGraph = d.evalGraph;
    rd.engineDisplay = d.engineDisplay;
    rd.pendingEditors = d.pendingEditors;
    m_sessionReset = std::make_unique<SessionResetCoordinator>(rd);

    MatchRecordSession::Deps rsd;
    rsd.reset = m_sessionReset.get();
    rsd.liveSession = d.liveSession;
    rsd.document = d.document;
    rsd.kifuFileController = d.kifuFileController;
    rsd.pendingEditors = d.pendingEditors;
    m_recordSession = std::make_unique<MatchRecordSession>(rsd);
    m_channels->setRecordSinkAll(m_recordSession.get());

    MatchCommandController::Deps mcd;
    mcd.channels = m_channels.get();
    mcd.document = d.document;
    mcd.parentWidget = d.window;
    m_commands = std::make_unique<MatchCommandController>(mcd);

    LocalGameUiController::Deps lgd;
    lgd.match = m_coordinator.get();
    lgd.recordSession = m_recordSession.get();
    lgd.consecutive = m_consecutiveGames.get();
    lgd.reset = m_sessionReset.get();
    lgd.navState = d.navState;
    lgd.liveSession = d.liveSession;
    lgd.document = d.document;
    lgd.timePresenter = d.timePresenter;
    lgd.kifuFileController = d.kifuFileController;
    lgd.shogiView = d.shogiView;
    lgd.appearance = d.appearance;
    lgd.josekiBook = d.josekiBook;
    m_localGameUi = std::make_unique<LocalGameUiController>(lgd);

    CsaGameUiController::Deps cd;
    cd.coordinator = m_csaGame.get();
    cd.appearance = d.appearance;
    cd.statusBar = d.statusBar;
    cd.parentWidget = d.window;
    cd.kifuFiles = d.kifuFileController;
    m_csaUi = std::make_unique<CsaGameUiController>(cd);

#ifdef SBQ_ENABLE_P2P
    P2pGameUiController::Deps p2pDeps;
    p2pDeps.game = m_p2pGame.get();
    p2pDeps.activity = d.activity;
    p2pDeps.parentWidget = d.window;
    p2pDeps.appearance = d.appearance;
    p2pDeps.kifuFiles = d.kifuFileController;
    m_p2pUi = std::make_unique<P2pGameUiController>(p2pDeps);
#endif
}

void MatchModule::wireInternal()
{
    MatchCoordinator* match = m_coordinator.get();
    LocalGameUiController* localUi = m_localGameUi.get();
    connect(match, &MatchCoordinator::gameEnded, localUi, &LocalGameUiController::onGameEnded);
    connect(match, &MatchCoordinator::gameOverMessage, localUi, &LocalGameUiController::showGameOverMessage);
    connect(match, &MatchCoordinator::gameEndProcessed, localUi, &LocalGameUiController::onGameEndProcessed);
    connect(match, &MatchCoordinator::gameInterrupted, localUi, &LocalGameUiController::onGameInterrupted);
    connect(m_consecutiveGames.get(), &ConsecutiveGameSeries::nextGameReady,
            localUi, &LocalGameUiController::startNextGame);

    connect(m_csaGame.get(), &CsaGameCoordinator::errorOccurred, m_csaUi.get(), &CsaGameUiController::showError);

#ifdef SBQ_ENABLE_P2P
    connect(m_p2pUi.get(), &P2pGameUiController::resignRequested, m_commands.get(), &MatchCommandController::resign);
    connect(m_p2pUi.get(), &P2pGameUiController::offerAbortRequested, m_commands.get(), &MatchCommandController::breakOff);
#endif
}

void MatchModule::wireMenuActions(Ui::MainWindow& ui)
{
    MatchCommandController* commands = m_commands.get();
    LocalGameUiController* localUi = m_localGameUi.get();
    connect(ui.actionStartGame, &QAction::triggered, localUi, &LocalGameUiController::startGameFromDialog);
    connect(ui.actionCSA, &QAction::triggered, m_csaUi.get(), &CsaGameUiController::openGameDialog);
#ifdef SBQ_ENABLE_P2P
    if (m_p2pUi) connect(ui.actionP2pGame, &QAction::triggered, m_p2pUi.get(), &P2pGameUiController::openWindow);
#endif
    connect(ui.actionResign, &QAction::triggered, commands, &MatchCommandController::resign);
    connect(ui.actionUndoMove, &QAction::triggered, localUi, &LocalGameUiController::undoTwoMoves);
    connect(ui.actionMakeImmediateMove, &QAction::triggered, commands, &MatchCommandController::makeEngineMoveNow);
    connect(ui.actionBreakOffGame, &QAction::triggered, commands, &MatchCommandController::breakOff);
    connect(ui.actionResumeGame, &QAction::triggered, localUi, &LocalGameUiController::resumeInterruptedGame);
    connect(ui.actionNyugyokuDeclaration, &QAction::triggered, commands, &MatchCommandController::declareNyugyoku);
}

void MatchModule::shutdown()
{
#ifdef SBQ_ENABLE_P2P
    if (m_p2pUi) m_p2pUi->shutdown();
#endif
    if (m_engines) m_engines->shutdown();
    if (m_operationPolicy) m_operationPolicy->disable();
}

P2pGameUiController* MatchModule::p2pUi() const
{
#ifdef SBQ_ENABLE_P2P
    return m_p2pUi.get();
#else
    return nullptr;
#endif
}
