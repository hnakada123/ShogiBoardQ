/// @file fmvmovegeneration.cpp
/// @brief 合法手生成の実装

#include "fmvlegalcore.h"

#include "fmvattacks.h"
#include "fmvlegalcore_internal.h"

namespace fmv {

using detail::isDeadSquare;
using detail::isPromotionZone;

namespace {

bool inBoard(int file, int rank) noexcept
{
    return file >= 0 && file < kBoardSize && rank >= 0 && rank < kBoardSize;
}

void pushBoardVariants(Turn side, Square from, Square to, PieceKind pt,
                       bool allowDeadNonPromote, MoveList& out) noexcept
{
    const int fromRank = squareRank(from);
    const int toRank = squareRank(to);
    const bool canPromote = isPromotableKind(pt)
                            && (isPromotionZone(side, fromRank) || isPromotionZone(side, toRank));
    const bool mandatory = !allowDeadNonPromote && isDeadSquare(side, pt, toRank);

    Move m;
    m.kind = MoveKind::Board;
    m.from = from;
    m.to = to;
    m.piece = pt;
    if (!mandatory) {
        m.promote = false;
        out.push(m);
    }
    if (canPromote) {
        m.promote = true;
        out.push(m);
    }
}

void addBoardMoves(const EnginePosition& pos, Turn side,
                   Square from, PieceKind pt,
                   int df, int dr, bool isRay,
                   bool allowDeadNonPromote, MoveList& out) noexcept
{
    const std::size_t ci = turnIndex(side);
    int file = squareFile(from) + df;
    int rank = squareRank(from) + dr;

    auto addOne = [&](int f, int r) {
        if (!inBoard(f, r)) {
            return false;
        }
        const Square to = toSquare(f, r);
        // 味方駒がいれば不可（レイ走査もここで止める）
        if (pos.colorOcc[ci].test(to)) {
            return true;
        }
        pushBoardVariants(side, from, to, pt, allowDeadNonPromote, out);
        // レイ走査で相手駒に当たったら停止
        return pos.occupied.test(to);
    };

    if (!isRay) {
        addOne(file, rank);
    } else {
        while (inBoard(file, rank)) {
            if (addOne(file, rank)) {
                break;
            }
            file += df;
            rank += dr;
        }
    }
}

void generatePieceMoves(const EnginePosition& pos, Turn side,
                        Square from, PieceKind pt,
                        bool allowDeadNonPromote, MoveList& out) noexcept
{
    const int forward = (side == Turn::Black) ? -1 : 1;

    switch (pt) {
    case PieceKind::Pawn:
        addBoardMoves(pos, side, from, pt, 0, forward, false, allowDeadNonPromote, out);
        break;
    case PieceKind::Lance:
        addBoardMoves(pos, side, from, pt, 0, forward, true, allowDeadNonPromote, out);
        break;
    case PieceKind::Knight:
        addBoardMoves(pos, side, from, pt, -1, 2 * forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, 2 * forward, false, allowDeadNonPromote, out);
        break;
    case PieceKind::Silver:
        addBoardMoves(pos, side, from, pt, -1, forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  0, forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1, -forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, -forward, false, allowDeadNonPromote, out);
        break;
    case PieceKind::Gold:
    case PieceKind::ProPawn:
    case PieceKind::ProLance:
    case PieceKind::ProKnight:
    case PieceKind::ProSilver:
        addBoardMoves(pos, side, from, pt, -1, forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  0, forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, forward, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1, 0, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, 0, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  0, -forward, false, allowDeadNonPromote, out);
        break;
    case PieceKind::King:
        for (int dr = -1; dr <= 1; ++dr) {
            for (int df = -1; df <= 1; ++df) {
                if (df == 0 && dr == 0) {
                    continue;
                }
                addBoardMoves(pos, side, from, pt, df, dr, false, allowDeadNonPromote, out);
            }
        }
        break;
    case PieceKind::Bishop:
        addBoardMoves(pos, side, from, pt, -1, -1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, -1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1,  1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1,  1, true, allowDeadNonPromote, out);
        break;
    case PieceKind::Rook:
        addBoardMoves(pos, side, from, pt, 0, -1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, 0,  1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1, 0, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, 0, true, allowDeadNonPromote, out);
        break;
    case PieceKind::Horse:
        addBoardMoves(pos, side, from, pt, -1, -1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, -1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1,  1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1,  1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  0, -1, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  0,  1, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1,  0, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1,  0, false, allowDeadNonPromote, out);
        break;
    case PieceKind::Dragon:
        addBoardMoves(pos, side, from, pt, 0, -1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, 0,  1, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1, 0, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, 0, true, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1, -1, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1, -1, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt, -1,  1, false, allowDeadNonPromote, out);
        addBoardMoves(pos, side, from, pt,  1,  1, false, allowDeadNonPromote, out);
        break;
    }
}

void pushBoardAttackersTo(const EnginePosition& pos, Turn side, Square king, Square target, MoveList& out) noexcept
{
    Bitboard81 attackers = attackersTo(pos, target, side);
    while (attackers.any()) {
        const Square from = attackers.popFirst();
        if (from == king) {
            continue;
        }
        const Piece piece = pos.board[from];
        if (piece == Piece::None) {
            continue;
        }
        pushBoardVariants(side, from, target, pieceKind(piece), false, out);
    }
}

Bitboard81 ownKingCheckers(const EnginePosition& pos, Turn side) noexcept
{
    const Square king = pos.kingSq[turnIndex(side)];
    if (king == kInvalidSquare) {
        return {};
    }
    return attackersTo(pos, king, opponent(side));
}

void generateEvasionMoves(const EnginePosition& pos, Turn side, Bitboard81 checkers, MoveList& out) noexcept
{
    const std::size_t ci = turnIndex(side);
    const Square king = pos.kingSq[ci];
    if (king == kInvalidSquare) {
        return;
    }

    generatePieceMoves(pos, side, king, PieceKind::King, /*allowDeadNonPromote=*/false, out);
    if (checkers.count() != 1) {
        return; // 両王手は玉逃げのみ
    }

    const Square checkerSq = checkers.popFirst();
    pushBoardAttackersTo(pos, side, king, checkerSq, out);

    Bitboard81 between = betweenSquares(king, checkerSq);
    while (between.any()) {
        const Square sq = between.popFirst();
        const int f = squareFile(sq);
        const int r = squareRank(sq);

        // 盤上駒で合駒（sq に利きがある玉以外の味方駒だけ）
        pushBoardAttackersTo(pos, side, king, sq, out);

        // 打ちで合駒
        for (int hti = 0; hti < kDropKindCount; ++hti) {
            if (pos.hand[ci][static_cast<std::size_t>(hti)] <= 0) {
                continue;
            }
            const auto pt = static_cast<PieceKind>(hti);
            if (isDeadSquare(side, pt, r)) {
                continue;
            }
            if (pt == PieceKind::Pawn && detail::hasPawnOnFile(pos, side, f)) {
                continue;
            }

            Move drop;
            drop.kind = MoveKind::Drop;
            drop.from = kInvalidSquare;
            drop.to = sq;
            drop.piece = pt;
            drop.promote = false;
            out.push(drop);
        }
    }
}

void generateNonEvasionMoves(const EnginePosition& pos, Turn side, MoveList& out) noexcept
{
    Bitboard81 myPieces = pos.colorOcc[turnIndex(side)];
    while (myPieces.any()) {
        const Square from = myPieces.popFirst();
        const Piece piece = pos.board[from];
        if (piece == Piece::None) {
            continue;
        }
        generatePieceMoves(pos, side, from, pieceKind(piece), /*allowDeadNonPromote=*/false, out);
    }
}

void generateDropMoves(const EnginePosition& pos, Turn side, MoveList& out) noexcept
{
    static constexpr Bitboard81 kDropRankMask[2][kDropKindCount] = {
        {
            detail::makeDropRankMask(Turn::Black, PieceKind::Pawn),
            detail::makeDropRankMask(Turn::Black, PieceKind::Lance),
            detail::makeDropRankMask(Turn::Black, PieceKind::Knight),
            detail::makeDropRankMask(Turn::Black, PieceKind::Silver),
            detail::makeDropRankMask(Turn::Black, PieceKind::Gold),
            detail::makeDropRankMask(Turn::Black, PieceKind::Bishop),
            detail::makeDropRankMask(Turn::Black, PieceKind::Rook),
        },
        {
            detail::makeDropRankMask(Turn::White, PieceKind::Pawn),
            detail::makeDropRankMask(Turn::White, PieceKind::Lance),
            detail::makeDropRankMask(Turn::White, PieceKind::Knight),
            detail::makeDropRankMask(Turn::White, PieceKind::Silver),
            detail::makeDropRankMask(Turn::White, PieceKind::Gold),
            detail::makeDropRankMask(Turn::White, PieceKind::Bishop),
            detail::makeDropRankMask(Turn::White, PieceKind::Rook),
        },
    };

    const std::size_t ci = turnIndex(side);
    const Bitboard81 empty = ~pos.occupied;

    for (int hti = 0; hti < kDropKindCount; ++hti) {
        if (pos.hand[ci][static_cast<std::size_t>(hti)] <= 0) {
            continue;
        }
        const auto pt = static_cast<PieceKind>(hti);
        Bitboard81 targets = empty & kDropRankMask[ci][static_cast<std::size_t>(hti)];
        if (pt == PieceKind::Pawn) {
            Bitboard81 pawns = pos.pieceOcc[ci][static_cast<std::size_t>(PieceKind::Pawn)];
            Bitboard81 blockedFiles;
            while (pawns.any()) {
                blockedFiles |= detail::kFileMasks[static_cast<std::size_t>(squareFile(pawns.popFirst()))];
            }
            targets &= ~blockedFiles;
        }

        Move m;
        m.kind = MoveKind::Drop;
        m.from = kInvalidSquare;
        m.piece = pt;
        m.promote = false;
        while (targets.any()) {
            m.to = targets.popFirst();
            out.push(m);
        }
    }
}

template <typename Visitor>
void forEachLegalMove(const EnginePosition& pos, Turn side, Visitor&& visit)
{
    MoveList pseudo;
    pseudo.clear();

    const Bitboard81 checkers = ownKingCheckers(pos, side);
    if (checkers.any()) {
        generateEvasionMoves(pos, side, checkers, pseudo);
        for (int i = 0; i < pseudo.size; ++i) {
            const Move& m = pseudo.moves[static_cast<std::size_t>(i)];
            if (LegalCore::isPseudoLegalMoveLegal(pos, side, m)) {
                if (!visit(m)) {
                    return;
                }
            }
        }
        return;
    }

    // 非王手時: 駒打ちは歩の打ち歩詰めのみ検査、盤上移動は玉とピン駒のみ自玉安全を検査
    const Bitboard81 pinned = pinnedPieces(pos, side);
    generateNonEvasionMoves(pos, side, pseudo);
    for (int i = 0; i < pseudo.size; ++i) {
        const Move& m = pseudo.moves[static_cast<std::size_t>(i)];
        const bool needsSafetyCheck = (m.piece == PieceKind::King) || pinned.test(m.from);
        if (!needsSafetyCheck || LegalCore::isPseudoLegalMoveLegal(pos, side, m)) {
            if (!visit(m)) {
                return;
            }
        }
    }

    pseudo.clear();
    generateDropMoves(pos, side, pseudo);
    for (int i = 0; i < pseudo.size; ++i) {
        const Move& m = pseudo.moves[static_cast<std::size_t>(i)];
        if (m.piece != PieceKind::Pawn || !LegalCore::isPawnDropMate(pos, side, m.to)) {
            if (!visit(m)) {
                return;
            }
        }
    }
}

} // namespace

void LegalCore::generatePiecePseudoMoves(const EnginePosition& pos, Turn side, Square from, PieceKind pt, MoveList& out)
{
    generatePieceMoves(pos, side, from, pt, /*allowDeadNonPromote=*/true, out);
}

void LegalCore::generateLegalMoves(const EnginePosition& pos, Turn side, MoveList& out)
{
    forEachLegalMove(pos, side, [&out](const Move& m) {
        out.push(m);
        return true;
    });
}

int LegalCore::countLegalMoves(const EnginePosition& pos, Turn side)
{
    int legalCount = 0;
    forEachLegalMove(pos, side, [&legalCount](const Move&) {
        ++legalCount;
        return true;
    });
    return legalCount;
}

bool LegalCore::hasLegalMove(const EnginePosition& pos, Turn side)
{
    bool found = false;
    forEachLegalMove(pos, side, [&found](const Move&) {
        found = true;
        return false;
    });
    return found;
}

} // namespace fmv
