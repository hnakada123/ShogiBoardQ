/// @file tsumepositionops.cpp
/// @brief 詰将棋共通の純粋局面プリミティブの実装

#include "tsumepositionops.h"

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
    constexpr qsizetype kMaxMateLinePlies = 9999;
    MateLineCheck out;
    if (usiMoves.isEmpty() || usiMoves.size() % 2 != 1 || usiMoves.size() > kMaxMateLinePlies) return out;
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

} // namespace TsumePositionOps
