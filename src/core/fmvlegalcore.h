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
    static LegalMoveStatus checkMove(const EnginePosition& pos, Turn side, const Move& candidate);
    /// candidate.promote によらず成り・不成の可否をまとめて判定する（局面非破壊）。
    static LegalMoveStatus checkMoveVariants(const EnginePosition& pos, Turn side, const Move& candidate);
    static int countLegalMoves(const EnginePosition& pos, Turn side);
    static bool hasAnyLegalMove(const EnginePosition& pos, Turn side);
    static int countChecksToKing(const EnginePosition& pos, Turn side);

    /// 局面非破壊の合法性判定（疑似合法性・自玉の安全・打ち歩詰めを含む）
    static bool isLegalMove(const EnginePosition& pos, Turn side, const Move& m);
    /// 既に疑似合法と分かっている手に対する非破壊の合法性判定（自玉の安全・打ち歩詰めのみ）
    static bool isPseudoLegalMoveLegal(const EnginePosition& pos, Turn side, const Move& m);

    [[nodiscard]] static bool tryApplyLegalMove(EnginePosition& pos, Turn side, const Move& m, UndoState& undo);
    static void undoAppliedMove(EnginePosition& pos, Turn side, const UndoState& undo);

    // Perft・一覧用: 全合法手生成
    static void generateLegalMoves(const EnginePosition& pos, Turn side, MoveList& out);

    /// 駒1枚の疑似合法手（自玉の安全・行き所のない駒は見ない。反則手を含む棋譜の候補用）
    static void generatePiecePseudoMoves(const EnginePosition& pos, Turn side, Square from, PieceKind pt, MoveList& out);

    /// 歩打ち（疑似合法前提）が打ち歩詰めになるか（局面非破壊）
    static bool isPawnDropMate(const EnginePosition& pos, Turn side, Square pawnSq);

private:
    static bool isPseudoLegal(const EnginePosition& pos, Turn side, const Move& m);
    static bool leavesOwnKingInCheck(const EnginePosition& pos, Turn side, const Move& m);
};

} // namespace fmv

#endif // FMVLEGALCORE_H
