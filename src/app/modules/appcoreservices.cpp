/// @file appcoreservices.cpp
/// @brief 2 層 DAG の下位基盤（Layer 1）の実装

#ifdef SBQ_ENABLE_P2P
#include "p2pgamechannel.h"
#include "p2pgamecoordinator.h"
#endif

#include "appcoreservices.h"

#include "consecutivegameseries.h"
#include "csagamechannel.h"
#include "csagamecoordinator.h"
#include "engineslots.h"
#include "gameboard.h"
#include "gamechannels.h"
#include "josekibooksession.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifunavigationstate.h"
#include "livegamesession.h"
#include "matchcoordinator.h"
#include "operationpolicy.h"
#include "shogiclock.h"

AppCoreServices::AppCoreServices()
    : QObject(nullptr)
{
    m_engines = std::make_unique<EngineSlots>();
    m_document = std::make_unique<KifuDocument>();
    m_branchTree = m_document->tree();
    m_navState = std::make_unique<KifuNavigationState>(m_branchTree);
    m_liveGameSession = std::make_unique<LiveGameSession>(m_branchTree, m_navState.get());

    m_gameBoard = std::make_unique<GameBoard>();
    m_gameBoard->newGame(m_branchTree->root()->sfen());
    m_clock = std::make_unique<ShogiClock>();

    m_josekiBook = std::make_unique<JosekiBookSession>();
    m_josekiBook->restoreSaved();

    MatchCoordinator::Deps md;
    md.gameBoard = m_gameBoard.get();
    md.clock = m_clock.get();
    md.activity = &m_activity;
    md.engines = m_engines.get();
    m_coordinator = std::make_unique<MatchCoordinator>(md);

    m_consecutiveGames = std::make_unique<ConsecutiveGameSeries>();

    CsaGameCoordinator::Deps cd;
    cd.gameBoard = m_gameBoard.get();
    cd.clock = m_clock.get();
    cd.engines = m_engines.get();
    cd.activity = &m_activity;
    m_csaGame = std::make_unique<CsaGameCoordinator>(cd);

    std::unique_ptr<GameChannel> p2pChannel;
#ifdef SBQ_ENABLE_P2P
    P2pGameCoordinator::Deps p2pDeps;
    p2pDeps.gameBoard = m_gameBoard.get();
    p2pDeps.clock = m_clock.get();
    p2pDeps.activity = &m_activity;
    p2pDeps.engines = m_engines.get();
    m_p2pGame = std::make_unique<P2pGameCoordinator>(p2pDeps);
    p2pChannel = std::make_unique<P2pGameChannel>(m_p2pGame.get());
#endif

    m_channels = std::make_unique<GameChannels>(
        &m_activity,
        std::make_unique<LocalGameChannel>(m_coordinator.get()),
        std::make_unique<CsaGameChannel>(m_csaGame.get()),
        std::move(p2pChannel));

    OperationPolicy::Deps pd;
    pd.activity = &m_activity;
    pd.channels = m_channels.get();
    pd.liveSession = m_liveGameSession.get();
    m_operationPolicy = std::make_unique<OperationPolicy>(pd);
}

AppCoreServices::~AppCoreServices()
{
    disconnect(&m_activity, &AppActivityState::changed, nullptr, nullptr);
    if (m_channels) m_channels->setRecordSinkAll(nullptr);
}

P2pGameCoordinator* AppCoreServices::p2pGame() const
{
#ifdef SBQ_ENABLE_P2P
    return m_p2pGame.get();
#else
    return nullptr;
#endif
}
