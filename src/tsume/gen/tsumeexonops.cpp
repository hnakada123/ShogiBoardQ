/// @file tsumeexonops.cpp
/// @brief エクソン・スプライサの幾何反転・系統キー・局所 k-mer・左掃引逆適用プリミティブの実装

#include "tsumeexonops.h"

#include "tsumeeditboard.h"
#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"
#include "usimove.h"

#include <algorithm>
#include <utility>

namespace TsumeExonSplicer {

using shogi::Color;
using shogi::PieceType;

shogi::Position mirrorPositionHorizontal(const shogi::Position& src)
{
    shogi::Position dst;
    dst.clear_board();
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        const int piece = src.piece_at(sq);
        if (shogi::is_empty(piece)) continue;
        const int r = shogi::square_row(sq);
        const int c = 8 - shogi::square_col(sq);
        dst.set_piece(shogi::make_square(r, c), shogi::piece_color(piece), shogi::piece_type(piece));
    }
    for (int k = 1; k <= 7; ++k) {
        const auto pt = static_cast<PieceType>(k);
        dst.set_hand_count(Color::Black, pt, src.hand_count(Color::Black, pt));
        dst.set_hand_count(Color::White, pt, src.hand_count(Color::White, pt));
    }
    dst.set_side_to_move(src.side_to_move());
    return dst;
}

std::optional<QStringList> mirrorPvHorizontal(const QStringList& pv)
{
    QStringList out;
    out.reserve(pv.size());
    for (const QString& mv : pv) {
        const std::optional<UsiMove> parsed = UsiMove::parse(mv);
        if (!parsed) return std::nullopt;
        const int toFile = 10 - parsed->to.file;
        const QChar toRank = QChar('a' + (parsed->to.rank - 1));
        if (parsed->isDrop()) {
            out.append(QStringLiteral("%1*%2%3").arg(mv.at(0)).arg(toFile).arg(toRank));
        } else {
            const int fromFile = 10 - parsed->from.file;
            const QChar fromRank = QChar('a' + (parsed->from.rank - 1));
            QString token = QStringLiteral("%1%2%3%4").arg(fromFile).arg(fromRank).arg(toFile).arg(toRank);
            if (parsed->promote) token += QLatin1Char('+');
            out.append(token);
        }
    }
    return out;
}

std::optional<std::vector<PrefixStep>> shiftPrefixSteps(const std::vector<PrefixStep>& src, int dr, int dc)
{
    if (dr == 0 && dc == 0) return src;
    std::vector<PrefixStep> out;
    out.reserve(src.size());
    for (const PrefixStep& s : src) {
        PrefixStep ns = s;
        const int tr = shogi::square_row(s.toSq) + dr;
        const int tc = shogi::square_col(s.toSq) + dc;
        if (!shogi::is_on_board(tr, tc)) return std::nullopt;
        ns.toSq = shogi::make_square(tr, tc);
        if (s.isDrop) {
            ns.usi = std::string(1, shogi::piece_letter(s.movedOrigPt)) + "*" + shogi::square_to_usi(ns.toSq);
        } else {
            const int fr = shogi::square_row(s.fromSq) + dr;
            const int fc = shogi::square_col(s.fromSq) + dc;
            if (!shogi::is_on_board(fr, fc)) return std::nullopt;
            ns.fromSq = shogi::make_square(fr, fc);
            ns.usi = shogi::square_to_usi(ns.fromSq) + shogi::square_to_usi(ns.toSq) + (s.promoted ? "+" : "");
        }
        out.push_back(std::move(ns));
    }
    return out;
}

bool parseAndApplyPrefixStep(shogi::Position& cur, const QString& mv, bool requireCheckAlternation,
                             PrefixStep& stepOut, bool* isSacrificeOut)
{
    const std::optional<UsiMove> parsed = UsiMove::parse(mv);
    if (!parsed) return false;
    PrefixStep step;
    step.usi = mv.toStdString();
    step.isBlack = (cur.side_to_move() == Color::Black);
    step.isDrop = parsed->isDrop();
    step.toSq = TsumePositionOps::toShogiSquare(parsed->to);
    step.promoted = parsed->promote;
    bool sacrifice = false;
    if (step.isDrop) {
        const PieceKind dropKind = pieceKind(parsed->drop);
        if (!isDropKind(dropKind)) return false;
        step.movedOrigPt = TsumePositionOps::toShogiPieceKind(dropKind);
    } else {
        step.fromSq = TsumePositionOps::toShogiSquare(parsed->from);
        const int piece = cur.piece_at(step.fromSq);
        if (shogi::is_empty(piece)) return false;
        step.movedOrigPt = shogi::piece_type(piece);
        step.capturedPiece = cur.piece_at(step.toSq);
        if (!step.isBlack && step.capturedPiece > 0) sacrifice = true;
    }
    if (!TsumePositionOps::tryApplyUsiMove(cur, step.usi)) return false;
    if (requireCheckAlternation) {
        if (step.isBlack && !cur.is_in_check(Color::White)) return false;
        if (!step.isBlack && cur.is_in_check(Color::White)) return false;
    }
    stepOut = std::move(step);
    if (isSacrificeOut) *isSacrificeOut = sacrifice;
    return true;
}

bool extractPrefixStates(const shogi::Position& startPos, const QStringList& pv, int maxSteps,
                         std::vector<shogi::Position>& statesOut, std::vector<PrefixStep>& stepsOut)
{
    statesOut.clear();
    stepsOut.clear();
    statesOut.reserve(static_cast<std::size_t>(maxSteps + 1));
    stepsOut.reserve(static_cast<std::size_t>(maxSteps));
    shogi::Position cur = startPos;
    statesOut.push_back(cur);
    for (int i = 0; i < maxSteps; ++i) {
        PrefixStep step;
        if (!parseAndApplyPrefixStep(cur, pv.at(i), false, step)) return false;
        stepsOut.push_back(std::move(step));
        statesOut.push_back(cur);
    }
    return true;
}

int countBoardDiffSquares(const shogi::Position& a, const shogi::Position& b)
{
    int diff = 0;
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        if (a.piece_at(sq) != b.piece_at(sq)) ++diff;
    }
    return diff;
}

std::uint64_t kmer3x3WithKing(const shogi::Position& pos)
{
    const int ksq = pos.find_king(Color::White);
    if (ksq < 0) return 0;
    const int kr = shogi::square_row(ksq);
    const int kc = shogi::square_col(ksq);
    // 上位 7bit に (ksq + 1) ∈ [1, 81]（必ず非 0）、下位 45bit に 3x3×5bit（[-14,+14]+14 ∈ [0,28], 盤外=31）を詰める
    std::uint64_t key = static_cast<std::uint64_t>(ksq + 1);
    for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
            const int r = kr + dr;
            const int c = kc + dc;
            const std::uint64_t cell = shogi::is_on_board(r, c)
                ? static_cast<std::uint64_t>(pos.piece_at(shogi::make_square(r, c)) + 14)
                : std::uint64_t{31};
            key = (key << 5) | (cell & std::uint64_t{31});
        }
    }
    return key;
}

QString lineageKeyTail8FromKing(int terminalKingSq, const QStringList& pv)
{
    if (terminalKingSq < 0 || pv.isEmpty() || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return {};
    const int kr = shogi::square_row(terminalKingSq);
    const int kc = shogi::square_col(terminalKingSq);
    const int endIdx = std::max(0, static_cast<int>(pv.size()) - 1);
    const int startIdx = std::max(0, endIdx - 8);

    auto build = [&](int sign) -> QString {
        QString out;
        for (int i = startIdx; i < endIdx; ++i) {
            const QString& mv = pv.at(i);
            const std::optional<UsiMove> parsed = UsiMove::parse(mv);
            if (!parsed) return {};
            if (parsed->isDrop()) {
                const int tc = 9 - parsed->to.file;
                const int tr = parsed->to.rank - 1;
                out += QStringLiteral("D%1:%2,%3;").arg(mv.at(0)).arg(sign * (tc - kc)).arg(tr - kr);
            } else {
                const int fc = 9 - parsed->from.file;
                const int fr = parsed->from.rank - 1;
                const int tc = 9 - parsed->to.file;
                const int tr = parsed->to.rank - 1;
                out += QStringLiteral("M%1,%2>%3,%4%5;")
                           .arg(sign * (fc - kc))
                           .arg(fr - kr)
                           .arg(sign * (tc - kc))
                           .arg(tr - kr)
                           .arg(parsed->promote ? QLatin1Char('+') : QLatin1Char('.'));
            }
        }
        return out;
    };
    const QString a = build(1);
    const QString b = build(-1);
    return a < b ? a : b;
}

QString lineageKeyTail8(const shogi::Position& startPos, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return {};
    shogi::Position pos = startPos;
    for (const QString& mv : pv) {
        if (!TsumePositionOps::tryApplyUsiMove(pos, mv)) return {};
    }
    return lineageKeyTail8FromKing(pos.find_king(Color::White), pv);
}

QString lineageKeyTail8(const QString& sfen, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return {};
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {};
    return lineageKeyTail8(pos, pv);
}

std::optional<shogi::Position> unwindLeftSweep(const shogi::Position& targetPos,
                                               const std::vector<PrefixStep>& steps,
                                               const TsumeEditBoard::Limits& limits)
{
    if (steps.empty() || steps.size() % 2 != 0) return std::nullopt;
    shogi::Position cur = targetPos;

    for (std::size_t idx = steps.size(); idx > 0; --idx) {
        const PrefixStep& step = steps[idx - 1];
        const Color moverColor = step.isBlack ? Color::Black : Color::White;
        const PieceType landedPt = step.promoted ? shogi::promote(step.movedOrigPt) : step.movedOrigPt;

        const int pcAtTo = cur.piece_at(step.toSq);
        if (shogi::is_empty(pcAtTo) || shogi::piece_color(pcAtTo) != moverColor
            || shogi::piece_type(pcAtTo) != landedPt) {
            return std::nullopt;
        }

        if (step.isDrop) {
            cur.set_piece(step.toSq, moverColor, PieceType::Empty);
            if (moverColor == Color::Black) {
                const int nextHand = cur.hand_count(Color::Black, step.movedOrigPt) + 1;
                if (!cur.set_hand_count(Color::Black, step.movedOrigPt, nextHand)) return std::nullopt;
            }
        } else {
            if (step.fromSq < 0 || !shogi::is_empty(cur.piece_at(step.fromSq))) return std::nullopt;
            cur.set_piece(step.toSq, moverColor, PieceType::Empty);
            cur.set_piece(step.fromSq, moverColor, step.movedOrigPt);
            if (step.capturedPiece != 0) {
                const Color capColor = shogi::piece_color(step.capturedPiece);
                const PieceType capPt = shogi::piece_type(step.capturedPiece);
                if (moverColor == Color::Black) {
                    const PieceType unp = shogi::unpromote(capPt);
                    const int curHand = cur.hand_count(Color::Black, unp);
                    if (curHand <= 0 || !cur.set_hand_count(Color::Black, unp, curHand - 1)) {
                        return std::nullopt;
                    }
                }
                cur.set_piece(step.toSq, capColor, capPt);
            }
        }
        cur.set_side_to_move(moverColor);
    }

    if (!TsumeEditBoard::finalizeSingleKingPosition(cur, Color::Black, limits)) return std::nullopt;
    if (cur.is_in_check(Color::White)) return std::nullopt;

    // 順方向ラウンドトリップ厳密検証：連続王手で targetPos と盤面・攻方持駒が厳密一致すること
    shogi::Position probe = cur;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (!TsumePositionOps::tryApplyUsiMove(probe, steps[i].usi)) return std::nullopt;
        const bool isAttack = (i % 2 == 0);
        if (isAttack && !probe.is_in_check(Color::White)) return std::nullopt;
        if (!isAttack && probe.is_in_check(Color::White)) return std::nullopt;
    }
    if (!TsumePositionOps::samePosition(probe, targetPos)) return std::nullopt;
    return cur;
}

} // namespace TsumeExonSplicer
