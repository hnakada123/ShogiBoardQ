/// @file boardsynccontroller.cpp
/// @brief 棋譜の現在ノードへ盤面と最終手ハイライトを同期するコントローラの実装

#include "boardsynccontroller.h"

#include "boardcoordinates.h"
#include "boardinteractioncontroller.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "shogiboard.h"

BoardSyncController::BoardSyncController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.navState && m_deps.board && m_deps.boardController);
}

BoardSyncController::~BoardSyncController() = default;

void BoardSyncController::syncToCurrentNode()
{
    const KifuBranchNode* node = m_deps.navState->currentNode();
    if (!node) return;

    const QString sfen = node->sfen();
    if (!sfen.isEmpty() && m_deps.board->toSfen() != sfen) m_deps.board->setSfen(sfen);

    m_deps.boardController->cancelPendingClick();
    if (node->isActualMove()) {
        const ShogiMove move = node->move();
        m_deps.boardController->showMoveHighlights(BoardCoordinates::fromLocation(move.move, move.mover()),
                                                   BoardCoordinates::toLocation(move.move));
    } else {
        m_deps.boardController->clearAllHighlights();
    }
}
