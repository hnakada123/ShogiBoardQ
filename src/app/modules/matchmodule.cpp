/// @file matchmodule.cpp
/// @brief 対局 UI サブシステムモジュールの実装

#ifdef SBQ_ENABLE_P2P
#include "p2pgamecoordinator.h"
#include "p2pgameuicontroller.h"
#endif

#include "matchmodule.h"
#include "analysismodule.h"
#include "appcoreservices.h"
#include "boardmodule.h"
#include "coachcontroller.h"
#include "analysisresultspanel.h"
#include "considerationpanel.h"
#include "recordmodule.h"
#include "ui_mainwindow.h"

#include <QMainWindow>

#include "consecutivegameseries.h"
#include "csagamecoordinator.h"
#include "csagameuicontroller.h"
#include "engineslots.h"
#include "gameresultpanel.h"
#include "gameresultpresenter.h"
#include "gamechannels.h"
#include "localgameuicontroller.h"
#include "matchcommandcontroller.h"
#include "matchcoordinator.h"
#include "kifufilecontroller.h"
#include "matchrecordsession.h"
#include "recordpane.h"
#include "operationpolicy.h"
#include "sessionresetcoordinator.h"

MatchModule::MatchModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                         RecordModule& record, BoardModule& board, AnalysisModule& analysis)
    : QObject(nullptr)
    , m_core(core)
    , m_engines(core.engines())
    , m_resultPanel(record.recordPane()->resultPanel())
{
    SessionResetCoordinator::Deps rd;
    rd.document = m_core.document();
    rd.liveSession = m_core.liveGameSession();
    rd.kifuLoader = record.kifuLoader();
    rd.evalGraph = analysis.evalGraph();
    rd.engineDisplay = analysis.engineDisplay();
    rd.pendingEditors = &m_core.pendingEditors();
    m_sessionReset = std::make_unique<SessionResetCoordinator>(rd);

    MatchRecordSession::Deps rsd;
    rsd.reset = m_sessionReset.get();
    rsd.liveSession = m_core.liveGameSession();
    rsd.document = m_core.document();
    rsd.kifuFileController = record.kifuFileController();
    rsd.pendingEditors = &m_core.pendingEditors();
    m_recordSession = std::make_unique<MatchRecordSession>(rsd);
    m_core.channels()->setRecordSinkAll(m_recordSession.get());

    MatchCommandController::Deps mcd;
    mcd.channels = m_core.channels();
    mcd.document = m_core.document();
    mcd.parentWidget = &window;
    m_commands = std::make_unique<MatchCommandController>(mcd);

    m_gameResult = std::make_unique<GameResultPresenter>(
        GameResultPresenter::Deps{m_resultPanel, m_core.document()});
    connect(record.kifuFileController(), &KifuFileController::kifuSaved,
            m_gameResult.get(), &GameResultPresenter::updateSavedState);

    LocalGameUiController::Deps lgd;
    lgd.match = m_core.coordinator();
    lgd.recordSession = m_recordSession.get();
    lgd.consecutive = m_core.consecutiveGames();
    lgd.navState = m_core.navState();
    lgd.document = m_core.document();
    lgd.timePresenter = board.timePresenter();
    lgd.kifuFileController = record.kifuFileController();
    lgd.shogiView = board.shogiView();
    lgd.appearance = board.appearance();
    lgd.result = m_gameResult.get();
    lgd.josekiBook = m_core.josekiBook();
    m_localGameUi = std::make_unique<LocalGameUiController>(lgd);
    m_coach = std::make_unique<CoachController>(CoachController::Deps{
        &window, &core.activity(), core.operationPolicy(), core.navState(), m_localGameUi.get(), analysis.model()});
    connect(analysis.considerationTab(), &ConsiderationPanel::rowContextMenuAboutToShow,
            m_coach.get(), &CoachController::considerationMenu);
    connect(analysis.analysisResults(), &AnalysisResultsPanel::rowContextMenuAboutToShow,
            m_coach.get(), &CoachController::analysisMenu);

    CsaGameUiController::Deps cd;
    cd.coordinator = m_core.csaGame();
    cd.appearance = board.appearance();
    cd.statusBar = statusBar;
    cd.parentWidget = &window;
    cd.kifuFiles = record.kifuFileController();
    m_csaUi = std::make_unique<CsaGameUiController>(cd);

#ifdef SBQ_ENABLE_P2P
    P2pGameUiController::Deps p2pDeps;
    p2pDeps.game = m_core.p2pGame();
    p2pDeps.activity = &m_core.activity();
    p2pDeps.parentWidget = &window;
    p2pDeps.appearance = board.appearance();
    p2pDeps.kifuFiles = record.kifuFileController();
    m_p2pUi = std::make_unique<P2pGameUiController>(p2pDeps);
#endif
}

MatchModule::~MatchModule()
{
    if (GameChannels* ch = m_core.channels()) ch->setRecordSinkAll(nullptr);
}

void MatchModule::wireInternal()
{
    MatchCoordinator* match = m_core.coordinator();
    LocalGameUiController* localUi = m_localGameUi.get();
    connect(match, &MatchCoordinator::gameEnded, localUi, &LocalGameUiController::onGameEnded);
    connect(match, &MatchCoordinator::gameOverMessage, localUi, &LocalGameUiController::showGameOverMessage);
    connect(match, &MatchCoordinator::gameEndProcessed, localUi, &LocalGameUiController::onGameEndProcessed);
    connect(match, &MatchCoordinator::gameInterrupted, localUi, &LocalGameUiController::onGameInterrupted);
    connect(m_core.consecutiveGames(), &ConsecutiveGameSeries::nextGameReady,
            localUi, &LocalGameUiController::startNextGame);
    connect(m_resultPanel, &GameResultPanel::rematchRequested, localUi, &LocalGameUiController::rematch);
    connect(m_resultPanel, &GameResultPanel::suggestionRequested, localUi, &LocalGameUiController::playSuggestedStrength);

    connect(m_core.csaGame(), &CsaGameCoordinator::errorOccurred, m_csaUi.get(), &CsaGameUiController::showError);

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
    connect(ui.actionCoach, &QAction::triggered, m_coach.get(), &CoachController::open);
    connect(m_resultPanel, &GameResultPanel::analyzeRequested, ui.actionAnalyzeKifu, &QAction::trigger);
    connect(m_resultPanel, &GameResultPanel::libraryRequested, ui.actionKifuLibrary, &QAction::trigger);
    connect(m_resultPanel, &GameResultPanel::saveRequested, ui.actionSaveAs, &QAction::trigger);
    connect(ui.actionAnalyzeKifu, &QAction::enabledChanged, m_resultPanel, &GameResultPanel::setAnalyzeEnabled);
    connect(ui.actionStartGame, &QAction::enabledChanged, m_resultPanel, &GameResultPanel::setStartEnabled);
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
    m_coach->close();
#ifdef SBQ_ENABLE_P2P
    if (m_p2pUi) m_p2pUi->shutdown();
#endif
    if (m_engines) m_engines->shutdown();
    if (OperationPolicy* policy = m_core.operationPolicy()) policy->disable();
}

MatchCoordinator* MatchModule::coordinator() const { return m_core.coordinator(); }
ConsecutiveGameSeries* MatchModule::consecutiveGames() const { return m_core.consecutiveGames(); }
CsaGameCoordinator* MatchModule::csaGame() const { return m_core.csaGame(); }
GameChannels* MatchModule::channels() const { return m_core.channels(); }
OperationPolicy* MatchModule::operationPolicy() const { return m_core.operationPolicy(); }

P2pGameUiController* MatchModule::p2pUi() const
{
#ifdef SBQ_ENABLE_P2P
    return m_p2pUi.get();
#else
    return nullptr;
#endif
}
