/// @file fmvposition.cpp
/// @brief エンジン内部局面のdo/undo実装

#include "fmvposition.h"

namespace fmv {

void EnginePosition::clear() noexcept
{
    board.fill(Piece::None);
    occupied = {};
    colorOcc[0] = {};
    colorOcc[1] = {};
    for (int c = 0; c < 2; ++c) {
        for (int pt = 0; pt < kPieceKindCount; ++pt) {
            pieceOcc[c][pt] = {};
        }
        hand[c].fill(0);
    }
    kingSq[0] = kInvalidSquare;
    kingSq[1] = kInvalidSquare;
}

void EnginePosition::rebuildBitboards() noexcept
{
    occupied = {};
    colorOcc[0] = {};
    colorOcc[1] = {};
    for (auto& colorPieces : pieceOcc) {
        for (auto& bb : colorPieces) {
            bb = {};
        }
    }
    kingSq[0] = kInvalidSquare;
    kingSq[1] = kInvalidSquare;

    for (int sq = 0; sq < kSquareNb; ++sq) {
        const Piece piece = board[static_cast<std::size_t>(sq)];
        if (piece == Piece::None) {
            continue;
        }

        const auto s = static_cast<Square>(sq);
        const std::size_t ci = turnIndex(pieceSide(piece));
        const PieceKind kind = pieceKind(piece);

        occupied.set(s);
        colorOcc[ci].set(s);
        pieceOcc[ci][static_cast<std::size_t>(kind)].set(s);

        if (kind == PieceKind::King) {
            kingSq[ci] = s;
        }
    }
}

bool EnginePosition::doMove(const Move& move, Turn side, UndoState& undo) noexcept
{
    const std::size_t ci = turnIndex(side);

    // UndoState保存
    undo.move = move;
    undo.kingSquareBefore[0] = kingSq[0];
    undo.kingSquareBefore[1] = kingSq[1];

    if (move.kind == MoveKind::Drop) {
        // 打ち
        const Square to = move.to;
        undo.movedPieceBefore = Piece::None;
        undo.capturedPiece = Piece::None;

        // 持ち駒を減らす
        if (!isDropKind(move.piece)) {
            return false;
        }
        const auto hti = static_cast<std::size_t>(move.piece);
        if (hand[ci][hti] <= 0) {
            return false;
        }
        --hand[ci][hti];

        // 盤面に配置
        board[to] = makePiece(side, move.piece);
        occupied.set(to);
        colorOcc[ci].set(to);
        pieceOcc[ci][hti].set(to);

        return true;
    }

    // 盤上移動
    const Square from = move.from;
    const Square to = move.to;

    const Piece moving = board[from];
    undo.movedPieceBefore = moving;
    const Piece captured = board[to];
    undo.capturedPiece = captured;

    if (moving == Piece::None) {
        return false;
    }
    const PieceKind movingKind = pieceKind(moving);

    // 移動元をクリア
    board[from] = Piece::None;
    occupied.clear(from);
    colorOcc[ci].clear(from);
    pieceOcc[ci][static_cast<std::size_t>(movingKind)].clear(from);

    // 取る駒の処理
    if (captured != Piece::None) {
        const std::size_t oi = turnIndex(opponent(side));
        const PieceKind capturedKind = pieceKind(captured);
        occupied.clear(to);
        colorOcc[oi].clear(to);
        pieceOcc[oi][static_cast<std::size_t>(capturedKind)].clear(to);

        // 持ち駒に追加（成り解除して）
        const PieceKind baseKind = demotedKind(capturedKind);
        if (isDropKind(baseKind)) {
            ++hand[ci][static_cast<std::size_t>(baseKind)];
        }
    }

    // 成り処理
    const PieceKind placedKind = move.promote ? promotedKind(movingKind) : movingKind;

    // 移動先に配置
    board[to] = makePiece(side, placedKind);
    occupied.set(to);
    colorOcc[ci].set(to);
    pieceOcc[ci][static_cast<std::size_t>(placedKind)].set(to);

    // 玉の位置更新
    if (movingKind == PieceKind::King) {
        kingSq[ci] = to;
    }

    return true;
}

void EnginePosition::undoMove(const UndoState& undo, Turn side) noexcept
{
    const std::size_t ci = turnIndex(side);
    const Move& move = undo.move;

    if (move.kind == MoveKind::Drop) {
        // 打ちの取り消し
        const Square to = move.to;

        // 盤面から除去
        board[to] = Piece::None;
        occupied.clear(to);
        colorOcc[ci].clear(to);
        pieceOcc[ci][static_cast<std::size_t>(move.piece)].clear(to);

        // 持ち駒を戻す
        if (isDropKind(move.piece)) {
            ++hand[ci][static_cast<std::size_t>(move.piece)];
        }

        return;
    }

    // 盤上移動の取り消し
    const Square from = move.from;
    const Square to = move.to;

    // 現在toにある駒の情報
    const Piece current = board[to];

    // toから除去
    if (current != Piece::None) {
        board[to] = Piece::None;
        occupied.clear(to);
        colorOcc[ci].clear(to);
        pieceOcc[ci][static_cast<std::size_t>(pieceKind(current))].clear(to);
    }

    // fromに元の駒を戻す
    board[from] = undo.movedPieceBefore;
    if (undo.movedPieceBefore != Piece::None) {
        occupied.set(from);
        colorOcc[ci].set(from);
        pieceOcc[ci][static_cast<std::size_t>(pieceKind(undo.movedPieceBefore))].set(from);
    }

    // 取った駒を復元
    if (undo.capturedPiece != Piece::None) {
        const std::size_t oi = turnIndex(opponent(side));
        const PieceKind capturedKind = pieceKind(undo.capturedPiece);
        board[to] = undo.capturedPiece;
        occupied.set(to);
        colorOcc[oi].set(to);
        pieceOcc[oi][static_cast<std::size_t>(capturedKind)].set(to);

        // 持ち駒から除去
        const PieceKind baseKind = demotedKind(capturedKind);
        if (isDropKind(baseKind)) {
            --hand[ci][static_cast<std::size_t>(baseKind)];
        }
    }

    // 玉位置復元
    kingSq[0] = undo.kingSquareBefore[0];
    kingSq[1] = undo.kingSquareBefore[1];
}

} // namespace fmv
