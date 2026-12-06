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

LegalMoveStatus LegalCore::checkMove(EnginePosition& pos, Turn side, const Move& candidate)
{
    const bool ok = isLegalAfterDoUndo(pos, side, candidate);
    return LegalMoveStatus(ok, false);
}

LegalMoveStatus LegalCore::checkMoveVariants(EnginePosition& pos, Turn side, const Move& candidate)
{
    if (candidate.to >= kSquareNb) {
        return {};
    }

    Move probe = candidate;
    const int toRank = squareRank(probe.to);
    // 強制成りでは成った手を、それ以外では不成の手を代表として検証する。
    probe.promote = probe.kind == MoveKind::Board && isDeadSquare(side, probe.piece, toRank);
    if (!isLegalAfterDoUndo(pos, side, probe)) {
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

bool LegalCore::tryApplyLegalMove(EnginePosition& pos, Turn side, const Move& m, UndoState& undo)
{
    if (!isPseudoLegal(pos, side, m)) {
        return false;
    }
    if (!pos.doMove(m, side, undo)) {
        return false;
    }
    if (ownKingInCheck(pos, side) || isPawnDropMate(pos, side, m)) {
        pos.undoMove(undo, side);
        return false;
    }
    return true;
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

bool LegalCore::ownKingInCheck(const EnginePosition& pos, Turn side)
{
    const Square king = pos.kingSq[turnIndex(side)];
    if (king == kInvalidSquare) {
        return false;
    }
    return isSquareAttacked(pos, king, opponent(side));
}

bool LegalCore::isLegalAfterDoUndo(EnginePosition& pos, Turn side, const Move& m)
{
    UndoState undo;
    if (!tryApplyLegalMove(pos, side, m, undo)) {
        return false;
    }
    pos.undoMove(undo, side);
    return true;
}

bool LegalCore::isPawnDropMate(EnginePosition& pos, Turn side, const Move& m)
{
    if (m.kind != MoveKind::Drop || m.piece != PieceKind::Pawn) {
        return false;
    }

    // doMoveした後の状態で呼ばれる想定
    if (!givesDirectPawnCheck(pos, side, m)) {
        return false;
    }

    // 歩の直接王手は合駒で防げないため、応手に駒打ちはなく、この判定は再帰しない。
    return !hasAnyLegalMove(pos, opponent(side));
}

} // namespace fmv
