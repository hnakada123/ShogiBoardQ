/// @file tsumeeditboard.cpp
/// @brief 片玉詰将棋（先手攻め・後手玉）の編集・逆算用プリミティブの実装

#include "tsumeeditboard.h"

#include "piecerules.h"

#include <array>

namespace TsumeEditBoard {

using shogi::Bitboard;
using shogi::Color;
using shogi::PieceType;

bool finalizeSingleKingPosition(shogi::Position& pos, Color sideToMove,
                                const Limits& limits,
                                bool enforceLimits, bool requireAttackPiece)
{
    if (pos.find_king(Color::Black) >= 0 || pos.find_king(Color::White) < 0) return false;

    std::array<int, 8> remaining{};
    for (int kind = 1; kind <= kDropKindCount; ++kind) {
        remaining[static_cast<std::size_t>(kind)] = PieceRules::setCount(static_cast<PieceKind>(kind - 1));
    }
    int attackPieces = 0;
    int defendBoard = 0;
    int boardCount = 0;
    int whiteKings = 0;

    for (int kind = 1; kind <= 7; ++kind) {
        const auto pt = static_cast<PieceType>(kind);
        const int count = pos.hand_count(Color::Black, pt);
        if (count < 0) return false;
        remaining[static_cast<std::size_t>(kind)] -= count;
        if (remaining[static_cast<std::size_t>(kind)] < 0) return false;
        attackPieces += count;
    }

    bool pawnOnCol[2][9] = {};
    Bitboard occ = pos.occupied();
    while (occ.any()) {
        const int sq = occ.pop_lsb();
        const int piece = pos.piece_at(sq);
        if (shogi::is_empty(piece)) continue;
        ++boardCount;
        const PieceType pt = shogi::piece_type(piece);
        const Color color = shogi::piece_color(piece);
        const int row = shogi::square_row(sq);
        const int col = shogi::square_col(sq);
        if (shogi::must_promote(pt, color, row)) return false;
        if (pt == PieceType::Pawn) {
            const int ci = color == Color::Black ? 0 : 1;
            if (pawnOnCol[ci][col]) return false;
            pawnOnCol[ci][col] = true;
        }
        if (pt == PieceType::King) {
            if (color == Color::Black) return false;
            ++whiteKings;
            continue;
        }
        const int kind = shogi::hand_index(pt);
        if (kind < 1 || kind > 7) return false;
        if (--remaining[static_cast<std::size_t>(kind)] < 0) return false;
        if (color == Color::Black) ++attackPieces;
        else ++defendBoard;
    }

    if (whiteKings != 1) return false;
    if (requireAttackPiece && attackPieces < 1) return false;
    if (enforceLimits) {
        if (attackPieces > limits.maxAttackPieces || defendBoard > limits.maxDefendPieces
            || boardCount > limits.maxTotalBoardPieces) {
            return false;
        }
    }

    for (int kind = 1; kind <= 7; ++kind) {
        const auto pt = static_cast<PieceType>(kind);
        const int defCount = limits.addRemainingToDefenderHand ? remaining[static_cast<std::size_t>(kind)] : 0;
        if (!pos.set_hand_count(Color::White, pt, defCount)) return false;
    }
    pos.set_side_to_move(sideToMove);
    return true;
}

std::vector<int> findBlackCheckers(const shogi::Position& pos, int whiteKingSq)
{
    std::vector<int> checkers;
    if (whiteKingSq < 0) return checkers;
    Bitboard bb = pos.attackers_to(whiteKingSq, Color::Black);
    while (bb.any()) checkers.push_back(bb.pop_lsb());
    return checkers;
}

std::vector<PieceType> checkingPieceTypesFor(int pieceSq, int kingSq, const shogi::Position& pos)
{
    static constexpr PieceType kCandidates[] = {
        PieceType::Gold, PieceType::Silver, PieceType::Rook, PieceType::Bishop,
        PieceType::Dragon, PieceType::Horse, PieceType::Knight, PieceType::Lance,
        PieceType::Pawn, PieceType::ProPawn, PieceType::ProLance, PieceType::ProKnight,
        PieceType::ProSilver
    };
    std::vector<PieceType> result;
    const int row = shogi::square_row(pieceSq);
    for (const PieceType pt : kCandidates) {
        if (shogi::must_promote(pt, Color::Black, row)) continue;
        if (pos.piece_attacks_square(pieceSq, kingSq, pt, Color::Black)) result.push_back(pt);
    }
    return result;
}

} // namespace TsumeEditBoard
