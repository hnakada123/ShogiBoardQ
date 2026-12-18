#ifndef APPCORESERVICES_H
#define APPCORESERVICES_H

/// @file appcoreservices.h
/// @brief 2 層 DAG の下位基盤（Layer 1）— 状態・正本・エンジン枠・対局司令塔を所有する

#include <QObject>
#include <memory>

#include "appactivitystate.h"
#include "pendingdocumenteditors.h"

class ConsecutiveGameSeries;
class CsaGameCoordinator;
class EngineSlots;
class GameBoard;
class GameChannels;
class JosekiBookSession;
class KifuBranchTree;
class KifuDocument;
class KifuNavigationState;
class LiveGameSession;
class MatchCoordinator;
class OperationPolicy;
class P2pGameCoordinator;
class ShogiClock;

/**
 * @brief 全 UI モジュール（Layer 2）より先に構築され、最後に破棄される共有サービス基盤（Layer 1）
 *
 * ここに集約された状態・正本・セッション・対局司令塔は GUI ウィジェットに一切依存しない。
 * Layer 2 の 6 モジュール（Record / Board / Analysis / Match / Joseki / Shell）は
 * AppCoreServices と自身より下位の Layer 2 モジュールのみを参照する一方向 DAG を形成するため、
 * C++ の LIFO 逆順破棄によってダングリングポインタが原理的に発生しない。
 */
class AppCoreServices : public QObject
{
    Q_OBJECT

public:
    AppCoreServices();
    ~AppCoreServices() override;

    AppActivityState& activity() { return m_activity; }
    const AppActivityState& activity() const { return m_activity; }
    PendingDocumentEditors& pendingEditors() { return m_pendingEditors; }
    const PendingDocumentEditors& pendingEditors() const { return m_pendingEditors; }

    EngineSlots* engines() const { return m_engines.get(); }
    KifuDocument* document() const { return m_document.get(); }
    KifuBranchTree* branchTree() const { return m_branchTree; }
    KifuNavigationState* navState() const { return m_navState.get(); }
    LiveGameSession* liveGameSession() const { return m_liveGameSession.get(); }
    GameBoard* gameBoard() const { return m_gameBoard.get(); }
    ShogiClock* clock() const { return m_clock.get(); }
    JosekiBookSession* josekiBook() const { return m_josekiBook.get(); }
    MatchCoordinator* coordinator() const { return m_coordinator.get(); }
    ConsecutiveGameSeries* consecutiveGames() const { return m_consecutiveGames.get(); }
    CsaGameCoordinator* csaGame() const { return m_csaGame.get(); }
    P2pGameCoordinator* p2pGame() const;
    GameChannels* channels() const { return m_channels.get(); }
    OperationPolicy* operationPolicy() const { return m_operationPolicy.get(); }

private:
    // 厳密な依存順（構築 = 上から下、破棄 = 下から上の LIFO）
    AppActivityState m_activity;
    PendingDocumentEditors m_pendingEditors;
    std::unique_ptr<EngineSlots> m_engines;
    std::unique_ptr<KifuDocument> m_document;
    KifuBranchTree* m_branchTree = nullptr; ///< m_document が所有
    std::unique_ptr<KifuNavigationState> m_navState;
    std::unique_ptr<LiveGameSession> m_liveGameSession;
    std::unique_ptr<GameBoard> m_gameBoard;
    std::unique_ptr<ShogiClock> m_clock;
    std::unique_ptr<JosekiBookSession> m_josekiBook;
    std::unique_ptr<MatchCoordinator> m_coordinator;
    std::unique_ptr<ConsecutiveGameSeries> m_consecutiveGames;
    std::unique_ptr<CsaGameCoordinator> m_csaGame;
#ifdef SBQ_ENABLE_P2P
    std::unique_ptr<P2pGameCoordinator> m_p2pGame;
#endif
    std::unique_ptr<GameChannels> m_channels;
    std::unique_ptr<OperationPolicy> m_operationPolicy;
};

#endif // APPCORESERVICES_H
