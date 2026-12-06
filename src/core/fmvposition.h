#ifndef FMVPOSITION_H
#define FMVPOSITION_H

/// @file fmvposition.h
/// @brief エンジン内部局面データ構造

#include <array>
#include <cstdint>

#include "fmvbitboard81.h"
#include "fmvtypes.h"

namespace fmv {

struct UndoState {
    Move move{};
    Piece movedPieceBefore = Piece::None;
    Piece capturedPiece = Piece::None;
    Square kingSquareBefore[2]{kInvalidSquare, kInvalidSquare};
};

class EnginePosition
{
public:
    static constexpr std::array<Piece, kSquareNb> emptyBoard() noexcept
    {
        std::array<Piece, kSquareNb> squares{};
        for (Piece& piece : squares) piece = Piece::None;
        return squares;
    }

    /// 盤面配列: board[rank*9+file] = 駒（None=空）。アプリの Position と同じ符号
    std::array<Piece, kSquareNb> board = emptyBoard();

    /// 全駒の占有ビットボード
    Bitboard81 occupied;

    /// 色別占有ビットボード [turnIndex(Turn)]
    Bitboard81 colorOcc[2]{};

    /// 色×駒種別の占有ビットボード [turnIndex(Turn)][PieceKind]
    Bitboard81 pieceOcc[2][kPieceKindCount]{};

    /// 玉の位置 [turnIndex(Turn)]
    Square kingSq[2]{kInvalidSquare, kInvalidSquare};

    /// 持ち駒配列 [turnIndex(Turn)][PieceKind (歩〜飛)]
    std::array<int, kDropKindCount> hand[2]{};

    void clear() noexcept;
    void rebuildBitboards() noexcept;

    [[nodiscard]] bool doMove(const Move& move, Turn side, UndoState& undo) noexcept;
    void undoMove(const UndoState& undo, Turn side) noexcept;
};

} // namespace fmv

#endif // FMVPOSITION_H
