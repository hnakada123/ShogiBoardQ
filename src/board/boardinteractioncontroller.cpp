/// @file boardinteractioncontroller.cpp
/// @brief 盤面上のクリック・ドラッグ操作とハイライト管理の実装

#include "boardinteractioncontroller.h"

#include "appsettings.h"
#include "boardcoordinates.h"
#include "boardinputroute.h"
#include "enginemovevalidator.h"
#include "legalmovestatus.h"
#include "logcategories.h"
#include "shogiboard.h"
#include "shogitypes.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <array>
#include <utility>

BoardInteractionController::BoardInteractionController(ShogiView* view, ShogiBoard* board, PromotionChooser chooser,
                                                       QObject* parent)
    : QObject(parent)
    , m_view(view)
    , m_board(board)
    , m_promotionChooser(std::move(chooser))
{
    if (Q_UNLIKELY(!m_view) || Q_UNLIKELY(!m_board)) {
        qCWarning(lcBoard, "BoardInteractionController: required dependency is null (view=%p, board=%p)",
                  static_cast<void*>(m_view), static_cast<void*>(m_board));
        return;
    }

    connect(m_board, &ShogiBoard::turnChanged, this, &BoardInteractionController::cancelPendingClick);
    connect(m_board, &ShogiBoard::boardReset, this, &BoardInteractionController::cancelPendingClick);
    connect(m_board, &ShogiBoard::dataChanged, this, &BoardInteractionController::clearLegalMoveHighlights);
}

void BoardInteractionController::setInputRoute(BoardInputRoute* route)
{
    if (m_route != route) cancelPendingClick();
    m_route = route;
}

std::optional<UsiMove> BoardInteractionController::moveFromClick(const BoardLocation& from, const BoardLocation& to) const
{
    if (!m_board) return std::nullopt;
    const Turn mover = m_board->currentPlayer();
    const bool fromHand = from.isStand(mover) && pieceKind(from.piece) != PieceKind::King;
    const std::optional<UsiMove> candidate =
        (from.isBoard() || fromHand) ? BoardCoordinates::usiMoveFromLocations(from, to, false) : std::nullopt;
    if (!candidate) {
        qCDebug(lcBoard) << "moveFromClick: not a move";
        return std::nullopt;
    }
    if (!candidate->isDrop() && m_board->pieceAt(candidate->from) == Piece::None) {
        qCDebug(lcBoard) << "moveFromClick: the source square is empty";
        return std::nullopt;
    }

    const LegalMoveStatus status = EngineMoveValidator::legalStatus(m_board->position(), mover, *candidate);
    UsiMove move = *candidate;
    if (status.promotingMoveExists && status.nonPromotingMoveExists) {
        move.promote = m_promotionChooser ? m_promotionChooser() : false;
    } else if (status.promotingMoveExists) {
        move.promote = true;
    } else if (!status.nonPromotingMoveExists) {
        return std::nullopt;
    }
    return move;
}

bool BoardInteractionController::acceptsInput() const
{
    return m_route && m_route->acceptsInput();
}

bool BoardInteractionController::isEditing() const
{
    return m_route && m_route->isEditing();
}

bool BoardInteractionController::canSelect(const BoardLocation& loc) const
{
    if (!m_board || !loc.isValid()) return false;
    // 局面編集でないとき、相手の駒台・駒箱は触らせない
    if (!isEditing() && loc.isOffBoard() && !loc.isStand(m_board->currentPlayer())) return false;
    // 駒台・駒箱：在庫 0 は選択不可
    if (loc.isOffBoard() && !m_board->isPieceAvailable(loc)) return false;
    // 盤上の空白は選択不可
    return m_board->pieceAt(loc) != Piece::None;
}

// ======================================================================
// 公開スロット
// ======================================================================

void BoardInteractionController::onLeftClick(const BoardLocation& loc)
{
    if (!acceptsInput() || !loc.isValid()) {
        qCDebug(lcBoard) << "onLeftClick ignored: input not accepted or invalid location";
        return;
    }

    if (const auto* selected = std::get_if<StateSelected>(&m_state)) {
        const BoardLocation from = selected->from;
        if (loc == from) {
            finalizeDrag();
            return;
        }
        m_state = StateIdle{};
        clearLegalMoveHighlights();
        // 成・不成を尋ねている間もドラッグの表示を保ち、行き先から戻ったら終える
        m_route->submit(from, loc);
        m_view->endDrag();
        return;
    }

    // 検証通過後のみドラッグと選択を開始する（無効マスでの空振り startDrag/endDrag を防ぐ）
    if (!canSelect(loc)) return;

    clearSentMove();
    m_state = StateSelected{loc};
    m_view->startDrag(loc);
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Selection, {loc});
    refreshLegalMoveHighlights();
}

void BoardInteractionController::onRightClick(const BoardLocation& loc)
{
    if (std::holds_alternative<StateSelected>(m_state)) {
        finalizeDrag();
        return;
    }

    if (!isEditing() || !loc.isBoard()) return;
    m_route->cycle(loc.square);
    clearSelectionHighlight();
}

void BoardInteractionController::onMoveApplied(const BoardLocation& from, const BoardLocation& to, bool success)
{
    if (!success) {
        finalizeDrag();
        return;
    }
    showMoveHighlights(from, to);
    clearSelectionHighlight();
}

void BoardInteractionController::showMoveHighlights(const BoardLocation& from, const BoardLocation& to)
{
    const bool validFrom = from.isBoard() || from.isStand();
    ShogiViewHighlighting* highlighting = m_view->highlighting();
    highlighting->setHighlights(BoardHighlightLayer::LastMoveFrom,
                                validFrom ? QList<BoardLocation>{from} : QList<BoardLocation>{});
    highlighting->setHighlights(BoardHighlightLayer::LastMoveTo,
                                to.isValid() ? QList<BoardLocation>{to} : QList<BoardLocation>{});
}

void BoardInteractionController::clearAllHighlights()
{
    cancelPendingClick();
    m_view->highlighting()->setHighlights(BoardHighlightLayer::LastMoveFrom, {});
    m_view->highlighting()->setHighlights(BoardHighlightLayer::LastMoveTo, {});
}

void BoardInteractionController::cancelInput()
{
    m_view->endDrag();
    cancelPendingClick();
    clearSelectionHighlight();
}

void BoardInteractionController::showLastMove(const QString& usiMove)
{
    const std::optional<UsiMove> played = UsiMove::parse(usiMove);
    if (!played) {
        clearAllHighlights();
        return;
    }
    const Turn mover = opponent(m_board->currentPlayer());
    showMoveHighlights(BoardCoordinates::fromLocation(*played, mover), BoardCoordinates::toLocation(*played));
}

void BoardInteractionController::cancelPendingClick()
{
    clearSentMove();
    finalizeDrag();
}

void BoardInteractionController::showSentMove(const UsiMove& move)
{
    if (!m_view || !m_board) return;
    clearSentMove();
    Position next = m_board->position();
    const Turn mover = next.sideToMove();
    if (!next.apply(move)) {
        finalizeDrag();
        return;
    }
    const ShogiViewHighlighting* highlighting = m_view->highlighting();
    StateAwaitingConfirm awaiting{
        next,
        highlighting->highlights(BoardHighlightLayer::LastMoveFrom),
        highlighting->highlights(BoardHighlightLayer::LastMoveTo),
    };
    clearSelectionHighlight();
    m_state = std::move(awaiting);
    m_view->showPendingPosition(next);
    showMoveHighlights(BoardCoordinates::fromLocation(move, mover), BoardCoordinates::toLocation(move));
}

void BoardInteractionController::clearSentMove()
{
    auto* awaiting = std::get_if<StateAwaitingConfirm>(&m_state);
    if (!awaiting) return;
    const StateAwaitingConfirm sent = std::move(*awaiting);
    m_state = StateIdle{};
    m_view->clearPendingPosition();
    if (m_board->position() == sent.next) return;
    ShogiViewHighlighting* highlighting = m_view->highlighting();
    highlighting->setHighlights(BoardHighlightLayer::LastMoveFrom, sent.previousFrom);
    highlighting->setHighlights(BoardHighlightLayer::LastMoveTo, sent.previousTo);
}

void BoardInteractionController::clearSelectionHighlight()
{
    clearLegalMoveHighlights();
    if (std::holds_alternative<StateSelected>(m_state)) m_state = StateIdle{};
    if (m_view) m_view->highlighting()->setHighlights(BoardHighlightLayer::Selection, {});
}

void BoardInteractionController::setLegalMovesVisible(bool visible)
{
    m_legalMovesVisible = visible;
    AppSettings::legalMovesVisible.set(visible);
    refreshLegalMoveHighlights();
}

void BoardInteractionController::clearLegalMoveHighlights()
{
    if (m_view) m_view->highlighting()->setHighlights(BoardHighlightLayer::LegalDestinations, {});
}

void BoardInteractionController::refreshLegalMoveHighlights()
{
    clearLegalMoveHighlights();
    const auto* selected = std::get_if<StateSelected>(&m_state);
    if (!m_legalMovesVisible || !selected || !selected->from.isValid() || !m_view || !m_board
        || isEditing() || !acceptsInput()) {
        return;
    }

    const Turn mover = m_board->currentPlayer();
    const QList<UsiMove> moves = EngineMoveValidator::legalMoves(m_board->position(), mover);

    std::array<bool, Position::kSquareCount> seen{};
    for (const UsiMove& move : moves) {
        if (BoardCoordinates::fromLocation(move, mover) != selected->from) continue;
        const int idx = Position::indexOf(move.to);
        if (idx >= 0) seen[static_cast<std::size_t>(idx)] = true;
    }
    QList<BoardLocation> destinations;
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        for (int file = 1; file <= Position::kFiles; ++file) {
            if (seen[static_cast<std::size_t>(Position::indexOf({file, rank}))]) {
                destinations.append(BoardLocation::board(file, rank));
            }
        }
    }
    m_view->highlighting()->setHighlights(BoardHighlightLayer::LegalDestinations, destinations);
}

void BoardInteractionController::finalizeDrag()
{
    if (m_view) m_view->endDrag();
    clearSelectionHighlight();
}
