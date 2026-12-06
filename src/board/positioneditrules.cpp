/// @file positioneditrules.cpp
/// @brief 局面編集の規則の実装

#include "positioneditrules.h"

#include "boardcoordinates.h"
#include "piecerules.h"
#include "shogiboard.h"

#include <QList>

namespace {

/// 盤の筋 file に、同じ側の歩 pawn があるか（exceptRank の段は数えない）。移動と巡回の二歩の判定で共通
bool hasPawnOnFile(const Position& position, Piece pawn, int file, int exceptRank)
{
    return pawn != Piece::None && pieceKind(pawn) == PieceKind::Pawn
        && position.hasPawnOnFile(pieceSide(pawn), file, exceptRank);
}

/// source（移動元の駒）を dest（移動先の駒。駒台・駒箱ならセルの駒種）の上へ動かせるか
bool canMove(const Position& position, Piece source, Piece dest, const BoardLocation& from, const BoardLocation& to)
{
    // 王・玉は盤と駒箱の間で移せるが、持ち駒にはできない
    if (pieceKind(source) == PieceKind::King && (from.isStand() || to.isStand())) return false;
    // 二歩（同じ筋の中の移動は除く）
    if (to.isBoard() && (!from.isBoard() || from.square.file != to.square.file)
        && hasPawnOnFile(position, source, to.square.file, 0)) {
        return false;
    }
    // 盤上の味方の駒の上には置けない
    if (to.isBoard() && dest != Piece::None && isBlackPiece(source) == isBlackPiece(dest)) return false;
    if (!BoardCoordinates::isAvailable(position, from)) return false;
    // 駒台から駒台へは同じ駒種だけ（駒台の dest は駒種を表すセル）
    if (from.isStand(Turn::Black) && to.isStand(Turn::White) && source != toBlack(dest)) return false;
    if (from.isStand(Turn::White) && to.isStand(Turn::Black) && source != toWhite(dest)) return false;
    // 相手の玉は取れない
    if (to.isBoard()
        && ((dest == Piece::BlackKing && isWhitePiece(source))
            || (dest == Piece::WhiteKing && isBlackPiece(source)))) {
        return false;
    }
    return true;
}

/// 盤上のマスの駒を、先手の生駒 → 成駒 → 後手の生駒 → 成駒の順に巡らせた局面（行き所のない段・二歩になる形は
/// 飛ばす）。駒が無い・盤外なら nullopt
std::optional<Position> cycled(const Position& position, BoardSquare square)
{
    if (!square.isValid()) return std::nullopt;
    const Piece current = position.pieceAt(square);
    if (current == Piece::None) return std::nullopt;

    // 巡回の順: 先手の生駒 → 先手の成駒 → 後手の生駒 → 後手の成駒（成れない駒は先手 → 後手）
    const Piece base = toBlack(demote(current));
    QList<Piece> cycle{base};
    if (isPromotable(base)) cycle << promote(base);
    cycle << toWhite(base);
    if (isPromotable(base)) cycle << toWhite(promote(base));

    // 行き所のない段と二歩になる形は飛ばす
    const qsizetype index = cycle.indexOf(current);
    for (qsizetype step = 1; step <= cycle.size(); ++step) {
        const Piece candidate = cycle.at((index + step) % cycle.size());
        if (PieceRules::isDeadSquare(candidate, square.rank)) continue;
        if (hasPawnOnFile(position, candidate, square.file, square.rank)) continue;
        Position next = position;
        next.setPieceAt(square, candidate);
        return next;
    }
    return std::nullopt;
}

/// 盤上・両駒台を空にした局面（全駒が駒箱に戻る。手番と手数は残す）
Position cleared(const Position& position)
{
    Position empty;
    empty.setSideToMove(position.sideToMove());
    empty.setMoveNumber(position.moveNumber());
    return empty;
}
} // namespace

std::optional<Position> PositionEditRules::moved(const Position& position, const BoardLocation& from,
                                                 const BoardLocation& to, Turn pieceBoxSide)
{
    if (!from.isValid() || !to.isValid() || from == to) return std::nullopt;
    Piece source = BoardCoordinates::pieceAt(position, from);
    const Piece dest = BoardCoordinates::pieceAt(position, to);
    // 駒箱は先後共通の在庫。盤上に置く側を、二歩などの判定の前に決める
    if (from.isPieceBox() && pieceBoxSide == Turn::White) source = toWhite(source);
    if (source == Piece::None) return std::nullopt;
    // 駒台・駒箱へは、その駒種のセルにだけ戻せる
    if (!to.isBoard() && toBlack(demote(source)) != toBlack(dest)) return std::nullopt;
    if (!canMove(position, source, dest, from, to)) return std::nullopt;

    Position next = position;
    if (to.isBoard()) {
        // 盤上の相手の駒を取ったら、取った側の持ち駒にする
        if (dest != Piece::None) next.addToHand(capturedToHand(dest));
    } else if (to.isStand()) {
        // 駒台に移したら、その駒台の駒（セルの駒種）を1枚増やす。駒箱は盤と駒台に無い駒なので数えない
        next.addToHand(demote(dest));
    }
    if (from.isStand()) next.takeFromHand(source);
    if (from.isBoard()) next.setPieceAt(from.square, Piece::None);
    if (to.isBoard()) {
        // 行き所のない段に置いた歩・香・桂は成駒にする
        const Piece placed = PieceRules::isDeadSquare(source, to.square.rank) ? promote(source) : source;
        next.setPieceAt(to.square, placed);
    }
    return next;
}

std::optional<Position> PositionEditRules::moved(const Position& position, const QPoint& from, const QPoint& to,
                                                 Turn pieceBoxSide)
{
    return moved(position, BoardCoordinates::locationFromSquare(from), BoardCoordinates::locationFromSquare(to),
                 pieceBoxSide);
}

bool PositionEditRules::apply(ShogiBoard& board, const BoardLocation& from, const BoardLocation& to, Turn pieceBoxSide)
{
    const std::optional<Position> next = moved(board.position(), from, to, pieceBoxSide);
    if (!next) return false;
    board.replacePosition(*next);
    return true;
}

bool PositionEditRules::apply(ShogiBoard& board, const QPoint& from, const QPoint& to, Turn pieceBoxSide)
{
    return apply(board, BoardCoordinates::locationFromSquare(from), BoardCoordinates::locationFromSquare(to),
                 pieceBoxSide);
}

bool PositionEditRules::cyclePiece(ShogiBoard& board, BoardSquare square)
{
    const std::optional<Position> next = cycled(board.position(), square);
    if (!next) return false;
    board.replacePosition(*next);
    return true;
}

void PositionEditRules::clear(ShogiBoard& board)
{
    board.setPosition(cleared(board.position()));
}
