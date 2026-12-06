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

} // namespace

void LegalCore::generatePiecePseudoMoves(const EnginePosition& pos, Turn side, Square from, PieceKind pt, MoveList& out)
{
    generatePieceMoves(pos, side, from, pt, /*allowDeadNonPromote=*/true, out);
}

void LegalCore::generateLegalMoves(EnginePosition& pos, Turn side, MoveList& out)
{
    MoveList pseudo;
    pseudo.clear();

    if (ownKingInCheck(pos, side)) {
        generateEvasionMoves(pos, side, pseudo);
    } else {
        generateNonEvasionMoves(pos, side, pseudo);
        generateDropMoves(pos, side, pseudo);
    }

    for (int i = 0; i < pseudo.size; ++i) {
        const Move& m = pseudo.moves[static_cast<std::size_t>(i)];
        if (isLegalAfterDoUndo(pos, side, m)) {
            out.push(m);
        }
    }
}

int LegalCore::countLegalMoves(EnginePosition& pos, Turn side)
{
    MoveList pseudo;
    pseudo.clear();

    if (ownKingInCheck(pos, side)) {
        generateEvasionMoves(pos, side, pseudo);
    } else {
        generateNonEvasionMoves(pos, side, pseudo);
        generateDropMoves(pos, side, pseudo);
    }

    int legalCount = 0;
    for (int i = 0; i < pseudo.size; ++i) {
        const Move& m = pseudo.moves[static_cast<std::size_t>(i)];
        if (isLegalAfterDoUndo(pos, side, m)) {
            ++legalCount;
        }
    }
    return legalCount;
}

void LegalCore::generateEvasionMoves(const EnginePosition& pos, Turn side, MoveList& out)
{
    const std::size_t ci = turnIndex(side);
    const Square king = pos.kingSq[ci];
    if (king == kInvalidSquare) {
        return;
    }

    generatePieceMoves(pos, side, king, PieceKind::King, /*allowDeadNonPromote=*/false, out);
    Bitboard81 checkers = attackersTo(pos, king, opponent(side));
    if (checkers.count() != 1) {
        return; // 両王手は玉逃げのみ
    }

    const Square checkerSq = checkers.popFirst();
    pushBoardAttackersTo(pos, side, king, checkerSq, out);

    const Piece checkerPiece = pos.board[checkerSq];
    if (checkerPiece == Piece::None) {
        return;
    }
    const PieceKind checkerKind = pieceKind(checkerPiece);
    const bool isSlider = (checkerKind == PieceKind::Lance || checkerKind == PieceKind::Bishop
                           || checkerKind == PieceKind::Rook || checkerKind == PieceKind::Horse
                           || checkerKind == PieceKind::Dragon);
    if (!isSlider) {
        return;
    }

    const int kf = squareFile(king);
    const int kr = squareRank(king);
    const int cf = squareFile(checkerSq);
    const int cr = squareRank(checkerSq);
    const int stepF = (cf < kf) ? 1 : ((cf > kf) ? -1 : 0);
    const int stepR = (cr < kr) ? 1 : ((cr > kr) ? -1 : 0);

    for (int f = cf + stepF, r = cr + stepR; f != kf || r != kr; f += stepF, r += stepR) {
        const Square between = toSquare(f, r);

        // 盤上駒で合駒（between に利きがある玉以外の味方駒だけ）
        pushBoardAttackersTo(pos, side, king, between, out);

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
            drop.to = between;
            drop.piece = pt;
            drop.promote = false;
            out.push(drop);
        }
    }
}

void LegalCore::generateNonEvasionMoves(const EnginePosition& pos, Turn side, MoveList& out)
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

void LegalCore::generateDropMoves(const EnginePosition& pos, Turn side, MoveList& out)
{
    const std::size_t ci = turnIndex(side);

    for (int hti = 0; hti < kDropKindCount; ++hti) {
        if (pos.hand[ci][static_cast<std::size_t>(hti)] <= 0) {
            continue;
        }
        const auto pt = static_cast<PieceKind>(hti);

        for (int sq = 0; sq < kSquareNb; ++sq) {
            const auto s = static_cast<Square>(sq);
            if (pos.occupied.test(s)) {
                continue;
            }

            const int toRank = squareRank(s);
            const int toFile = squareFile(s);
            if (isDeadSquare(side, pt, toRank)) {
                continue;
            }
            if (pt == PieceKind::Pawn && detail::hasPawnOnFile(pos, side, toFile)) {
                continue;
            }

            Move m;
            m.kind = MoveKind::Drop;
            m.from = kInvalidSquare;
            m.to = s;
            m.piece = pt;
            m.promote = false;
            out.push(m);
        }
    }
}

bool LegalCore::hasAnyLegalMove(EnginePosition& pos, Turn side)
{
    MoveList pseudo;
    pseudo.clear();

    if (ownKingInCheck(pos, side)) {
        generateEvasionMoves(pos, side, pseudo);
    } else {
        generateNonEvasionMoves(pos, side, pseudo);
        generateDropMoves(pos, side, pseudo);
    }

    for (int i = 0; i < pseudo.size; ++i) {
        const Move& m = pseudo.moves[static_cast<std::size_t>(i)];
        if (isLegalAfterDoUndo(pos, side, m)) {
            return true;
        }
    }
    return false;
}

} // namespace fmv
