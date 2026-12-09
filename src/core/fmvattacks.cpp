/// @file fmvattacks.cpp
/// @brief 事前計算した利き・間のマスと占有ビットボードによる利き判定

#include "fmvattacks.h"

namespace fmv {

namespace {

enum StepPattern {
    PawnStep, KnightStep, SilverStep, GoldStep, KingStep, HorseStep, DragonStep,
    StepPatternNb
};

struct AttackTables {
    Bitboard81 step[2][kSquareNb][StepPatternNb]{};
    Bitboard81 rook[kSquareNb]{};
    Bitboard81 bishop[kSquareNb]{};
    Bitboard81 lance[2][kSquareNb]{};
    Bitboard81 between[kSquareNb][kSquareNb]{};
};

constexpr bool inBoard(int file, int rank) noexcept
{
    return file >= 0 && file < kBoardSize && rank >= 0 && rank < kBoardSize;
}

constexpr AttackTables makeAttackTables() noexcept
{
    AttackTables tables;
    for (int from = 0; from < kSquareNb; ++from) {
        const int file = squareFile(static_cast<Square>(from));
        const int rank = squareRank(static_cast<Square>(from));
        for (int ci = 0; ci < 2; ++ci) {
            const int forward = ci == 0 ? -1 : 1;
            for (int df = -1; df <= 1; ++df) {
                for (int dr = -1; dr <= 1; ++dr) {
                    if ((df == 0 && dr == 0) || !inBoard(file + df, rank + dr)) {
                        continue;
                    }
                    const Square to = toSquare(file + df, rank + dr);
                    tables.step[ci][from][KingStep].set(to);
                    if (df == 0 && dr == forward) {
                        tables.step[ci][from][PawnStep].set(to);
                    }
                    if (dr == forward || (df != 0 && dr == -forward)) {
                        tables.step[ci][from][SilverStep].set(to);
                    }
                    if (dr == forward || dr == 0 || (df == 0 && dr == -forward)) {
                        tables.step[ci][from][GoldStep].set(to);
                    }
                    if (df == 0 || dr == 0) {
                        tables.step[ci][from][HorseStep].set(to);
                    } else {
                        tables.step[ci][from][DragonStep].set(to);
                    }
                }
            }
            for (int df = -1; df <= 1; df += 2) {
                if (inBoard(file + df, rank + 2 * forward)) {
                    tables.step[ci][from][KnightStep].set(toSquare(file + df, rank + 2 * forward));
                }
            }
        }

        for (int df = -1; df <= 1; ++df) {
            for (int dr = -1; dr <= 1; ++dr) {
                if (df == 0 && dr == 0) {
                    continue;
                }
                Bitboard81 between;
                for (int f = file + df, r = rank + dr; inBoard(f, r); f += df, r += dr) {
                    const Square to = toSquare(f, r);
                    // 両端は含めない。移動先の駒は障害物ではなく捕獲対象になり得る。
                    tables.between[from][to] = between;
                    between.set(to);
                    if (df == 0 || dr == 0) {
                        tables.rook[from].set(to);
                    } else {
                        tables.bishop[from].set(to);
                    }
                    if (df == 0) {
                        tables.lance[dr < 0 ? 0 : 1][from].set(to);
                    }
                }
            }
        }
    }
    return tables;
}

// コンパイル時に構築し、初回のGUI操作でもテーブル生成を行わない。
constexpr AttackTables kAttackTables = makeAttackTables();

Bitboard81 stepAttackersTo(const EnginePosition& pos, Square sq, Turn attacker) noexcept
{
    const auto& pieces = pos.pieceOcc[turnIndex(attacker)];
    // 移動先から移動元を探すため、反対色の移動方向を使う。
    const auto& steps = kAttackTables.step[turnIndex(opponent(attacker))][sq];
    const Bitboard81 golds = pieces[static_cast<std::size_t>(PieceKind::Gold)]
                            | pieces[static_cast<std::size_t>(PieceKind::ProPawn)]
                            | pieces[static_cast<std::size_t>(PieceKind::ProLance)]
                            | pieces[static_cast<std::size_t>(PieceKind::ProKnight)]
                            | pieces[static_cast<std::size_t>(PieceKind::ProSilver)];
    return (steps[PawnStep] & pieces[static_cast<std::size_t>(PieceKind::Pawn)])
           | (steps[KnightStep] & pieces[static_cast<std::size_t>(PieceKind::Knight)])
           | (steps[SilverStep] & pieces[static_cast<std::size_t>(PieceKind::Silver)])
           | (steps[GoldStep] & golds)
           | (steps[KingStep] & pieces[static_cast<std::size_t>(PieceKind::King)])
           | (steps[HorseStep] & pieces[static_cast<std::size_t>(PieceKind::Horse)])
           | (steps[DragonStep] & pieces[static_cast<std::size_t>(PieceKind::Dragon)]);
}

template<bool StopAfterFirst>
Bitboard81 collectAttackers(const EnginePosition& pos, Square sq, Turn attacker,
                            const Bitboard81& occupied, Square ignoreSq) noexcept
{
    if (sq >= kSquareNb || turnIndex(attacker) >= 2) {
        return {};
    }

    Bitboard81 ignoreMask = ~Bitboard81{};
    if (ignoreSq < kSquareNb) {
        ignoreMask.clear(ignoreSq);
    }

    Bitboard81 result = stepAttackersTo(pos, sq, attacker) & ignoreMask;
    if constexpr (StopAfterFirst) {
        if (result.any()) {
            return result;
        }
    }

    const auto& pieces = pos.pieceOcc[turnIndex(attacker)];
    Bitboard81 sliders = ((kAttackTables.rook[sq]
                           & (pieces[static_cast<std::size_t>(PieceKind::Rook)]
                              | pieces[static_cast<std::size_t>(PieceKind::Dragon)]))
                          | (kAttackTables.bishop[sq]
                             & (pieces[static_cast<std::size_t>(PieceKind::Bishop)]
                                | pieces[static_cast<std::size_t>(PieceKind::Horse)]))
                          | (kAttackTables.lance[turnIndex(opponent(attacker))][sq]
                             & pieces[static_cast<std::size_t>(PieceKind::Lance)]))
                         & ignoreMask;
    while (sliders.any()) {
        const Square from = sliders.popFirst();
        if ((kAttackTables.between[sq][from] & occupied).none()) {
            result.set(from);
            if constexpr (StopAfterFirst) {
                return result;
            }
        }
    }
    return result;
}

bool pieceAttacksSquareImpl(Turn side, PieceKind piece, Square from, Square to,
                            const Bitboard81* occupied) noexcept
{
    if (from >= kSquareNb || to >= kSquareNb || turnIndex(side) >= 2) {
        return false;
    }
    const auto& steps = kAttackTables.step[turnIndex(side)][from];
    Bitboard81 rays;
    switch (piece) {
    case PieceKind::Pawn:
        return steps[PawnStep].test(to);
    case PieceKind::Knight:
        return steps[KnightStep].test(to);
    case PieceKind::Silver:
        return steps[SilverStep].test(to);
    case PieceKind::Gold:
    case PieceKind::ProPawn:
    case PieceKind::ProLance:
    case PieceKind::ProKnight:
    case PieceKind::ProSilver:
        return steps[GoldStep].test(to);
    case PieceKind::King:
        return steps[KingStep].test(to);
    case PieceKind::Lance:
        rays = kAttackTables.lance[turnIndex(side)][from];
        break;
    case PieceKind::Horse:
        if (steps[HorseStep].test(to)) {
            return true;
        }
        [[fallthrough]];
    case PieceKind::Bishop:
        rays = kAttackTables.bishop[from];
        break;
    case PieceKind::Dragon:
        if (steps[DragonStep].test(to)) {
            return true;
        }
        [[fallthrough]];
    case PieceKind::Rook:
        rays = kAttackTables.rook[from];
        break;
    default:
        return false;
    }
    if (!rays.test(to)) {
        return false;
    }
    return occupied == nullptr || (kAttackTables.between[from][to] & *occupied).none();
}

} // namespace

Bitboard81 attackersTo(const EnginePosition& pos, Square sq, Turn attacker) noexcept
{
    return collectAttackers<false>(pos, sq, attacker, pos.occupied, kInvalidSquare);
}

Bitboard81 attackersTo(const EnginePosition& pos, Square sq, Turn attacker,
                       const Bitboard81& occupied, Square ignoreSq) noexcept
{
    return collectAttackers<false>(pos, sq, attacker, occupied, ignoreSq);
}

bool isSquareAttacked(const EnginePosition& pos, Square sq, Turn attacker) noexcept
{
    return collectAttackers<true>(pos, sq, attacker, pos.occupied, kInvalidSquare).any();
}

bool isSquareAttacked(const EnginePosition& pos, Square sq, Turn attacker,
                      const Bitboard81& occupied, Square ignoreSq) noexcept
{
    return collectAttackers<true>(pos, sq, attacker, occupied, ignoreSq).any();
}

bool pieceAttacksSquare(const EnginePosition& pos, Turn side, PieceKind piece,
                        Square from, Square to) noexcept
{
    return pieceAttacksSquareImpl(side, piece, from, to, &pos.occupied);
}

bool pieceAttacksSquareUnblocked(Turn side, PieceKind piece,
                                 Square from, Square to) noexcept
{
    return pieceAttacksSquareImpl(side, piece, from, to, nullptr);
}

Bitboard81 kingStepTargets(Square sq) noexcept
{
    if (sq >= kSquareNb) {
        return {};
    }
    return kAttackTables.step[0][sq][KingStep];
}

Bitboard81 betweenSquares(Square a, Square b) noexcept
{
    if (a >= kSquareNb || b >= kSquareNb) {
        return {};
    }
    return kAttackTables.between[a][b];
}

Bitboard81 pinnedPieces(const EnginePosition& pos, Turn side) noexcept
{
    const std::size_t ci = turnIndex(side);
    if (ci >= 2) {
        return {};
    }
    const Square king = pos.kingSq[ci];
    if (king == kInvalidSquare) {
        return {};
    }

    const auto& oppPieces = pos.pieceOcc[turnIndex(opponent(side))];
    Bitboard81 snipers = (kAttackTables.rook[king]
                          & (oppPieces[static_cast<std::size_t>(PieceKind::Rook)]
                             | oppPieces[static_cast<std::size_t>(PieceKind::Dragon)]))
                         | (kAttackTables.bishop[king]
                            & (oppPieces[static_cast<std::size_t>(PieceKind::Bishop)]
                               | oppPieces[static_cast<std::size_t>(PieceKind::Horse)]))
                         | (kAttackTables.lance[ci][king]
                            & oppPieces[static_cast<std::size_t>(PieceKind::Lance)]);
    Bitboard81 pinned;
    while (snipers.any()) {
        const Square sniper = snipers.popFirst();
        const Bitboard81 between = kAttackTables.between[king][sniper] & pos.occupied;
        if (between.count() == 1) {
            pinned |= (between & pos.colorOcc[ci]);
        }
    }
    return pinned;
}

} // namespace fmv
