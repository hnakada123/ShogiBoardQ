/// @file tsumepositionedits.cpp
/// @brief 詰将棋の候補局面の盤面編集と余詰リペアの実装（shogi::Position 直接演算版）

#include "tsumepositionedits.h"

#include "tsumeeditrandom.h"
#include "tsumepositionops.h"

#include <position.h>
#include <types.h>

#include <QSet>

#include <algorithm>
#include <utility>
#include <vector>

namespace TsumePositionEdits {
namespace {

using shogi::Bitboard;
using shogi::Color;
using shogi::PieceType;
using TsumeEditRandom::randChance;
using TsumeEditRandom::randInt;
using TsumeEditRandom::randomUsefulPiece;
using TsumeEditRandom::shuffleList;
using TsumePositionOps::finalizeSingleKingPosition;
using TsumePositionOps::isSlider;
using TsumePositionOps::loadSingleKingProblem;
using TsumePositionOps::toSfenMoveOne;

struct RepairCollector {
    QString mainMove;
    Limits limits;
    int maxOut = 0;
    QSet<QString>& seen;
    QList<Candidate>& out;

    void tryAdd(shogi::Position repaired, const QString& tag)
    {
        if (out.size() >= maxOut) return;
        if (!finalizeSingleKingPosition(repaired, Color::Black, limits)) return;
        if (repaired.is_in_check(Color::White)) return;
        const QString candSfen = toSfenMoveOne(repaired);
        if (seen.contains(candSfen)) return;
        if (!mainMove.isEmpty()) {
            shogi::Position probe = repaired;
            if (!probe.apply_usi_move(mainMove.toStdString()) || !probe.is_in_check(Color::White)) return;
        }
        seen.insert(candSfen);
        out.append(Candidate{candSfen, tag, mainMove});
    }
};

/// 1ステップ分のランダム盤面編集を mutated へ直接適用する
bool applyOneMutation(shogi::Position& mutated, int& curKingSq, std::mt19937_64& rng, QString& lastTag)
{
    std::vector<int> occupied;
    std::vector<int> nonKings;
    Bitboard occ = mutated.occupied();
    while (occ.any()) {
        const int sq = occ.pop_lsb();
        occupied.push_back(sq);
        if (sq != curKingSq) nonKings.push_back(sq);
    }

    const int op = randInt(rng, 0, 99);
    if (op < 38 && !occupied.empty()) {
        const int from = occupied[static_cast<std::size_t>(
            randInt(rng, 0, static_cast<int>(occupied.size()) - 1))];
        const int r = shogi::square_row(from) + randInt(rng, -2, 2);
        const int c = shogi::square_col(from) + randInt(rng, -2, 2);
        if (!shogi::is_on_board(r, c)) return false;
        const int to = shogi::make_square(r, c);
        if (!shogi::is_empty(mutated.piece_at(to))) return false;
        const int piece = mutated.piece_at(from);
        PieceType pt = shogi::piece_type(piece);
        const Color color = shogi::piece_color(piece);
        if (shogi::must_promote(pt, color, r)) {
            if (shogi::can_promote(pt)) pt = shogi::promote(pt);
            else return false;
        }
        mutated.set_piece(from, color, PieceType::Empty);
        mutated.set_piece(to, color, pt);
        if (from == curKingSq) curKingSq = to;
        lastTag = QStringLiteral("mutate_move");
        return true;
    }
    if (op < 60) {
        const bool isAttack = randChance(rng, 55);
        const Color color = isAttack ? Color::Black : Color::White;
        PieceType pt = randomUsefulPiece(rng);
        int r = 0;
        int c = 0;
        if (isAttack && isSlider(pt) && randChance(rng, 45)) {
            r = randInt(rng, 0, 8);
            c = randInt(rng, 0, 8);
        } else {
            r = shogi::square_row(curKingSq) + randInt(rng, -3, 3);
            c = shogi::square_col(curKingSq) + randInt(rng, -3, 3);
        }
        if (!shogi::is_on_board(r, c)) return false;
        const int to = shogi::make_square(r, c);
        if (!shogi::is_empty(mutated.piece_at(to))) return false;
        if (shogi::can_promote(pt) && (shogi::must_promote(pt, color, r) || randChance(rng, 25))) {
            pt = shogi::promote(pt);
        }
        if (shogi::must_promote(pt, color, r)) return false;
        mutated.set_piece(to, color, pt);
        lastTag = isAttack ? QStringLiteral("mutate_add_atk") : QStringLiteral("mutate_add_def");
        return true;
    }
    if (op < 78 && !nonKings.empty()) {
        const int sq = nonKings[static_cast<std::size_t>(
            randInt(rng, 0, static_cast<int>(nonKings.size()) - 1))];
        const Color color = shogi::piece_color(mutated.piece_at(sq));
        const int r = shogi::square_row(sq);
        PieceType pt = randomUsefulPiece(rng);
        if (shogi::can_promote(pt) && (shogi::must_promote(pt, color, r) || randChance(rng, 30))) {
            pt = shogi::promote(pt);
        }
        if (shogi::must_promote(pt, color, r)) return false;
        mutated.set_piece(sq, color, pt);
        lastTag = QStringLiteral("mutate_kind");
        return true;
    }
    if (op < 90) {
        const auto pt = static_cast<PieceType>(randInt(rng, 1, 7));
        const int cur = mutated.hand_count(Color::Black, pt);
        if (cur > 0 && randChance(rng, 55)) {
            if (!mutated.set_hand_count(Color::Black, pt, cur - 1)) return false;
            lastTag = QStringLiteral("mutate_hand_dec");
        } else {
            if (!mutated.set_hand_count(Color::Black, pt, cur + 1)) return false;
            lastTag = QStringLiteral("mutate_hand_inc");
        }
        return true;
    }
    if (!nonKings.empty()) {
        const int sq = nonKings[static_cast<std::size_t>(
            randInt(rng, 0, static_cast<int>(nonKings.size()) - 1))];
        mutated.set_piece(sq, Color::Black, PieceType::Empty);
        lastTag = QStringLiteral("mutate_remove");
        return true;
    }
    return false;
}

/// 戦略2: cookTo に利く玉方守り駒を逆利きビットボードで列挙して追加する
void addGuardCookRepairs(const shogi::Position& base, int cookTo, int mainTo,
                         std::mt19937_64& rng, RepairCollector& collector)
{
    if (cookTo < 0) return;
    static constexpr PieceType kGuards[] = {
        PieceType::Pawn, PieceType::Silver, PieceType::Gold, PieceType::Knight,
        PieceType::Lance, PieceType::Bishop, PieceType::Rook
    };
    std::vector<std::pair<int, PieceType>> guardCandidates;
    for (const PieceType pt : kGuards) {
        // 後手 pt が sq -> cookTo に利く ⇔ 先手 pt が cookTo -> sq に利く
        Bitboard reach = base.attacks_from(cookTo, pt, Color::Black, base.occupied());
        while (reach.any()) {
            const int sq = reach.pop_lsb();
            if (sq == cookTo || sq == mainTo || !shogi::is_empty(base.piece_at(sq))) continue;
            if (shogi::must_promote(pt, Color::White, shogi::square_row(sq))) continue;
            guardCandidates.push_back({sq, pt});
        }
    }
    shuffleList(guardCandidates, rng);
    std::stable_partition(guardCandidates.begin(), guardCandidates.end(),
                          [&](const auto& item) {
                              return mainTo < 0
                                  || !base.piece_attacks_square(item.first, mainTo, item.second, Color::White);
                          });
    for (std::size_t i = 0; i < guardCandidates.size() && i < 12; ++i) {
        shogi::Position s = base;
        s.set_piece(guardCandidates[i].first, Color::White, guardCandidates[i].second);
        collector.tryAdd(s, QStringLiteral("repair_guard_cook"));
    }
}

} // namespace

QList<Candidate> generateMutations(const QString& sfen, const Limits& limits,
                                   int maxCandidates, std::mt19937_64& rng)
{
    QList<Candidate> out;
    if (maxCandidates <= 0) return out;
    shogi::Position base;
    if (!loadSingleKingProblem(sfen, base)) return out;
    const int kingSq = base.find_king(Color::White);
    if (kingSq < 0) return out;

    QSet<QString> seen;
    seen.insert(sfen);

    const int maxTries = maxCandidates * 12;
    for (int attempt = 0; attempt < maxTries && out.size() < maxCandidates; ++attempt) {
        shogi::Position mutated = base;
        int curKingSq = kingSq;
        const int edits = randChance(rng, 60) ? 1 : randInt(rng, 2, 3);
        QString lastTag;
        bool anyEdit = false;

        for (int e = 0; e < edits; ++e) {
            if (applyOneMutation(mutated, curKingSq, rng, lastTag)) anyEdit = true;
        }
        if (!anyEdit) continue;
        if (!finalizeSingleKingPosition(mutated, Color::Black, limits)) continue;
        if (mutated.is_in_check(Color::White)) continue;

        const QString candSfen = toSfenMoveOne(mutated);
        if (seen.contains(candSfen)) continue;
        seen.insert(candSfen);
        out.append(Candidate{candSfen, edits >= 2 ? QStringLiteral("mutate_multi") : lastTag, QString()});
    }
    return out;
}

QList<Candidate> generateCookRepairs(const QString& sfen, const QString& mainMove,
                                     const QString& cookMove, const Limits& limits,
                                     int maxCandidates, std::mt19937_64& rng)
{
    QList<Candidate> out;
    if (maxCandidates <= 0 || cookMove.isEmpty()) return out;

    shogi::Position base;
    if (!loadSingleKingProblem(sfen, base)) return out;
    const int kingSq = base.find_king(Color::White);
    if (kingSq < 0) return out;

    auto parseSq = [](const QString& twoChar) -> int {
        const auto sq = shogi::square_from_usi(twoChar.toStdString());
        return sq ? *sq : -1;
    };
    const bool cookIsDrop = cookMove.size() >= 4 && cookMove[1] == QLatin1Char('*');
    const int cookFrom = cookIsDrop ? -1 : parseSq(cookMove.left(2));
    const int cookTo = cookMove.size() >= 4 ? parseSq(cookMove.mid(2, 2)) : -1;
    // 打てる駒は持ち駒の種類（歩〜飛）だけ。途中保存の手には「K*5e」も書けるので、王は打つ駒として扱わない
    // （持ち駒の枚数の配列は王の分を持たない）
    auto cookDropPt = cookIsDrop ? shogi::piece_from_letter(cookMove[0].toLatin1()) : std::nullopt;
    if (cookDropPt && shogi::hand_index(*cookDropPt) >= shogi::kHandPieceKinds) cookDropPt.reset();

    const bool mainIsDrop = mainMove.size() >= 4 && mainMove[1] == QLatin1Char('*');
    const int mainFrom = mainIsDrop ? -1 : (mainMove.size() >= 4 ? parseSq(mainMove.left(2)) : -1);
    const int mainTo = mainMove.size() >= 4 ? parseSq(mainMove.mid(2, 2)) : -1;

    QSet<QString> seen;
    seen.insert(sfen);
    RepairCollector collector{mainMove, limits, maxCandidates, seen, out};

    // 戦略1: 余詰が駒打ちなら打ち場所を塞ぐ／攻方持駒を減らす
    if (cookIsDrop && cookTo >= 0 && cookTo != mainTo && shogi::is_empty(base.piece_at(cookTo))) {
        static constexpr PieceType kBlockers[] = {
            PieceType::Pawn, PieceType::Knight, PieceType::Silver, PieceType::Gold, PieceType::Lance
        };
        const int r = shogi::square_row(cookTo);
        for (const PieceType pt : kBlockers) {
            if (shogi::must_promote(pt, Color::White, r)) continue;
            shogi::Position s = base;
            s.set_piece(cookTo, Color::White, pt);
            collector.tryAdd(s, QStringLiteral("repair_occupy_drop"));
        }
        if (cookDropPt && (!mainIsDrop || mainMove[0] != cookMove[0])) {
            const int cur = base.hand_count(Color::Black, *cookDropPt);
            if (cur > 0) {
                shogi::Position s = base;
                if (s.set_hand_count(Color::Black, *cookDropPt, cur - 1)) {
                    collector.tryAdd(s, QStringLiteral("repair_trim_hand"));
                }
            }
        }
    }

    // 戦略2: cookTo に利く玉方守り駒を逆利きビットボードで配置
    addGuardCookRepairs(base, cookTo, mainTo, rng, collector);

    // 戦略3: 余詰が遠距離移動なら経路上に玉方遮断駒を配置
    if (!cookIsDrop && cookFrom >= 0 && cookTo >= 0) {
        Bitboard between = shogi::Position::between_squares(cookFrom, cookTo);
        while (between.any()) {
            const int mid = between.pop_lsb();
            if (mid == mainTo || !shogi::is_empty(base.piece_at(mid))) continue;
            for (const PieceType pt : {PieceType::Pawn, PieceType::Silver, PieceType::Gold}) {
                if (shogi::must_promote(pt, Color::White, shogi::square_row(mid))) continue;
                shogi::Position s = base;
                s.set_piece(mid, Color::White, pt);
                collector.tryAdd(s, QStringLiteral("repair_block_line"));
            }
        }
    }

    // 戦略4: 余詰で動いた攻方駒の除去・弱体化
    if (!cookIsDrop && cookFrom >= 0 && cookFrom != mainFrom && base.piece_at(cookFrom) > 0) {
        shogi::Position removed = base;
        removed.set_piece(cookFrom, Color::Black, PieceType::Empty);
        collector.tryAdd(removed, QStringLiteral("repair_remove_cook_piece"));

        const PieceType orig = shogi::piece_type(base.piece_at(cookFrom));
        if (shogi::is_promoted(orig)) {
            const PieceType demoted = shogi::unpromote(orig);
            if (!shogi::must_promote(demoted, Color::Black, shogi::square_row(cookFrom))) {
                shogi::Position weakened = base;
                weakened.set_piece(cookFrom, Color::Black, demoted);
                collector.tryAdd(weakened, QStringLiteral("repair_demote_cook_piece"));
            }
        }
    }

    // 戦略5: 玉周囲の玉方壁駒除去で逃げ道を開ける
    for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
            if (dr == 0 && dc == 0) continue;
            const int r = shogi::square_row(kingSq) + dr;
            const int c = shogi::square_col(kingSq) + dc;
            if (!shogi::is_on_board(r, c)) continue;
            const int sq = shogi::make_square(r, c);
            if (base.piece_at(sq) < 0 && sq != mainTo) {
                shogi::Position opened = base;
                opened.set_piece(sq, Color::White, PieceType::Empty);
                collector.tryAdd(opened, QStringLiteral("repair_open_escape"));
            }
        }
    }

    // 戦略6: 汎用的な1枚除去（SFEN往復なしの直接操作）
    std::vector<shogi::Position> singleRemovals = TsumePositionOps::onePieceRemoved(base);
    shuffleList(singleRemovals, rng);
    for (const shogi::Position& remPos : singleRemovals) {
        if (out.size() >= maxCandidates) break;
        if (remPos.is_in_check(Color::White)) continue;
        const QString remSfen = toSfenMoveOne(remPos);
        if (seen.contains(remSfen)) continue;
        if (!mainMove.isEmpty()) {
            shogi::Position probe = remPos;
            if (!probe.apply_usi_move(mainMove.toStdString()) || !probe.is_in_check(Color::White)) continue;
        }
        seen.insert(remSfen);
        out.append(Candidate{remSfen, QStringLiteral("repair_trim_one"), mainMove});
    }

    return out;
}

} // namespace TsumePositionEdits
