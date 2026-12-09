/// @file fmvlegalcore.cpp
/// @brief 合法手判定コアの実装（合法性判定）

#include "fmvlegalcore.h"

#include "fmvattacks.h"
#include "fmvlegalcore_internal.h"

namespace fmv {

using detail::givesDirectPawnCheck;
using detail::isDeadSquare;
using detail::isPromotionZone;

// ---- LegalCore public ----

LegalMoveStatus LegalCore::checkMove(const EnginePosition& pos, Turn side, const Move& candidate)
{
    return LegalMoveStatus(isLegalMove(pos, side, candidate), false);
}

LegalMoveStatus LegalCore::checkMoveVariants(const EnginePosition& pos, Turn side, const Move& candidate)
{
    if (candidate.to >= kSquareNb) {
        return {};
    }

    Move probe = candidate;
    const int toRank = squareRank(probe.to);
    // 強制成りでは成った手を、それ以外では不成の手を代表として検証する。
    probe.promote = probe.kind == MoveKind::Board && isDeadSquare(side, probe.piece, toRank);
    if (!isLegalMove(pos, side, probe)) {
        return {};
    }

    // 成り・不成で占有マス、敵駒、自玉の位置は同じなので、自玉の安全確認は共有できる。
    // 駒打ちは成れず、打ち歩詰めも上の通常の合法性判定で確認済み。
    const bool canPromote = probe.kind == MoveKind::Board && isPromotableKind(probe.piece)
                            && (isPromotionZone(side, squareRank(probe.from))
                                || isPromotionZone(side, toRank));
    return LegalMoveStatus(!probe.promote, canPromote);
}

int LegalCore::countChecksToKing(const EnginePosition& pos, Turn side)
{
    const Square king = pos.kingSq[turnIndex(side)];
    if (king == kInvalidSquare) {
        return 0;
    }
    return attackersTo(pos, king, opponent(side)).count();
}

bool LegalCore::isLegalMove(const EnginePosition& pos, Turn side, const Move& m)
{
    return isPseudoLegal(pos, side, m) && isPseudoLegalMoveLegal(pos, side, m);
}

bool LegalCore::isPseudoLegalMoveLegal(const EnginePosition& pos, Turn side, const Move& m)
{
    if (leavesOwnKingInCheck(pos, side, m)) {
        return false;
    }
    if (m.kind == MoveKind::Drop && m.piece == PieceKind::Pawn) {
        return !isPawnDropMate(pos, side, m.to);
    }
    return true;
}

bool LegalCore::tryApplyLegalMove(EnginePosition& pos, Turn side, const Move& m, UndoState& undo)
{
    if (!isLegalMove(pos, side, m)) {
        return false;
    }
    return pos.doMove(m, side, undo);
}

void LegalCore::undoAppliedMove(EnginePosition& pos, Turn side, const UndoState& undo)
{
    pos.undoMove(undo, side);
}

// ---- LegalCore private ----

bool LegalCore::isPseudoLegal(const EnginePosition& pos, Turn side, const Move& m)
{
    const std::size_t ci = turnIndex(side);

    if (m.to >= kSquareNb) {
        return false;
    }

    // 移動先に味方駒があれば不可
    if (pos.colorOcc[ci].test(m.to)) {
        return false;
    }

    const int toRank = squareRank(m.to);
    const int toFile = squareFile(m.to);

    if (m.kind == MoveKind::Drop) {
        if (m.promote) {
            return false;
        }
        // 空きマスのみ
        if (pos.occupied.test(m.to)) {
            return false;
        }

        // 持ち駒があるか
        if (!isDropKind(m.piece) || pos.hand[ci][static_cast<std::size_t>(m.piece)] <= 0) {
            return false;
        }

        // 二歩
        if (m.piece == PieceKind::Pawn && detail::hasPawnOnFile(pos, side, toFile)) {
            return false;
        }

        // 行き所なし
        if (isDeadSquare(side, m.piece, toRank)) {
            return false;
        }

        return true;
    }

    // 盤上移動
    if (m.from >= kSquareNb) {
        return false;
    }

    // from に自分の駒があるか
    const Piece fromPiece = pos.board[m.from];
    if (fromPiece == Piece::None || !pos.colorOcc[ci].test(m.from)) {
        return false;
    }

    // 駒種チェック
    if (pieceKind(fromPiece) != m.piece) {
        return false;
    }

    if (!pieceAttacksSquare(pos, side, m.piece, m.from, m.to)) {
        return false;
    }

    const int fromRank = squareRank(m.from);
    // 成り可否チェック
    if (m.promote) {
        return isPromotableKind(m.piece)
               && (isPromotionZone(side, fromRank) || isPromotionZone(side, toRank));
    }

    // 強制成り
    if (isDeadSquare(side, m.piece, toRank)) {
        return false;
    }

    return true;
}

bool LegalCore::leavesOwnKingInCheck(const EnginePosition& pos, Turn side, const Move& m)
{
    const Square king = pos.kingSq[turnIndex(side)];
    if (king == kInvalidSquare) {
        return false;
    }

    Bitboard81 occAfter = pos.occupied;
    occAfter.set(m.to);
    if (m.kind == MoveKind::Drop) {
        return isSquareAttacked(pos, king, opponent(side), occAfter, kInvalidSquare);
    }

    occAfter.clear(m.from);
    const Square newKing = (m.piece == PieceKind::King) ? m.to : king;
    return isSquareAttacked(pos, newKing, opponent(side), occAfter, m.to);
}

bool LegalCore::isPawnDropMate(const EnginePosition& pos, Turn side, Square pawnSq)
{
    Move drop;
    drop.kind = MoveKind::Drop;
    drop.to = pawnSq;
    drop.piece = PieceKind::Pawn;
    if (!givesDirectPawnCheck(pos, side, drop)) {
        return false;
    }

    const Turn opp = opponent(side);
    const std::size_t oi = turnIndex(opp);
    const Square oppKing = pos.kingSq[oi];

    Bitboard81 occAfterDrop = pos.occupied;
    occAfterDrop.set(pawnSq);

    // 1. 相手玉以外の相手駒で打った歩を取れるか（ピンされていなければ可）
    Bitboard81 defenders = attackersTo(pos, pawnSq, opp);
    defenders.clear(oppKing);
    while (defenders.any()) {
        const Square from = defenders.popFirst();
        Bitboard81 occAfterCap = occAfterDrop;
        occAfterCap.clear(from);
        if (!isSquareAttacked(pos, oppKing, side, occAfterCap, kInvalidSquare)) {
            return false;
        }
    }

    // 2. 相手玉が打った歩を取るか隣接マスへ逃げられるか
    Bitboard81 kingTargets = kingStepTargets(oppKing) & ~pos.colorOcc[oi];
    while (kingTargets.any()) {
        const Square esc = kingTargets.popFirst();
        Bitboard81 occAfterKing = occAfterDrop;
        occAfterKing.clear(oppKing);
        occAfterKing.set(esc);
        if (!isSquareAttacked(pos, esc, side, occAfterKing, esc)) {
            return false;
        }
    }

    return true;
}

} // namespace fmv
