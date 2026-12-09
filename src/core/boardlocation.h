#ifndef BOARDLOCATION_H
#define BOARDLOCATION_H

/// @file boardlocation.h
/// @brief 盤面上の位置（盤・先手駒台・後手駒台・駒箱）を表す型安全な値型

#include "shogitypes.h"
#include "usimove.h"

#include <QMetaType>

/**
 * @brief 盤上マス・両駒台・駒箱を区別して表す位置型
 *
 * 疑似座標（file=10/11/12）のマジックナンバーを内部ロジックから排し、
 * 領域（Zone）と必要なペイロード（盤上なら BoardSquare、駒台・駒箱なら駒種 Piece）を
 * 型で表現する。MCP/自動化 API の file=10/11/12 形式との相互変換は BoardCoordinates に隔離する。
 */
struct BoardLocation {
    enum class Zone {
        None,
        Board,
        BlackStand,
        WhiteStand,
        PieceBox
    };

    Zone zone = Zone::None;
    BoardSquare square;
    Piece piece = Piece::None;

    static constexpr BoardLocation none() { return {}; }

    static constexpr BoardLocation board(int file, int rank)
    {
        return board(BoardSquare{file, rank});
    }

    static constexpr BoardLocation board(BoardSquare sq)
    {
        if (!sq.isValid()) return {};
        return {Zone::Board, sq, Piece::None};
    }

    static constexpr BoardLocation stand(Turn side, Piece p)
    {
        const Piece base = demote(p);
        if (base == Piece::None) return {};
        const Piece sided = side == Turn::Black ? toBlack(base) : toWhite(base);
        return {side == Turn::Black ? Zone::BlackStand : Zone::WhiteStand, {}, sided};
    }

    static constexpr BoardLocation stand(Piece p)
    {
        const Piece base = demote(p);
        if (base == Piece::None) return {};
        return stand(pieceSide(base), base);
    }

    static constexpr BoardLocation pieceBox(Piece p)
    {
        const Piece base = toBlack(demote(p));
        if (base == Piece::None) return {};
        return {Zone::PieceBox, {}, base};
    }

    constexpr bool isValid() const
    {
        switch (zone) {
        case Zone::None: return false;
        case Zone::Board: return square.isValid();
        case Zone::BlackStand:
        case Zone::WhiteStand:
        case Zone::PieceBox: return piece != Piece::None;
        }
        return false;
    }

    constexpr bool isBoard() const { return zone == Zone::Board && square.isValid(); }
    constexpr bool isStand() const { return (zone == Zone::BlackStand || zone == Zone::WhiteStand) && piece != Piece::None; }
    constexpr bool isStand(Turn side) const
    {
        return (side == Turn::Black ? zone == Zone::BlackStand : zone == Zone::WhiteStand) && piece != Piece::None;
    }
    constexpr bool isPieceBox() const { return zone == Zone::PieceBox && piece != Piece::None; }
    constexpr bool isOffBoard() const { return isStand() || isPieceBox(); }

    constexpr Turn standSide() const
    {
        return zone == Zone::WhiteStand ? Turn::White : Turn::Black;
    }

    constexpr bool operator==(const BoardLocation& other) const
    {
        return zone == other.zone && square == other.square && piece == other.piece;
    }

    constexpr bool operator!=(const BoardLocation& other) const { return !(*this == other); }
};

Q_DECLARE_METATYPE(BoardLocation)

#endif // BOARDLOCATION_H
