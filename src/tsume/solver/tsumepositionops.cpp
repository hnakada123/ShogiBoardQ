/// @file tsumepositionops.cpp
/// @brief 詰将棋共通の純粋局面プリミティブの実装

#include "tsumepositionops.h"

#include <algorithm>
#include <utility>

namespace TsumePositionOps {

using shogi::Bitboard;
using shogi::Color;
using shogi::PieceType;

namespace {

static_assert(static_cast<int>(PieceType::Pawn) == static_cast<int>(PieceKind::Pawn) + 1);
static_assert(static_cast<int>(PieceType::Rook) == static_cast<int>(PieceKind::Rook) + 1);
static_assert(static_cast<int>(PieceType::King) == static_cast<int>(PieceKind::King) + 1);
static_assert(static_cast<int>(PieceType::Dragon) == static_cast<int>(PieceKind::Dragon) + 1);

inline int parseUsiSquareView(std::string_view sv) noexcept
{
    if (sv.size() != 2) return -1;
    const char file = sv[0];
    const char rank = sv[1];
    if (file < '1' || file > '9' || rank < 'a' || rank > 'i') return -1;
    return shogi::make_square(rank - 'a', '9' - file);
}

inline PieceType dropPieceFromChar(char ch) noexcept
{
    switch (ch) {
    case 'P': return PieceType::Pawn;
    case 'L': return PieceType::Lance;
    case 'N': return PieceType::Knight;
    case 'S': return PieceType::Silver;
    case 'G': return PieceType::Gold;
    case 'B': return PieceType::Bishop;
    case 'R': return PieceType::Rook;
    default: return PieceType::Empty;
    }
}

bool isPseudoLegal(const shogi::Position& pos, const shogi::Move& move) noexcept
{
    if (!move.is_valid()) return false;
    const Color mover = pos.side_to_move();

    if (move.drop) {
        if (move.promote) return false;
        if (!shogi::is_empty(pos.piece_at(move.to))) return false;
        const int kind = static_cast<int>(move.piece);
        if (kind < 1 || kind > 7) return false;
        if (pos.hand_count(mover, move.piece) <= 0) return false;
        if (shogi::must_promote(move.piece, mover, shogi::square_row(move.to))) return false;
        if (move.piece == PieceType::Pawn && pos.has_pawn_on_file(mover, shogi::square_col(move.to))) {
            return false;
        }
        return true;
    }

    if (move.from < 0 || move.from >= kBoardSquares || move.from == move.to) return false;
    const int src = pos.piece_at(move.from);
    if (shogi::is_empty(src) || shogi::piece_color(src) != mover || shogi::piece_type(src) != move.piece) {
        return false;
    }
    const int dst = pos.piece_at(move.to);
    if (!shogi::is_empty(dst) && shogi::piece_color(dst) == mover) return false;
    if (!pos.piece_attacks_square(move.from, move.to, move.piece, mover)) return false;

    if (move.promote) {
        return canPromoteMove(mover, move.piece, move.from, move.to);
    }
    return !shogi::must_promote(move.piece, mover, shogi::square_row(move.to));
}

} // namespace

std::optional<shogi::Move> parseUsiMove(const shogi::Position& pos, std::string_view usi) noexcept
{
    if (usi.size() == 4 && usi[1] == '*') {
        const PieceType pt = dropPieceFromChar(usi[0]);
        const int to = parseUsiSquareView(usi.substr(2, 2));
        if (pt == PieceType::Empty || to < 0) return std::nullopt;
        shogi::Move move;
        move.from = -1;
        move.to = to;
        move.piece = pt;
        move.promote = false;
        move.drop = true;
        return move;
    }

    if (usi.size() != 4 && usi.size() != 5) return std::nullopt;
    if (usi.size() == 5 && usi[4] != '+') return std::nullopt;
    const int from = parseUsiSquareView(usi.substr(0, 2));
    const int to = parseUsiSquareView(usi.substr(2, 2));
    if (from < 0 || to < 0 || from == to) return std::nullopt;
    const int src = pos.piece_at(from);
    if (shogi::is_empty(src) || shogi::piece_color(src) != pos.side_to_move()) return std::nullopt;

    shogi::Move move;
    move.from = from;
    move.to = to;
    move.piece = shogi::piece_type(src);
    move.promote = (usi.size() == 5);
    move.drop = false;
    return move;
}

bool tryApplyLegalMove(shogi::Position& pos, const shogi::Move& move, shogi::MoveUndo& undo)
{
    if (!isPseudoLegal(pos, move)) return false;

    const Color mover = pos.side_to_move();
    const Color defender = shogi::opposite(mover);
    pos.make_move(move, undo);

    if (pos.find_king(mover) >= 0 && pos.is_in_check(mover)) {
        pos.unmake_move(move, undo);
        return false;
    }

    if (move.drop && move.piece == PieceType::Pawn) {
        const int defKing = pos.find_king(defender);
        if (defKing >= 0) {
            const int forward = (mover == Color::Black) ? -1 : 1;
            const bool directPawnCheck = (shogi::square_col(defKing) == shogi::square_col(move.to))
                                         && (shogi::square_row(defKing) == shogi::square_row(move.to) + forward);
            if (directPawnCheck && !pos.has_legal_move()) {
                pos.unmake_move(move, undo);
                return false;
            }
        }
    }

    return true;
}

bool tryApplyUsiMove(shogi::Position& pos, std::string_view usi, shogi::Move* appliedOut)
{
    const std::optional<shogi::Move> parsed = parseUsiMove(pos, usi);
    if (!parsed) return false;
    shogi::MoveUndo undo;
    if (!tryApplyLegalMove(pos, *parsed, undo)) return false;
    if (appliedOut) *appliedOut = *parsed;
    return true;
}

bool isAlternatePromotionCheck(const shogi::Position& prevPos, const shogi::Move& move)
{
    if (move.drop || move.from < 0 || move.to < 0) return false;
    const Color mover = prevPos.side_to_move();
    const Color defender = shogi::opposite(mover);
    if (!canPromoteMove(mover, move.piece, move.from, move.to)) return false;
    if (shogi::must_promote(move.piece, mover, shogi::square_row(move.to))) return false;

    shogi::Move alt = move;
    alt.promote = !move.promote;
    shogi::Position probe = prevPos;
    shogi::MoveUndo undo;
    return tryApplyLegalMove(probe, alt, undo) && probe.is_in_check(defender);
}

bool isImmediatePromotionZeroMode(const shogi::Position& prevPos, const shogi::Move& move)
{
    if (move.drop || move.from < 0 || move.to < 0) return false;
    const Color mover = prevPos.side_to_move();
    const Color defender = shogi::opposite(mover);
    if (!canPromoteMove(mover, move.piece, move.from, move.to)) return false;
    if (shogi::must_promote(move.piece, mover, shogi::square_row(move.to))) return false;

    shogi::Move alt = move;
    alt.promote = !move.promote;
    shogi::Position probe = prevPos;
    shogi::MoveUndo undo;
    if (!tryApplyLegalMove(probe, alt, undo) || !probe.is_in_check(defender)) return false;
    return probe.is_square_attacked(move.to, defender);
}

MateLineCheck validateMateLine(const shogi::Position& start, const QStringList& usiMoves)
{
    MateLineCheck out;
    if (usiMoves.isEmpty() || usiMoves.size() % 2 != 1 || usiMoves.size() > kMaxMateLinePlies) return out;
    const Color attacker = start.side_to_move();
    const Color defender = shogi::opposite(attacker);
    if (start.find_king(defender) < 0 || start.is_in_check(defender)) return out;

    shogi::Position pos = start;
    out.moves.reserve(static_cast<std::size_t>(usiMoves.size()));
    for (qsizetype i = 0; i < usiMoves.size(); ++i) {
        const bool isAttack = (pos.side_to_move() == attacker);
        shogi::Move chosen{};
        if (!tryApplyUsiMove(pos, usiMoves.at(i), &chosen)) return {};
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

std::vector<LegalReply> enumerateLegalReplies(const shogi::Position& pos, bool sortByRefutationPriority)
{
    shogi::Position probe = pos;
    std::vector<shogi::Move> legals = probe.generate_legal_moves();
    if (sortByRefutationPriority) {
        std::stable_sort(legals.begin(), legals.end(), [&probe](const shogi::Move& a, const shogi::Move& b) {
            return defenseRefutationPriority(probe, a) < defenseRefutationPriority(probe, b);
        });
    }
    std::vector<LegalReply> out;
    out.reserve(legals.size());
    for (const shogi::Move& move : legals) {
        const QString usi = QString::fromStdString(probe.move_to_usi(move));
        shogi::MoveUndo undo;
        probe.make_move(move, undo);
        QString afterSfen = QString::fromStdString(probe.to_sfen());
        probe.unmake_move(move, undo);
        out.push_back(LegalReply{move, usi, std::move(afterSfen)});
    }
    return out;
}

std::vector<LegalReply> enumerateLegalReplies(const QString& sfen, bool sortByRefutationPriority)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {};
    return enumerateLegalReplies(pos, sortByRefutationPriority);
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
