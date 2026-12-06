#ifndef FMVLEGALCORE_H
#define FMVLEGALCORE_H

/// @file fmvlegalcore.h
/// @brief 合法手判定コア（ステートレス）

#include "fmvposition.h"
#include "fmvtypes.h"
#include "legalmovestatus.h"

namespace fmv {

class LegalCore
{
public:
    static LegalMoveStatus checkMove(EnginePosition& pos, Turn side, const Move& candidate);
    /// candidate.promote によらず成り・不成の可否をまとめて判定し、局面を元に戻す。
    static LegalMoveStatus checkMoveVariants(EnginePosition& pos, Turn side, const Move& candidate);
    static int countLegalMoves(EnginePosition& pos, Turn side);
    static int countChecksToKing(const EnginePosition& pos, Turn side);

    [[nodiscard]] static bool tryApplyLegalMove(EnginePosition& pos, Turn side, const Move& m, UndoState& undo);
    static void undoAppliedMove(EnginePosition& pos, Turn side, const UndoState& undo);

    // Perft・一覧用: 全合法手生成
    static void generateLegalMoves(EnginePosition& pos, Turn side, MoveList& out);

    /// 駒1枚の疑似合法手（自玉の安全・行き所のない駒は見ない。反則手を含む棋譜の候補用）
    static void generatePiecePseudoMoves(const EnginePosition& pos, Turn side, Square from, PieceKind pt, MoveList& out);

private:
    static bool isPseudoLegal(const EnginePosition& pos, Turn side, const Move& m);
    static bool ownKingInCheck(const EnginePosition& pos, Turn side);
    static bool isLegalAfterDoUndo(EnginePosition& pos, Turn side, const Move& m);

    static void generateEvasionMoves(const EnginePosition& pos, Turn side, MoveList& out);
    static void generateNonEvasionMoves(const EnginePosition& pos, Turn side, MoveList& out);
    static void generateDropMoves(const EnginePosition& pos, Turn side, MoveList& out);

    static bool isPawnDropMate(EnginePosition& pos, Turn side, const Move& m);
    static bool hasAnyLegalMove(EnginePosition& pos, Turn side);
};

} // namespace fmv

#endif // FMVLEGALCORE_H
