/// @file moveeffects.cpp
/// @brief 盤面の利きの差分と、合法手で検証した手筋

#include "moveeffects.h"

#include "enginemovevalidator.h"
#include "fmvattacks.h"

#include <algorithm>
#include <utility>

namespace {

using Rules = EngineMoveValidator;

fmv::Square indexOf(BoardSquare sq)
{
    return fmv::toSquare(sq.file - 1, sq.rank - 1);
}

bool canMoveTo(const QList<UsiMove>& moves, BoardSquare sq)
{
    return std::any_of(moves.cbegin(), moves.cend(), [sq](const UsiMove& m) { return m.to == sq; });
}

void compareControl(const Rules::Context& oldBoard, const Rules::Context& newBoard,
                    const QList<UsiMove>& replies, MoveEffects& out)
{
    const Turn us = oldBoard.turn;
    const Turn them = newBoard.turn;
    for (fmv::Square i = 0; i < fmv::kSquareNb; ++i) {
        const BoardSquare sq{fmv::squareFile(i) + 1, fmv::squareRank(i) + 1};
        const auto oldAttacks = fmv::attackersTo(oldBoard.pos, i, us);
        const auto attacks = fmv::attackersTo(newBoard.pos, i, us);
        if (!out.move.isDrop() && !out.openedBishop.isValid()) {
            auto newlyActive = attacks & ~oldAttacks;
            while (newlyActive.any()) {
                const auto origin = newlyActive.popFirst();
                if (origin == indexOf(out.move.to)) continue;
                const Piece p = newBoard.pos.board[origin];
                if (demote(p) == makePiece(us, PieceKind::Bishop)
                    && fmv::betweenSquares(origin, i).test(indexOf(out.move.from))) {
                    out.openedBishop = {fmv::squareFile(origin) + 1, fmv::squareRank(origin) + 1};
                    break;
                }
            }
        }
        if (attacks.count() > oldAttacks.count()) out.gained.append(sq);
        if (attacks.count() < oldAttacks.count()) out.lost.append(sq);

        const Piece p = newBoard.pos.board[i];
        if (p == Piece::None || sq == out.move.to) continue;
        const bool enemyControl = fmv::isSquareAttacked(newBoard.pos, i, them);
        if (pieceSide(p) == us) {
            if (attacks.count() > oldAttacks.count()) out.guards.append({sq, p, true});
            if (attacks.none() && oldAttacks.any() && canMoveTo(replies, sq))
                out.exposed.append({sq, p, false});
        } else if (attacks.test(indexOf(out.move.to))
                   && (out.move.isDrop() || !oldAttacks.test(indexOf(out.move.from)))) {
            out.attacks.append({sq, p, enemyControl});
        }
    }
}

// 利きだけで「取れる」と決めない。王手を放置する手やピンで動けない駒を除く。
void findFork(const Rules::Context& after, MoveEffects& out)
{
    if (out.attacks.size() < 2) return;
    auto next = after;
    next.turn = opponent(after.turn);
    const auto moves = Rules::legalMoves(next);
    bool king = false;
    bool rook = false;
    for (const auto& t : std::as_const(out.attacks)) {
        if (pieceKind(t.piece) == PieceKind::King) {
            if (!out.check) continue;
            king = true;
        } else {
            if (!std::any_of(moves.cbegin(), moves.cend(), [&](const UsiMove& m) {
                    return m.from == out.move.to && m.to == t.square;
                })) continue;
            if (pieceKind(t.piece) == PieceKind::Rook) rook = true;
        }
        out.fork.append(t.square);
    }
    if (out.fork.size() < 2) out.fork.clear();
    out.kingRookFork = king && rook;
}

// 飛車先の交換を実際に4手進める。相手がこの順を選ぶという予測ではない。
QStringList rookExchange(const Rules::Context& after, const MoveEffects& out)
{
    const Turn attacker = after.turn;
    const Turn defender = opponent(attacker);
    const int step = attacker == Turn::Black ? -1 : 1;
    for (const auto sq : out.gained) {
        const BoardSquare pawn{sq.file, sq.rank - step};
        const BoardSquare reply{sq.file, sq.rank + step};
        if (!pawn.isValid() || !reply.isValid() || after.pos.board[indexOf(sq)] != Piece::None
            || after.pos.board[indexOf(pawn)] != makePiece(attacker, PieceKind::Pawn)
            || after.pos.board[indexOf(reply)] != makePiece(defender, PieceKind::Pawn)) continue;
        auto pos = after;
        const UsiMove push{pawn, sq};
        const UsiMove take{reply, sq};
        if (!Rules::applyIfLegal(pos, push) || !Rules::applyIfLegal(pos, take)) continue;
        const auto rooks = Rules::legalMoves(pos);
        for (const auto& rook : rooks) {
            if (rook.to != sq || rook.from.file != sq.file
                || pos.pos.board[indexOf(rook.from)] != makePiece(attacker, PieceKind::Rook)) continue;
            auto end = pos;
            if (!Rules::applyIfLegal(end, rook)) continue;
            const auto answers = Rules::legalMoves(end);
            for (const auto& answer : answers) {
                if (answer.from == out.move.to && answer.to == sq)
                    return {push.toString(), take.toString(), rook.toString(), answer.toString()};
            }
        }
    }
    return {};
}

} // namespace

std::optional<MoveEffects> MoveEffects::analyze(const Position& before, const UsiMove& move)
{
    const auto oldBoard = Rules::load(before);
    auto newBoard = oldBoard;
    if (!move.isValid() || !Rules::applyIfLegal(newBoard, move)) return std::nullopt;
    MoveEffects out;
    out.move = move;
    out.captured = before.pieceAt(move.to);
    out.moved = newBoard.pos.board[indexOf(move.to)];
    out.evasion = Rules::checkCount(oldBoard) > 0;
    out.check = Rules::checkCount(newBoard) > 0;
    const auto replies = Rules::legalMoves(newBoard);
    out.mate = out.check && replies.isEmpty();
    out.canTakeMovedPiece = canMoveTo(replies, move.to);
    compareControl(oldBoard, newBoard, replies, out);
    findFork(newBoard, out);
    out.rookDefense = rookExchange(newBoard, out);
    return out;
}
