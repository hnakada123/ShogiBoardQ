/// @file boardinteractioncontroller.cpp
/// @brief 盤面上のクリック・ドラッグ操作とハイライト管理の実装

#include "boardinteractioncontroller.h"
#include "boardcoordinates.h"
#include "boardinputroute.h"

#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "shogiboard.h"
#include "shogitypes.h"
#include "appsettings.h"
#include "enginemovevalidator.h"
#include "legalmovestatus.h"
#include "logcategories.h"

#include <utility>

// ======================================================================
// 初期化
// ======================================================================

BoardInteractionController::BoardInteractionController(ShogiView* view, ShogiBoard* board, PromotionChooser chooser,
                                                       QObject* parent)
    : QObject(parent), m_view(view), m_board(board), m_promotionChooser(std::move(chooser))
{
    if (Q_UNLIKELY(!m_view) || Q_UNLIKELY(!m_board)) {
        qCWarning(lcBoard, "BoardInteractionController: required dependency is null (view=%p, board=%p)",
                  static_cast<void*>(m_view), static_cast<void*>(m_board));
        return;
    }

    // 盤は起動から終了まで1つ（表示の盤と同じ）。手番が替わった（指した・手番だけを変えた）・局面を置き換えたら、
    // つまんでいた駒と行き先の表示をやめる。局面が変わったら行き先の表示だけを消す
    connect(m_board, &ShogiBoard::turnChanged, this, &BoardInteractionController::cancelPendingClick);
    connect(m_board, &ShogiBoard::boardReset, this, &BoardInteractionController::cancelPendingClick);
    connect(m_board, &ShogiBoard::dataChanged, this, &BoardInteractionController::clearLegalMoveHighlights);
}

void BoardInteractionController::setInputRoute(BoardInputRoute* route)
{
    if (m_route != route) cancelPendingClick();
    m_route = route;
}

std::optional<UsiMove> BoardInteractionController::moveFromClick(const QPoint& from, const QPoint& to) const
{
    if (!m_board) return std::nullopt;
    const Turn mover = m_board->currentPlayer();
    const BoardLocation fromLoc = BoardCoordinates::locationFromSquare(from);
    const BoardLocation toLoc = BoardCoordinates::locationFromSquare(to);
    // 駒台から打てるのは手番の側の駒台の駒（玉は打てない）
    const bool fromHand = fromLoc.isStand(mover) && pieceKind(fromLoc.piece) != PieceKind::King;
    const std::optional<UsiMove> candidate =
        (fromLoc.isBoard() || fromHand) ? BoardCoordinates::usiMoveFromLocations(fromLoc, toLoc, false) : std::nullopt;
    if (!candidate) {
        qCDebug(lcBoard) << "moveFromClick: not a move" << from << to;
        return std::nullopt;
    }
    if (!candidate->isDrop() && m_board->pieceAt(candidate->from) == Piece::None) {
        qCDebug(lcBoard) << "moveFromClick: the source square is empty" << from;
        return std::nullopt;
    }

    // 成り・不成のどちらが合法かで決める。両方とも合法なら対局者に選ばせる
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

// ======================================================================
// 公開スロット
// ======================================================================

void BoardInteractionController::onLeftClick(const QPoint& pt)
{
    // 人間が指せる手番でなければ（行き先が受け付けなければ）クリックを無視する
    if (!acceptsInput()) {
        qCDebug(lcBoard) << "onLeftClick ignored: input not accepted";
        return;
    }

    const BoardLocation loc = BoardCoordinates::locationFromSquare(pt);
    if (!loc.isValid()) return;

    // 駒台・駒箱クリック時：枚数0を弾く（1stクリックのときのみ）
    if (!m_waitingSecondClick && loc.isOffBoard() && !m_board->isPieceAvailable(loc)) {
        return; // 持ち駒・在庫がないマスはドラッグさせない
    }

    if (!m_waitingSecondClick) {
        // 1stクリック：選択＆ドラッグ開始。つまむ駒は盤の局面から決めるので、確認待ちの手の表示が残っていればやめる
        clearSentMove();
        m_view->startDrag(loc);
        m_waitingSecondClick = true;

        selectPieceAndHighlight(loc);

        // 空白マス等で m_selectedLocation が設定されなかった場合はドラッグをキャンセル
        if (!m_selectedLocation.isValid() || m_selectedLocation != loc) {
            finalizeDrag();
            return;
        }

        return;
    }

    // 2ndクリック：同一位置ならキャンセル扱い
    m_waitingSecondClick = false;
    if (loc == m_selectedLocation) {
        finalizeDrag();
        return;
    }

    // 行き先へ渡す（指すのは行き先。結果は onMoveApplied で返る）
    const QPoint from = BoardCoordinates::squareFromLocation(m_selectedLocation);
    const QPoint to   = pt;
    clearLegalMoveHighlights();

    // 成・不成を尋ねている間（行き先が moveFromClick で尋ねる）もドラッグの表示を保ち、行き先から戻ったら終える
    m_route->submit(from, to);
    m_view->endDrag();
}

void BoardInteractionController::onRightClick(const QPoint& pt)
{
    // 2ndクリック待ち中ならキャンセル
    if (m_waitingSecondClick) {
        finalizeDrag();
        return;
    }

    // 局面編集中は行き先へ渡す（盤を変えるのは局面編集の持ち主）
    if (!isEditing()) return;
    m_route->cycle(pt);
    clearSelectionHighlight();
}

void BoardInteractionController::onMoveApplied(const QPoint& from, const QPoint& to, bool success)
{
    if (!success) {
        // 非合法手：選択とドラッグ状態をクリア
        finalizeDrag();
        return;
    }

    // 合法手：直前の手の移動元・移動先を出し、選択は消す
    showMoveHighlights(from, to);
    clearSelectionHighlight();
}

void BoardInteractionController::showMoveHighlights(const QPoint& from, const QPoint& to)
{
    // from が盤上または駒台なら移動元を出す（駒箱や無効位置は出さない）
    const BoardLocation fromLoc = BoardCoordinates::locationFromSquare(from);
    const bool validFrom = fromLoc.isBoard() || fromLoc.isStand();
    ShogiViewHighlighting* highlighting = m_view->highlighting();
    highlighting->setHighlights(BoardHighlightLayer::LastMoveFrom, validFrom ? QList<QPoint>{from} : QList<QPoint>{});
    highlighting->setHighlights(BoardHighlightLayer::LastMoveTo, {to});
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
    showMoveHighlights(BoardCoordinates::fromSquare(*played, mover), BoardCoordinates::toSquare(*played));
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
        // 今の局面の手でなければ（確認が先に届いて盤がもう進んでいるなど）表示しない
        finalizeDrag();
        return;
    }
    const ShogiViewHighlighting* highlighting = m_view->highlighting();
    m_sentMove = SentMove{next, highlighting->highlights(BoardHighlightLayer::LastMoveFrom),
                          highlighting->highlights(BoardHighlightLayer::LastMoveTo)};
    m_view->showPendingPosition(next);
    showMoveHighlights(BoardCoordinates::fromSquare(move, mover), BoardCoordinates::toSquare(move));
    clearSelectionHighlight();
}

void BoardInteractionController::clearSentMove()
{
    if (!m_sentMove) return;
    const SentMove sent = *m_sentMove;
    m_sentMove.reset();
    m_view->clearPendingPosition();
    // 確認を受けて盤がその局面になったのなら、直前の手の表示はそのままでよい
    if (m_board->position() == sent.next) return;
    ShogiViewHighlighting* highlighting = m_view->highlighting();
    highlighting->setHighlights(BoardHighlightLayer::LastMoveFrom, sent.previousFrom);
    highlighting->setHighlights(BoardHighlightLayer::LastMoveTo, sent.previousTo);
}

void BoardInteractionController::clearSelectionHighlight()
{
    clearLegalMoveHighlights();
    m_waitingSecondClick = false;
    m_selectedLocation = BoardLocation::none();
    // 選択だけ消し、直前の手のハイライトは残す
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Selection, {});
}

// ======================================================================
// プライベートヘルパ
// ======================================================================

void BoardInteractionController::selectPieceAndHighlight(const BoardLocation& loc)
{
    auto* board = m_board;
    const Piece value = board->pieceAt(loc);

    // 局面編集でないとき、相手の駒台・駒箱は触らせない
    if (!isEditing()) {
        const Turn turn = m_board->currentPlayer();
        if (loc.isOffBoard() && !loc.isStand(turn)) {
            m_selectedLocation = BoardLocation::none();
            finalizeDrag();
            return;
        }
    }

    // 駒台・駒箱：枚数0は無視
    if (loc.isOffBoard() && !board->isPieceAvailable(loc)) {
        m_selectedLocation = BoardLocation::none();
        return;
    }

    // 盤上の空白は選択しない
    if (value == Piece::None) {
        m_selectedLocation = BoardLocation::none();
        return;
    }

    // 選択状態を保持してハイライトする
    m_selectedLocation = loc;
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Selection,
                                          {BoardCoordinates::squareFromLocation(loc)});
    refreshLegalMoveHighlights();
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
    if (!m_legalMovesVisible || !m_waitingSecondClick || !m_selectedLocation.isValid() || !m_view || !m_board
        || isEditing() || !acceptsInput()) return;

    const Turn mover = m_board->currentPlayer();
    const QList<UsiMove> moves = EngineMoveValidator::legalMoves(m_board->position(), mover);

    // 合法手生成は1回だけ行い、選択中の駒から指せる行き先を盤の並び順（段→筋）で重複なく集める。
    std::array<bool, Position::kSquareCount> seen{};
    for (const UsiMove& move : moves) {
        if (BoardCoordinates::fromLocation(move, mover) != m_selectedLocation) continue;
        const int idx = Position::indexOf(move.to);
        if (idx >= 0) seen[static_cast<std::size_t>(idx)] = true;
    }
    QList<QPoint> destinations;
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        for (int file = 1; file <= Position::kFiles; ++file) {
            if (seen[static_cast<std::size_t>(Position::indexOf({file, rank}))])
                destinations.append(QPoint(file, rank));
        }
    }
    m_view->highlighting()->setHighlights(BoardHighlightLayer::LegalDestinations, destinations);
}

void BoardInteractionController::finalizeDrag()
{
    if (m_view) m_view->endDrag();
    m_waitingSecondClick = false;
    clearSelectionHighlight();
}

