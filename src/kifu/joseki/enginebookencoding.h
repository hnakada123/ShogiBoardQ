#ifndef ENGINEBOOKENCODING_H
#define ENGINEBOOKENCODING_H

/// @file enginebookencoding.h
/// @brief やねうら王・Apery 系の定跡形式が共有する筋優先マス番号と駒番号（B=5, R=6, G=7）の変換

#include "shogitypes.h"
#include "usimove.h"

#include <array>
#include <cstdint>

namespace EngineBookEncoding {

inline constexpr int kSquareCount = 81;

/// やねうら王 / Apery の生駒番号（B=5, R=6, G=7 の順。ShogiBoardQ の PieceKind とは金・角・飛の順が異なる）
enum PieceType : std::uint8_t {
    NoPiece = 0,
    Pawn = 1,
    Lance = 2,
    Knight = 3,
    Silver = 4,
    Bishop = 5,
    Rook = 6,
    Gold = 7,
    King = 8,
};

/// 駒種ごとの標準将棋枚数上限（添字は PieceType 0..7）
inline constexpr std::array<int, 8> kPieceLimits = {0, 18, 4, 4, 4, 2, 2, 4};

/// 手駒・駒箱の出力順（Apery / cshogi / やねうら王 sfen_packer.cpp の歩香桂銀金角飛順）
inline constexpr std::array<PieceType, 7> kHandOrder = {
    Pawn, Lance, Knight, Silver, Gold, Bishop, Rook,
};

/// 打ち駒文字（添字 0..6 が PieceType 1..7 に対応）
inline constexpr char kDropLetters[7] = {'P', 'L', 'N', 'S', 'B', 'R', 'G'};

/// PieceType (1..8) → SFEN 大文字駒文字
inline constexpr char kUpperLetters[] = " PLNSBRGK";

/// 筋優先マス番号（0..80: SQ_11=0, SQ_12=1, ..., SQ_99=80）
constexpr int fileMajorSquare(int file, int rank) noexcept
{
    return (file - 1) * 9 + (rank - 1);
}

constexpr int fileMajorSquare(BoardSquare square) noexcept
{
    return fileMajorSquare(square.file, square.rank);
}

/// 筋優先マス番号（0..80）→ BoardSquare
constexpr BoardSquare fromFileMajorSquare(int sq) noexcept
{
    return BoardSquare{sq / 9 + 1, sq % 9 + 1};
}

/// ShogiBoardQ の PieceKind → やねうら王 / Apery の生駒番号（1..8）
constexpr PieceType pieceKindToEngineType(PieceKind kind) noexcept
{
    switch (kind) {
    case PieceKind::Pawn:
    case PieceKind::ProPawn: return Pawn;
    case PieceKind::Lance:
    case PieceKind::ProLance: return Lance;
    case PieceKind::Knight:
    case PieceKind::ProKnight: return Knight;
    case PieceKind::Silver:
    case PieceKind::ProSilver: return Silver;
    case PieceKind::Gold: return Gold;
    case PieceKind::Bishop:
    case PieceKind::Horse: return Bishop;
    case PieceKind::Rook:
    case PieceKind::Dragon: return Rook;
    case PieceKind::King: return King;
    }
    return NoPiece;
}

/// やねうら王 / Apery の生駒番号＋成りフラグ → ShogiBoardQ の PieceKind
constexpr PieceKind engineTypeToPieceKind(PieceType pt, bool promoted) noexcept
{
    switch (pt) {
    case Pawn: return promoted ? PieceKind::ProPawn : PieceKind::Pawn;
    case Lance: return promoted ? PieceKind::ProLance : PieceKind::Lance;
    case Knight: return promoted ? PieceKind::ProKnight : PieceKind::Knight;
    case Silver: return promoted ? PieceKind::ProSilver : PieceKind::Silver;
    case Bishop: return promoted ? PieceKind::Horse : PieceKind::Bishop;
    case Rook: return promoted ? PieceKind::Dragon : PieceKind::Rook;
    case Gold: return PieceKind::Gold;
    case King: return PieceKind::King;
    case NoPiece: break;
    }
    return PieceKind::Pawn;
}

/// ShogiBoardQ の PieceKind → Apery 盤上駒番号（1..14。成駒は生駒番号 + 8）
constexpr int pieceKindToAperyBoardIndex(PieceKind kind) noexcept
{
    const int base = static_cast<int>(pieceKindToEngineType(kind));
    if (base == 0) return 0;
    const bool promoted = (kind >= PieceKind::ProPawn);
    return promoted ? (base + 8) : base;
}

/// ShogiBoardQ の Piece → Apery 盤上駒番号（0=空, 1..14=先手駒, 17..30=後手駒）
constexpr int pieceToAperyBoardIndex(Piece piece) noexcept
{
    if (piece == Piece::None) return 0;
    return pieceKindToAperyBoardIndex(pieceKind(piece)) + (isWhitePiece(piece) ? 16 : 0);
}

/// 大文字打ち駒 ASCII 文字（P/L/N/S/B/R/G）→ PieceType（1..7。不正文字は NoPiece）
constexpr PieceType dropLetterToEngineType(char ch) noexcept
{
    switch (ch) {
    case 'P': return Pawn;
    case 'L': return Lance;
    case 'N': return Knight;
    case 'S': return Silver;
    case 'B': return Bishop;
    case 'R': return Rook;
    case 'G': return Gold;
    default: return NoPiece;
    }
}

} // namespace EngineBookEncoding

#endif // ENGINEBOOKENCODING_H
