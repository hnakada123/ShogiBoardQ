/// @file fmvconverter.cpp
/// @brief Position / UsiMove ←→ エンジン内部型の境界変換

#include "fmvconverter.h"

#include "piecerules.h"
#include "shogiposition.h"

namespace fmv {

bool Converter::toEnginePosition(EnginePosition& out, const Position& position)
{
    out.clear();

    // 盤は同じ符号・同じ並び（[段 * 9 + 筋]、どちらも0始まり）
    out.board = position.squares();

    // 持ち駒（歩〜飛の7種）
    for (const Turn side : {Turn::Black, Turn::White}) {
        const std::size_t ci = turnIndex(side);
        for (int ht = 0; ht < kDropKindCount; ++ht) {
            const Piece piece = makePiece(side, static_cast<PieceKind>(ht));
            out.hand[ci][static_cast<std::size_t>(ht)] = position.handCount(piece);
        }
    }

    // ビットボード構築
    out.rebuildBitboards();
    return true;
}

bool Converter::toEngineMove(ConvertedMove& out,
                             Turn turn,
                             const EnginePosition& pos,
                             const UsiMove& move)
{
    out = {};
    if (!move.to.isValid()) {
        return false;
    }
    const Square toSq = toSquare(move.to.file - 1, move.to.rank - 1);

    if (move.isDrop()) {
        const PieceKind kind = pieceKind(move.drop);
        if (!isDropKind(kind)) {
            return false;
        }
        if (pos.hand[turnIndex(turn)][static_cast<std::size_t>(kind)] <= 0) {
            return false;
        }
        out.nonPromote.kind = MoveKind::Drop;
        out.nonPromote.from = kInvalidSquare;
        out.nonPromote.to = toSq;
        out.nonPromote.piece = kind;
        out.nonPromote.promote = false;
        out.hasPromoteVariant = false;
        return true;
    }

    // 盤上移動
    if (!move.from.isValid()) {
        return false;
    }
    const Square fromSq = toSquare(move.from.file - 1, move.from.rank - 1);

    // 盤上の駒から実体を取得
    const Piece boardPiece = pos.board[fromSq];
    if (boardPiece == Piece::None || pieceSide(boardPiece) != turn) {
        return false;
    }
    const PieceKind kind = pieceKind(boardPiece);

    out.nonPromote.kind = MoveKind::Board;
    out.nonPromote.from = fromSq;
    out.nonPromote.to = toSq;
    out.nonPromote.piece = kind;
    out.nonPromote.promote = false;

    // 成りバリアント
    if (PieceRules::couldPromote(boardPiece, move.from.rank, move.to.rank)) {
        out.promote = out.nonPromote;
        out.promote.promote = true;
        // piece は元の駒種のまま（成りフラグで区別）
        out.hasPromoteVariant = true;
    }

    return true;
}

UsiMove Converter::toUsiMove(const Move& m)
{
    UsiMove move;
    move.to = BoardSquare{squareFile(m.to) + 1, squareRank(m.to) + 1};
    if (m.kind == MoveKind::Drop) {
        move.drop = makePiece(Turn::Black, m.piece);
        return move;
    }
    move.from = BoardSquare{squareFile(m.from) + 1, squareRank(m.from) + 1};
    move.promote = m.promote;
    return move;
}

} // namespace fmv
