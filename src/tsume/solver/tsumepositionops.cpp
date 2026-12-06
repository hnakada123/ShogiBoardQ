/// @file tsumepositionops.cpp
/// @brief 詰将棋共通の純粋局面プリミティブの実装

#include "tsumepositionops.h"

#include "piecerules.h"

#include <array>

namespace TsumePositionOps {

using shogi::Bitboard;
using shogi::Color;
using shogi::PieceType;

namespace {

static_assert(static_cast<int>(PieceType::Pawn) == static_cast<int>(PieceKind::Pawn) + 1);
static_assert(static_cast<int>(PieceType::Rook) == static_cast<int>(PieceKind::Rook) + 1);
static_assert(static_cast<int>(PieceType::King) == static_cast<int>(PieceKind::King) + 1);
static_assert(static_cast<int>(PieceType::Dragon) == static_cast<int>(PieceKind::Dragon) + 1);

/// 1手を USI 文字列から生成済み合法手の中から探す（生成済みベクタを使い回す）
bool findMoveByUsi(const shogi::Position& pos, const std::vector<shogi::Move>& moves,
                   const std::string& usi, shogi::Move& out)
{
    for (const shogi::Move& mv : moves) {
        if (pos.move_to_usi(mv) == usi) {
            out = mv;
            return true;
        }
    }
    return false;
}

} // namespace

MateLineCheck validateMateLine(const shogi::Position& start, const QStringList& usiMoves)
{
    MateLineCheck out;
    if (usiMoves.isEmpty() || usiMoves.size() % 2 != 1) return out;
    const Color attacker = start.side_to_move();
    const Color defender = shogi::opposite(attacker);
    if (start.find_king(defender) < 0 || start.is_in_check(defender)) return out;

    shogi::Position pos = start;
    out.moves.reserve(static_cast<std::size_t>(usiMoves.size()));
    std::vector<shogi::Move> legal;
    for (qsizetype i = 0; i < usiMoves.size(); ++i) {
        const bool isAttack = (pos.side_to_move() == attacker);
        if (isAttack) pos.generate_checking_moves(legal);
        else pos.generate_legal_moves(legal);

        shogi::Move chosen{};
        if (!findMoveByUsi(pos, legal, usiMoves.at(i).toStdString(), chosen)) return {};
        pos.do_move(chosen);
        if (isAttack && !pos.is_in_check(defender)) return {};
        if (!isAttack && pos.is_in_check(defender)) return {};
        out.moves.push_back(chosen);
    }

    if (pos.side_to_move() != defender || !pos.is_in_check(defender) || pos.has_legal_move()) return {};

    int surplus = 0;
    for (int kind = 1; kind <= 7; ++kind) {
        surplus += pos.hand_count(attacker, static_cast<PieceType>(kind));
    }
    out.valid = true;
    out.plies = static_cast<int>(out.moves.size());
    out.surplusCount = surplus;
    out.terminalPosition = pos;
    return out;
}

MateLineCheck validateMateLine(const QString& sfen, const QStringList& usiMoves)
{
    shogi::Position start;
    if (!start.set_sfen(sfen.toStdString(), true)) return {};
    return validateMateLine(start, usiMoves);
}

bool hasImmediateMate(const shogi::Position& pos)
{
    shogi::Position probe = pos;
    std::vector<shogi::Move> checks;
    probe.generate_checking_moves(checks);
    for (const shogi::Move& mv : checks) {
        shogi::MoveUndo undo;
        probe.make_move(mv, undo);
        const bool mated = !probe.has_legal_move();
        probe.unmake_move(mv, undo);
        if (mated) return true;
    }
    return false;
}

std::vector<shogi::Move> findImmediateMates(const shogi::Position& pos, int maxCount)
{
    std::vector<shogi::Move> result;
    shogi::Position probe = pos;
    std::vector<shogi::Move> checks;
    probe.generate_checking_moves(checks);
    for (const shogi::Move& mv : checks) {
        shogi::MoveUndo undo;
        probe.make_move(mv, undo);
        const bool mated = !probe.has_legal_move();
        probe.unmake_move(mv, undo);
        if (mated) {
            result.push_back(mv);
            if (maxCount > 0 && static_cast<int>(result.size()) >= maxCount) break;
        }
    }
    return result;
}

int defenseRefutationPriority(const shogi::Position& beforeDefense, const shogi::Move& defense)
{
    if (defense.drop) return 400 + static_cast<int>(defense.piece);
    const bool isCapture = !shogi::is_empty(beforeDefense.piece_at(defense.to));
    const bool isKing = defense.piece == PieceType::King;
    if (isCapture && !isKing) return 100;
    if (isCapture && isKing) return 150;
    if (isKing) return 200;
    return 300;
}

std::string cacheKey(const shogi::Position& pos)
{
    return pos.to_sfen_without_ply();
}

QString toSfenMoveOne(const shogi::Position& pos)
{
    return QString::fromStdString(pos.to_sfen_without_ply()) + QStringLiteral(" 1");
}

bool samePosition(const shogi::Position& a, const shogi::Position& b)
{
    if (a.position_key() != b.position_key() || a.side_to_move() != b.side_to_move()) return false;
    for (int sq = 0; sq < kBoardSquares; ++sq) {
        if (a.piece_at(sq) != b.piece_at(sq)) return false;
    }
    for (int kind = 1; kind <= 7; ++kind) {
        const auto pt = static_cast<PieceType>(kind);
        if (a.hand_count(Color::Black, pt) != b.hand_count(Color::Black, pt)) return false;
        if (a.hand_count(Color::White, pt) != b.hand_count(Color::White, pt)) return false;
    }
    return true;
}

bool isDefenderKingInCheck(const shogi::Position& pos)
{
    const Color defender = shogi::opposite(pos.side_to_move());
    return pos.find_king(defender) >= 0 && pos.is_in_check(defender);
}

bool isDefenderKingInCheck(const QString& sfen)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return false;
    return isDefenderKingInCheck(pos);
}

bool isMateEnding(const shogi::Position& pos)
{
    if (pos.side_to_move() != Color::White) return false;
    if (pos.find_king(Color::Black) >= 0 || pos.find_king(Color::White) < 0) return false;
    return pos.is_in_check(Color::White) && !pos.has_legal_move();
}

bool isMateEnding(const QString& sfen)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return false;
    return isMateEnding(pos);
}

std::vector<shogi::Position> onePieceRemoved(const shogi::Position& pos)
{
    std::vector<shogi::Position> out;
    const Color attacker = pos.side_to_move();
    const Color defender = shogi::opposite(attacker);

    // 盤上の駒（玉以外）。上の段から、段の中は9筋(col=0)から順に並べる（従来順と完全一致）
    for (int row = 0; row < shogi::kBoardSize; ++row) {
        for (int col = 0; col < shogi::kBoardSize; ++col) {
            const int sq = shogi::make_square(row, col);
            const int piece = pos.piece_at(sq);
            if (shogi::is_empty(piece)) continue;
            const PieceType pt = shogi::piece_type(piece);
            if (pt == PieceType::King) continue;
            const PieceType basePt = shogi::unpromote(pt);
            shogi::Position next = pos;
            next.set_piece(sq, Color::Black, PieceType::Empty);
            if (!next.set_hand_count(defender, basePt, next.hand_count(defender, basePt) + 1)) continue;
            out.push_back(std::move(next));
        }
    }

    // 攻方の持駒（歩・香・桂・銀・金・角・飛の順）
    for (int kind = 1; kind <= 7; ++kind) {
        const auto pt = static_cast<PieceType>(kind);
        const int atkCount = pos.hand_count(attacker, pt);
        if (atkCount <= 0) continue;
        shogi::Position next = pos;
        if (!next.set_hand_count(attacker, pt, atkCount - 1)) continue;
        if (!next.set_hand_count(defender, pt, next.hand_count(defender, pt) + 1)) continue;
        out.push_back(std::move(next));
    }
    return out;
}

QStringList onePieceRemovedSfens(const QString& sfen)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {};
    const std::vector<shogi::Position> removed = onePieceRemoved(pos);
    QStringList out;
    out.reserve(static_cast<qsizetype>(removed.size()));
    for (const shogi::Position& next : removed) out.append(toSfenMoveOne(next));
    return out;
}

shogi::Position toHayanagi(const Position& pos)
{
    shogi::Position out;
    out.clear_board();
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        for (int file = 1; file <= Position::kFiles; ++file) {
            const Piece piece = pos.pieceAt(file, rank);
            if (piece == Piece::None) continue;
            const Color color = isBlackPiece(piece) ? Color::Black : Color::White;
            out.set_piece(toHayanagiSquare({file, rank}), color, toHayanagiPieceKind(pieceKind(piece)));
        }
    }
    for (const Turn side : {Turn::Black, Turn::White}) {
        const Color color = side == Turn::Black ? Color::Black : Color::White;
        for (int kind = 0; kind < kDropKindCount; ++kind) {
            const auto pk = static_cast<PieceKind>(kind);
            const int count = pos.handCount(makePiece(side, pk));
            if (count > 0) out.set_hand_count(color, toHayanagiPieceKind(pk), count);
        }
    }
    out.set_side_to_move(pos.sideToMove() == Turn::Black ? Color::Black : Color::White);
    return out;
}

Position fromHayanagi(const shogi::Position& pos)
{
    Position out;
    for (int sq = 0; sq < kBoardSquares; ++sq) {
        const int encoded = pos.piece_at(sq);
        if (shogi::is_empty(encoded)) continue;
        const Turn side = shogi::piece_color(encoded) == Color::Black ? Turn::Black : Turn::White;
        const auto kind = static_cast<PieceKind>(static_cast<int>(shogi::piece_type(encoded)) - 1);
        out.setPieceAt(fromHayanagiSquare(sq), makePiece(side, kind));
    }
    for (const Turn side : {Turn::Black, Turn::White}) {
        const Color color = side == Turn::Black ? Color::Black : Color::White;
        for (int kind = 0; kind < kDropKindCount; ++kind) {
            const auto pk = static_cast<PieceKind>(kind);
            const int count = pos.hand_count(color, toHayanagiPieceKind(pk));
            if (count > 0) out.setHandCount(makePiece(side, pk), count);
        }
    }
    out.setSideToMove(pos.side_to_move() == Color::Black ? Turn::Black : Turn::White);
    out.setMoveNumber(1);
    return out;
}

int countAttackPieces(const shogi::Position& pos)
{
    int total = 0;
    for (int sq = 0; sq < kBoardSquares; ++sq) {
        if (pos.piece_at(sq) > 0) ++total;
    }
    for (int kind = 1; kind <= 7; ++kind) {
        total += pos.hand_count(Color::Black, static_cast<PieceType>(kind));
    }
    return total;
}

bool isSlider(PieceType pt)
{
    return pt == PieceType::Lance || pt == PieceType::Bishop || pt == PieceType::Rook
        || pt == PieceType::Horse || pt == PieceType::Dragon;
}

bool canPromoteMove(Color color, PieceType unpromoted, int from, int to)
{
    if (!shogi::can_promote(unpromoted)) return false;
    return shogi::is_in_promotion_zone(color, shogi::square_row(from))
        || shogi::is_in_promotion_zone(color, shogi::square_row(to));
}

QString makeMoveUsi(int from, int to, bool promoted)
{
    QString usi = QString::fromStdString(shogi::square_to_usi(from))
        + QString::fromStdString(shogi::square_to_usi(to));
    if (promoted) usi += QLatin1Char('+');
    return usi;
}

QString makeDropUsi(PieceType pt, int to)
{
    return QString(QLatin1Char(shogi::piece_letter(pt))) + QLatin1Char('*')
        + QString::fromStdString(shogi::square_to_usi(to));
}

bool loadSingleKingProblem(const QString& sfen, shogi::Position& out)
{
    if (!out.set_sfen(sfen.toStdString(), true)) return false;
    return out.find_king(Color::Black) < 0 && out.find_king(Color::White) >= 0;
}

QString canonicalProblemSfen(const QString& sfen)
{
    shogi::Position pos;
    if (!loadSingleKingProblem(sfen, pos) || pos.side_to_move() != Color::Black || pos.is_in_check(Color::White)) {
        return {};
    }
    return toSfenMoveOne(pos);
}

bool finalizeSingleKingPosition(shogi::Position& pos, Color sideToMove,
                                const TsumeEditBoard::Limits& limits,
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

} // namespace TsumePositionOps
