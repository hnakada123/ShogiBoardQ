#ifndef BOARDCOORDINATES_H
#define BOARDCOORDINATES_H

/// @file boardcoordinates.h
/// @brief BoardLocation と盤面表示の座標（1始まり、駒台は筋10・11、駒箱は筋12）・USI の指し手との対応

#include <QPoint>

#include "boardconstants.h"
#include "boardlocation.h"
#include "shogiposition.h"
#include "shogitypes.h"
#include "usimove.h"

/**
 * @brief 盤面表示・自動化 API の疑似座標（file=10/11/12）と型安全な BoardLocation の変換境界
 *
 * 盤上は筋・段とも1〜9。駒台は筋 10（先手）・11（後手）で、段が駒の並びを表す
 * （先手は歩1・香2・桂3・銀4・金5・角6・飛7・玉8、後手は玉2・飛3・角4・金5・銀6・桂7・香8・歩9）。
 * 駒箱（筋12）は先手の駒台と同じ並び。この対応はここだけで決める。
 */
namespace BoardCoordinates {

/// 駒台・駒箱の座標にある駒（並びに無い段は None）
inline Piece standPieceAt(int file, int rank)
{
    if (file == BoardConstants::kBlackStandFile || file == BoardConstants::kPieceBoxFile) {
        switch (rank) {
        case 1: return Piece::BlackPawn;
        case 2: return Piece::BlackLance;
        case 3: return Piece::BlackKnight;
        case 4: return Piece::BlackSilver;
        case 5: return Piece::BlackGold;
        case 6: return Piece::BlackBishop;
        case 7: return Piece::BlackRook;
        case 8: return Piece::BlackKing;
        default: return Piece::None;
        }
    }
    if (file == BoardConstants::kWhiteStandFile) {
        switch (rank) {
        case 2: return Piece::WhiteKing;
        case 3: return Piece::WhiteRook;
        case 4: return Piece::WhiteBishop;
        case 5: return Piece::WhiteGold;
        case 6: return Piece::WhiteSilver;
        case 7: return Piece::WhiteKnight;
        case 8: return Piece::WhiteLance;
        case 9: return Piece::WhitePawn;
        default: return Piece::None;
        }
    }
    return Piece::None;
}

/// 駒箱の段（1〜8）に対応する駒（先手生駒。範囲外は None）
inline Piece pieceBoxPieceAt(int rank)
{
    return standPieceAt(BoardConstants::kPieceBoxFile, rank);
}

/// 駒箱内の段番号（1〜8。該当しなければ 0）
inline int pieceBoxRankOf(Piece piece)
{
    const Piece base = toBlack(demote(piece));
    for (int rank = 1; rank <= 8; ++rank) {
        if (pieceBoxPieceAt(rank) == base) return rank;
    }
    return 0;
}

/// 駒台の座標（成駒は生駒の位置）。駒台に置けない駒は QPoint()
inline QPoint standSquareOf(Piece piece)
{
    const Piece base = demote(piece);
    const bool black = isBlackPiece(base);
    const int file = black ? BoardConstants::kBlackStandFile : BoardConstants::kWhiteStandFile;
    for (int rank = 1; rank <= 9; ++rank) {
        if (standPieceAt(file, rank) == base) return QPoint(file, rank);
    }
    return QPoint();
}

/// 表示・自動化 API の疑似座標 (file, rank) を型安全な BoardLocation へ変換する
inline BoardLocation locationFromSquare(int file, int rank)
{
    if (file >= 1 && file <= BoardConstants::kBoardSize) {
        return BoardLocation::board(file, rank);
    }
    if (file == BoardConstants::kBlackStandFile) {
        return BoardLocation::stand(Turn::Black, standPieceAt(file, rank));
    }
    if (file == BoardConstants::kWhiteStandFile) {
        return BoardLocation::stand(Turn::White, standPieceAt(file, rank));
    }
    if (file == BoardConstants::kPieceBoxFile) {
        return BoardLocation::pieceBox(standPieceAt(file, rank));
    }
    return BoardLocation::none();
}

inline BoardLocation locationFromSquare(const QPoint& pt)
{
    return locationFromSquare(pt.x(), pt.y());
}

/// 型安全な BoardLocation を表示・自動化 API の疑似座標へ変換する
inline QPoint squareFromLocation(const BoardLocation& loc)
{
    switch (loc.zone) {
    case BoardLocation::Zone::None: return QPoint();
    case BoardLocation::Zone::Board: return QPoint(loc.square.file, loc.square.rank);
    case BoardLocation::Zone::BlackStand:
    case BoardLocation::Zone::WhiteStand: return standSquareOf(loc.piece);
    case BoardLocation::Zone::PieceBox: {
        const int rank = pieceBoxRankOf(loc.piece);
        return rank > 0 ? QPoint(BoardConstants::kPieceBoxFile, rank) : QPoint();
    }
    }
    return QPoint();
}

/// 位置にある駒（盤上はマスの駒、駒台・駒箱はそのセルに置く駒種。無効なら None）
inline Piece pieceAt(const Position& position, const BoardLocation& loc)
{
    if (loc.isBoard()) return position.pieceAt(loc.square);
    if (loc.isOffBoard()) return loc.piece;
    return Piece::None;
}

/// 表示の座標の駒（盤上はマスの駒、駒台・駒箱はそのセルに置く駒の種類。範囲外は None）
inline Piece pieceAt(const Position& position, int file, int rank)
{
    return pieceAt(position, locationFromSquare(file, rank));
}

/// 指定位置の駒台・駒箱に在庫が1枚以上あるか（盤上は常に true）
inline bool isAvailable(const Position& position, const BoardLocation& loc)
{
    if (loc.isPieceBox()) return position.pieceBox().value(toBlack(demote(loc.piece)), 0) > 0;
    if (loc.isStand()) return position.handCount(loc.piece) > 0;
    return loc.isBoard();
}

/// 駒台・駒箱の座標 file に source の駒が1枚以上あるか（盤上の筋は常に true。駒箱は盤と駒台に無い駒）
inline bool isAvailable(const Position& position, Piece source, int file)
{
    if (file == BoardConstants::kPieceBoxFile) return isAvailable(position, BoardLocation::pieceBox(source));
    if (file == BoardConstants::kBlackStandFile) return isAvailable(position, BoardLocation::stand(Turn::Black, source));
    if (file == BoardConstants::kWhiteStandFile) return isAvailable(position, BoardLocation::stand(Turn::White, source));
    return true;
}

/// 指し手の移動元（駒打ちは指す側の駒台）
inline BoardLocation fromLocation(const UsiMove& move, Turn mover)
{
    if (move.isDrop()) return BoardLocation::stand(mover, move.dropPieceFor(mover));
    return BoardLocation::board(move.from);
}

/// 指し手の移動先
inline BoardLocation toLocation(const UsiMove& move)
{
    return BoardLocation::board(move.to);
}

/// 指し手の移動元の表示座標（駒打ちは指す側の駒台）
inline QPoint fromSquare(const UsiMove& move, Turn mover)
{
    return squareFromLocation(fromLocation(move, mover));
}

/// 指し手の移動先の表示座標
inline QPoint toSquare(const UsiMove& move)
{
    return squareFromLocation(toLocation(move));
}

/// 型安全な移動元・移動先（盤上の移動・駒台からの駒打ち）を USI の指し手にする
inline std::optional<UsiMove> usiMoveFromLocations(const BoardLocation& from, const BoardLocation& to, bool promote)
{
    if (!to.isBoard()) return std::nullopt;
    UsiMove move;
    move.to = to.square;
    if (from.isBoard()) {
        move.from = from.square;
        move.promote = promote;
    } else if (from.isStand()) {
        move.drop = toBlack(from.piece);
    } else {
        return std::nullopt;
    }
    if (!move.isValid()) return std::nullopt;
    return move;
}

/// 表示座標の操作（盤上の移動・駒台からの駒打ち）を USI の指し手にする。盤外・駒台への移動は nullopt
inline std::optional<UsiMove> usiMoveFromSquares(const QPoint& from, const QPoint& to, bool promote)
{
    return usiMoveFromLocations(locationFromSquare(from), locationFromSquare(to), promote);
}

} // namespace BoardCoordinates

#endif // BOARDCOORDINATES_H
