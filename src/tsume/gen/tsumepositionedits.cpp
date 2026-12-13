/// @file tsumepositionedits.cpp
/// @brief 詰将棋の候補局面の盤面編集と余詰リペアの実装（shogi::Position 直接演算版）

#include "tsumepositionedits.h"

#include "tsumeeditboard.h"
#include "tsumeeditrandom.h"
#include "tsumepositionops.h"

#include <position.h>
#include <types.h>

#include <QSet>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace TsumePositionEdits {
namespace {

using shogi::Bitboard;
using shogi::Color;
using shogi::PieceType;
using TsumeEditBoard::finalizeSingleKingPosition;
using TsumeEditRandom::randChance;
using TsumeEditRandom::randInt;
using TsumeEditRandom::randomUsefulPiece;
using TsumeEditRandom::shuffleList;
using TsumePositionOps::isSlider;
using TsumePositionOps::loadSingleKingProblem;
using TsumePositionOps::toSfenMoveOne;

int parseSquare(const QString& twoChar)
{
    const auto sq = shogi::square_from_usi(twoChar.toStdString());
    return sq ? *sq : -1;
}

/// 余詰のある局面の編集を、開始局面の候補にして集める。
/// 余詰が初手なら、編集した局面がそのまま候補になる。手順の途中なら、編集を開始局面に戻し、
/// 同じ手順を王手の連続のまま指して、編集したとおりの局面に着くものだけを候補にする。
class RepairCollector
{
public:
    RepairCollector(const shogi::Position& start, const Cook& cook, const Limits& limits, int maxOut,
                    QSet<QString>& seen, QList<Candidate>& out)
        : m_start(start), m_cookPosition(start), m_mainMove(cook.mainMove), m_limits(limits), m_maxOut(maxOut)
        , m_seen(seen), m_out(out)
    {
        m_origin.fill(-1);
        for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
            if (!shogi::is_empty(start.piece_at(sq))) m_origin[static_cast<std::size_t>(sq)] = sq;
        }
        if (cook.path.size() % 2 != 0) return;
        for (qsizetype i = 0; i < cook.path.size(); ++i) {
            const QString& move = cook.path.at(i);
            if (!TsumePositionOps::tryApplyUsiMove(m_cookPosition, move)) return;
            if (i % 2 == 0 && !m_cookPosition.is_in_check(Color::White)) return;
            const int to = move.size() >= 4 ? parseSquare(move.mid(2, 2)) : -1;
            if (to < 0) return;
            const bool isDrop = move[1] == QLatin1Char('*');
            const int from = isDrop ? -1 : parseSquare(move.left(2));
            m_origin[static_cast<std::size_t>(to)] = from < 0 ? -1 : m_origin[static_cast<std::size_t>(from)];
            if (from >= 0) m_origin[static_cast<std::size_t>(from)] = -1;
            m_path.push_back(move.toStdString());
        }
        m_firstMove = cook.path.isEmpty() ? QString() : cook.path.first();
        m_valid = true;
    }

    /// 手順を開始局面から指せたか
    bool isValid() const { return m_valid; }
    bool isFull() const { return m_out.size() >= m_maxOut; }
    /// 余詰のある局面（初手の余詰なら開始局面）
    const shogi::Position& cookPosition() const { return m_cookPosition; }

    /// 余詰のある局面を編集した局面を受け取る
    void tryAdd(const shogi::Position& edited, const QString& tag) { tryAdd(edited, tag, m_mainMove); }
    /// 編集で作意の攻手の書き方が変わるとき（成駒にした駒の手は成りを書かない）
    void tryAdd(const shogi::Position& edited, const QString& tag, const QString& mainMove)
    {
        if (isFull()) return;
        if (m_path.empty()) {
            shogi::Position start = edited;
            if (finalizeSingleKingPosition(start, Color::Black, m_limits)) accept(start, nullptr, tag, mainMove);
            return;
        }
        std::optional<shogi::Position> start = pulledBack(edited);
        if (start && finalizeSingleKingPosition(*start, Color::Black, m_limits)) accept(*start, &edited, tag, mainMove);
    }
    /// 開始局面そのものを編集した、整え済みの局面（1枚除去）を受け取る
    void tryAddStart(const shogi::Position& editedStart, const QString& tag)
    {
        if (!isFull()) accept(editedStart, nullptr, tag, m_mainMove);
    }

private:
    /// 余詰のある局面の編集を開始局面に戻す。足した駒は開始局面でも空いているマスに置き、
    /// 取り除いた・替えた駒は開始局面でいたマスで変える（途中で打った駒・成った駒は変えられない）
    std::optional<shogi::Position> pulledBack(const shogi::Position& edited) const
    {
        shogi::Position start = m_start;
        for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
            const int before = m_cookPosition.piece_at(sq);
            const int after = edited.piece_at(sq);
            if (before == after) continue;
            if (shogi::is_empty(before)) {
                if (!shogi::is_empty(start.piece_at(sq))) return std::nullopt;
                start.set_piece(sq, shogi::piece_color(after), shogi::piece_type(after));
                continue;
            }
            const int origin = m_origin[static_cast<std::size_t>(sq)];
            if (origin < 0 || m_start.piece_at(origin) != before) return std::nullopt;
            if (!shogi::is_empty(after) && shogi::piece_color(after) != shogi::piece_color(before)) return std::nullopt;
            start.set_piece(origin, shogi::piece_color(before),
                            shogi::is_empty(after) ? PieceType::Empty : shogi::piece_type(after));
        }
        for (int kind = 1; kind < shogi::kHandPieceKinds; ++kind) {
            const auto pt = static_cast<PieceType>(kind);
            const int diff = edited.hand_count(Color::Black, pt) - m_cookPosition.hand_count(Color::Black, pt);
            if (diff == 0) continue;
            const int count = m_start.hand_count(Color::Black, pt) + diff;
            if (count < 0 || !start.set_hand_count(Color::Black, pt, count)) return std::nullopt;
        }
        return start;
    }

    /// 盤と攻方の持ち駒が同じか（玉方の持ち駒は残りの駒で決まるので比べない）
    static bool sameBoardAndAttackerHand(const shogi::Position& a, const shogi::Position& b)
    {
        for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
            if (a.piece_at(sq) != b.piece_at(sq)) return false;
        }
        for (int kind = 1; kind < shogi::kHandPieceKinds; ++kind) {
            const auto pt = static_cast<PieceType>(kind);
            if (a.hand_count(Color::Black, pt) != b.hand_count(Color::Black, pt)) return false;
        }
        return true;
    }

    /// 整え済みの開始局面を確かめて候補に足す。expected は手順を指した後の局面（確かめないなら nullptr）
    void accept(const shogi::Position& start, const shogi::Position* expected, const QString& tag,
                const QString& mainMove)
    {
        if (start.is_in_check(Color::White)) return;
        const QString candSfen = toSfenMoveOne(start);
        if (m_seen.contains(candSfen)) return;
        shogi::Position probe = start;
        for (std::size_t i = 0; i < m_path.size(); ++i) {
            if (!TsumePositionOps::tryApplyUsiMove(probe, m_path[i])) return;
            if (i % 2 == 0 && !probe.is_in_check(Color::White)) return;
        }
        if (expected && !sameBoardAndAttackerHand(probe, *expected)) return;
        if (!mainMove.isEmpty()) {
            if (!TsumePositionOps::tryApplyUsiMove(probe, mainMove) || !probe.is_in_check(Color::White)) return;
        }
        m_seen.insert(candSfen);
        m_out.append(Candidate{candSfen, tag, m_path.empty() ? mainMove : m_firstMove});
    }

    shogi::Position m_start;
    shogi::Position m_cookPosition;
    std::vector<std::string> m_path;
    QString m_firstMove;
    /// 余詰のある局面の各マスの駒が、開始局面でいたマス（空きマスと、途中で打った駒は -1）
    std::array<int, shogi::kSquareCount> m_origin{};
    QString m_mainMove;
    Limits m_limits;
    int m_maxOut = 0;
    bool m_valid = false;
    QSet<QString>& m_seen;
    QList<Candidate>& m_out;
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

/// 戦略0: 作意と余詰が同じ手の成・不成の違いなら、動く駒を成駒に替える（成駒は成・不成を選べない）
void addPromotedPieceRepair(const shogi::Position& base, const QString& mainMove, const QString& cookMove,
                            RepairCollector& collector)
{
    if (mainMove.size() < 4 || cookMove.size() < 4 || mainMove.left(4) != cookMove.left(4)
        || mainMove.size() == cookMove.size() || mainMove[1] == QLatin1Char('*')) {
        return;
    }
    const int from = parseSquare(mainMove.left(2));
    if (from < 0 || base.piece_at(from) <= 0) return;
    const PieceType pt = shogi::piece_type(base.piece_at(from));
    if (!shogi::can_promote(pt)) return;
    shogi::Position promoted = base;
    promoted.set_piece(from, Color::Black, shogi::promote(pt));
    collector.tryAdd(promoted, QStringLiteral("repair_promote_piece"), mainMove.left(4));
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

QList<Candidate> generateCookRepairs(const QString& sfen, const Cook& cook, const Limits& limits,
                                     int maxCandidates, std::mt19937_64& rng, bool frequent)
{
    QList<Candidate> out;
    const QString& mainMove = cook.mainMove;
    const QString& cookMove = cook.cookMove;
    if (maxCandidates <= 0 || cookMove.isEmpty()) return out;

    shogi::Position start;
    if (!loadSingleKingProblem(sfen, start)) return out;

    QSet<QString> seen;
    seen.insert(sfen);
    RepairCollector collector(start, cook, limits, maxCandidates, seen, out);
    if (!collector.isValid()) return out;
    // 編集するのは余詰のある局面（初手の余詰なら開始局面）
    const shogi::Position& base = collector.cookPosition();
    const int kingSq = base.find_king(Color::White);
    if (kingSq < 0) return out;

    const bool cookIsDrop = cookMove.size() >= 4 && cookMove[1] == QLatin1Char('*');
    const int cookFrom = cookIsDrop ? -1 : parseSquare(cookMove.left(2));
    const int cookTo = cookMove.size() >= 4 ? parseSquare(cookMove.mid(2, 2)) : -1;
    // 打てる駒は持ち駒の種類（歩〜飛）だけ。途中保存の手には「K*5e」も書けるので、王は打つ駒として扱わない
    // （持ち駒の枚数の配列は王の分を持たない）
    auto cookDropPt = cookIsDrop ? shogi::piece_from_letter(cookMove[0].toLatin1()) : std::nullopt;
    if (cookDropPt && shogi::hand_index(*cookDropPt) >= shogi::kHandPieceKinds) cookDropPt.reset();

    const bool mainIsDrop = mainMove.size() >= 4 && mainMove[1] == QLatin1Char('*');
    const int mainFrom = mainIsDrop ? -1 : (mainMove.size() >= 4 ? parseSquare(mainMove.left(2)) : -1);
    const int mainTo = mainMove.size() >= 4 ? parseSquare(mainMove.mid(2, 2)) : -1;

    // 戦略0: 同じ手の成・不成のどちらでも詰むなら、動く駒を初めから成駒にして選べなくする
    addPromotedPieceRepair(base, mainMove, cookMove, collector);

    // 同じ駒が異なる場所へ動く頻出余詰では、作意だけを指せる駒種への交換を先に試す。
    // 途中の編集も collector で初形に戻し、そこから王手の連続を再生できる場合に限る。
    if (frequent && mainFrom >= 0 && mainFrom == cookFrom && mainTo != cookTo
        && mainTo >= 0 && cookTo >= 0 && base.piece_at(mainFrom) > 0) {
        for (PieceType pt : {PieceType::Silver, PieceType::Gold, PieceType::Pawn, PieceType::Lance,
                             PieceType::Bishop, PieceType::Rook, PieceType::Knight}) {
            if (base.piece_attacks_square(mainFrom, cookTo, pt, Color::Black)
                || !base.piece_attacks_square(mainFrom, mainTo, pt, Color::Black)) continue;
            shogi::Position changed = base;
            changed.set_piece(mainFrom, Color::Black, pt);
            collector.tryAdd(changed, QStringLiteral("repair_frequent_kind"));
        }
    }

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

    // 戦略6: 開始局面の汎用的な1枚除去（SFEN往復なしの直接操作）
    std::vector<shogi::Position> singleRemovals = TsumePositionOps::onePieceRemoved(start);
    shuffleList(singleRemovals, rng);
    for (const shogi::Position& remPos : singleRemovals) {
        if (collector.isFull()) break;
        collector.tryAddStart(remPos, QStringLiteral("repair_trim_one"));
    }

    return out;
}

} // namespace TsumePositionEdits
