/// @file sbkmove.cpp
/// @brief ShogiGUI 定跡形式（.sbk）の 32bit 指し手（SBookMove.Move）の変換実装

#include "sbkmove.h"

#include "piecerules.h"

namespace {

constexpr std::uint32_t kFromRankShift = 0;
constexpr std::uint32_t kFromFileShift = 4;
constexpr std::uint32_t kToRankShift = 8;
constexpr std::uint32_t kToFileShift = 12;
constexpr std::uint32_t kPromotionBit = 1u << 19;
constexpr std::uint32_t kCaptureShift = 20;
constexpr std::uint32_t kPieceShift = 24;
constexpr std::uint32_t kWhitePieceFlag = 0x10u;
constexpr std::uint32_t kWhiteTurnBit = 1u << 31;

/// PieceKind（色なし）を .sbk の 4bit 駒番号（1..12, 14, 15）へ変換する
std::uint32_t pieceKindToSbkIndex(PieceKind kind)
{
    switch (kind) {
    case PieceKind::Pawn: return 1u;
    case PieceKind::Lance: return 2u;
    case PieceKind::Knight: return 3u;
    case PieceKind::Silver: return 4u;
    case PieceKind::Gold: return 5u;
    case PieceKind::Bishop: return 6u;
    case PieceKind::Rook: return 7u;
    case PieceKind::King: return 8u;
    case PieceKind::ProPawn: return 9u;
    case PieceKind::ProLance: return 10u;
    case PieceKind::ProKnight: return 11u;
    case PieceKind::ProSilver: return 12u;
    case PieceKind::Horse: return 14u;
    case PieceKind::Dragon: return 15u;
    }
    return 0u;
}

/// .sbk の 4bit 駒番号を PieceKind（色なし）へ変換する
std::optional<PieceKind> sbkIndexToPieceKind(std::uint32_t index)
{
    switch (index) {
    case 1u: return PieceKind::Pawn;
    case 2u: return PieceKind::Lance;
    case 3u: return PieceKind::Knight;
    case 4u: return PieceKind::Silver;
    case 5u: return PieceKind::Gold;
    case 6u: return PieceKind::Bishop;
    case 7u: return PieceKind::Rook;
    case 8u: return PieceKind::King;
    case 9u: return PieceKind::ProPawn;
    case 10u: return PieceKind::ProLance;
    case 11u: return PieceKind::ProKnight;
    case 12u: return PieceKind::ProSilver;
    case 14u: return PieceKind::Horse;
    case 15u: return PieceKind::Dragon;
    default: return std::nullopt;
    }
}

} // namespace

namespace SbkMove {

std::optional<std::int32_t> encode(const Position &position, const UsiMove &move)
{
    if (!move.isValid()) return std::nullopt;

    const Turn side = position.sideToMove();
    const std::uint32_t colorBits = (side == Turn::White) ? kWhiteTurnBit : 0u;
    const std::uint32_t whitePieceBit = (side == Turn::White) ? kWhitePieceFlag : 0u;
    const std::uint32_t toFile = static_cast<std::uint32_t>(move.to.file);
    const std::uint32_t toRank = static_cast<std::uint32_t>(move.to.rank);

    if (move.isDrop()) {
        if (move.promote) return std::nullopt;
        const PieceKind dropKind = pieceKind(move.drop);
        if (!isDropKind(dropKind)) return std::nullopt;
        const Piece dropPiece = move.dropPieceFor(side);
        if (position.pieceAt(move.to) != Piece::None) return std::nullopt;
        if (PieceRules::isDeadSquare(dropPiece, move.to.rank)) return std::nullopt;

        const std::uint32_t pieceBits = pieceKindToSbkIndex(dropKind) | whitePieceBit;
        const std::uint32_t raw = colorBits
                                  | (pieceBits << kPieceShift)
                                  | (toFile << kToFileShift)
                                  | (toRank << kToRankShift);
        return static_cast<std::int32_t>(raw);
    }

    const Piece moving = position.pieceAt(move.from);
    if (moving == Piece::None || pieceSide(moving) != side) return std::nullopt;

    const Piece captured = position.pieceAt(move.to);
    if (captured != Piece::None && pieceSide(captured) == side) return std::nullopt;

    if (move.promote && !isPromotable(moving)) return std::nullopt;

    const std::uint32_t fromFile = static_cast<std::uint32_t>(move.from.file);
    const std::uint32_t fromRank = static_cast<std::uint32_t>(move.from.rank);
    const std::uint32_t pieceBits = pieceKindToSbkIndex(pieceKind(moving)) | whitePieceBit;
    const std::uint32_t captureBits =
        (captured == Piece::None) ? 0u : pieceKindToSbkIndex(pieceKind(captured));

    std::uint32_t raw = colorBits
                        | (pieceBits << kPieceShift)
                        | (captureBits << kCaptureShift)
                        | (toFile << kToFileShift)
                        | (toRank << kToRankShift)
                        | (fromFile << kFromFileShift)
                        | (fromRank << kFromRankShift);
    if (move.promote) raw |= kPromotionBit;
    return static_cast<std::int32_t>(raw);
}

std::optional<UsiMove> decode(std::int32_t rawMove, Turn expectedSide)
{
    const std::uint32_t bits = static_cast<std::uint32_t>(rawMove);
    const int fromRank = static_cast<int>((bits >> kFromRankShift) & 0xFu);
    const int fromFile = static_cast<int>((bits >> kFromFileShift) & 0xFu);
    const int toRank = static_cast<int>((bits >> kToRankShift) & 0xFu);
    const int toFile = static_cast<int>((bits >> kToFileShift) & 0xFu);
    const bool promote = (bits & kPromotionBit) != 0u;
    const std::uint32_t captureRaw = (bits >> kCaptureShift) & 0xFu;
    const std::uint32_t pieceRaw = (bits >> kPieceShift) & 0x1Fu;
    const Turn turnSide = ((bits & kWhiteTurnBit) != 0u) ? Turn::White : Turn::Black;
    const Turn pieceOwner = ((pieceRaw & kWhitePieceFlag) != 0u) ? Turn::White : Turn::Black;

    if (toFile < 1 || toFile > 9 || toRank < 1 || toRank > 9) return std::nullopt;
    if (turnSide != expectedSide || pieceOwner != expectedSide) return std::nullopt;
    if (captureRaw != 0u && !sbkIndexToPieceKind(captureRaw).has_value()) return std::nullopt;

    const std::optional<PieceKind> kind = sbkIndexToPieceKind(pieceRaw & 0x0Fu);
    if (!kind) return std::nullopt;

    UsiMove move;
    move.to = BoardSquare{toFile, toRank};

    if (fromFile == 0 && fromRank == 0) {
        if (promote || captureRaw != 0u || !isDropKind(*kind)) return std::nullopt;
        move.drop = makePiece(Turn::Black, *kind);
        return move.isValid() ? std::optional<UsiMove>(move) : std::nullopt;
    }

    if (fromFile < 1 || fromFile > 9 || fromRank < 1 || fromRank > 9) return std::nullopt;
    if (fromFile == toFile && fromRank == toRank) return std::nullopt;
    if (promote && !isPromotableKind(*kind)) return std::nullopt;

    move.from = BoardSquare{fromFile, fromRank};
    move.promote = promote;
    return move.isValid() ? std::optional<UsiMove>(move) : std::nullopt;
}

} // namespace SbkMove
