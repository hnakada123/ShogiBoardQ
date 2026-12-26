/// @file tsumeretrogradeops.cpp
/// @brief 詰み局面からの逆算による候補局面の生成の実装（shogi::Position 直接演算版）

#include "tsumeretrogradeops.h"

#include "tsumeeditboard.h"
#include "tsumeeditrandom.h"
#include "tsumegeneratorlimits.h"
#include "tsumelinemetrics.h"
#include "tsumepositionops.h"
#include "usimove.h"

#include <position.h>
#include <types.h>

#include <QSet>

#include <algorithm>
#include <utility>
#include <vector>

namespace TsumeRetrogradeOps {
namespace {

using shogi::Bitboard;
using shogi::Color;
using shogi::PieceType;
using TsumeEditBoard::checkingPieceTypesFor;
using TsumeEditBoard::finalizeSingleKingPosition;
using TsumeEditBoard::findBlackCheckers;
using TsumeEditRandom::randChance;
using TsumeEditRandom::randInt;
using TsumeEditRandom::randomUsefulPiece;
using TsumeEditRandom::shuffleList;
using TsumePositionOps::canPromoteMove;
using TsumePositionOps::isSlider;
using TsumePositionOps::loadSingleKingProblem;
using TsumePositionOps::makeDropUsi;
using TsumePositionOps::makeMoveUsi;
using TsumePositionOps::samePosition;
using TsumePositionOps::countAttackPieces;
using TsumePositionOps::toSfenMoveOne;

struct DefenseUnwind {
    shogi::Position checkedPos;
    QString defenseUsi;
    QString tag;
    bool zeroLoss = true; ///< 玉方の応手逆算で攻方駒を増やしていないか（玉逃げ・移動合・打合）
};

/// 逆算で得た攻方局面 prevPos から順方向に attackUsi（および任意で defenseUsi）を適用し、
/// targetPos と厳密一致かつ途中の王手条件を満たすことを SFEN パース無しで直接検証する。
bool verifyForwardRoundtrip(const shogi::Position& prevPos, const QString& attackUsi,
                            const QString& defenseUsi, const shogi::Position& targetPos)
{
    if (prevPos.side_to_move() != Color::Black) return false;
    if (prevPos.find_king(Color::White) < 0 || prevPos.is_in_check(Color::White)) return false;

    shogi::Position pos = prevPos;
    if (!TsumePositionOps::tryApplyUsiMove(pos, attackUsi)) return false;
    if (!pos.is_in_check(Color::White)) return false;

    if (!defenseUsi.isEmpty()) {
        if (!TsumePositionOps::tryApplyUsiMove(pos, defenseUsi)) return false;
        if (pos.is_in_check(Color::White)) return false;
    }
    return samePosition(pos, targetPos);
}

/// 攻方の盤上王手 attackUsi が成・不成両方王手かつ玉方の利き先（即捕獲ゼロモード）か O(1) で判定する
bool isImmediatePromotionZeroMode(const shogi::Position& prevPos, const QString& attackUsi)
{
    const std::optional<shogi::Move> parsed = TsumePositionOps::parseUsiMove(prevPos, attackUsi);
    return parsed && TsumePositionOps::isImmediatePromotionZeroMode(prevPos, *parsed);
}

/// 盤面位置 prevPos を検証・正規化し、一意な候補なら out へ追加する
/// deferredZeroMode が非 null の場合、即捕獲型の成・不成ゼロモード候補は out へ入れず退避する
void tryEmitCandidate(shogi::Position prevPos, const QString& attackUsi, const QString& defenseUsi,
                      const shogi::Position& targetPos, const QString& tag, const Limits& limits,
                      int maxOut, QSet<QString>& seen, QList<Candidate>& out,
                      QList<Candidate>* deferredZeroMode = nullptr)
{
    if (out.size() >= maxOut) return;
    if (!finalizeSingleKingPosition(prevPos, Color::Black, limits)) return;
    if (prevPos.is_in_check(Color::White)) return;
    const QString sfen = toSfenMoveOne(prevPos);
    if (seen.contains(sfen)) return;
    if (!verifyForwardRoundtrip(prevPos, attackUsi, defenseUsi, targetPos)) return;
    seen.insert(sfen);
    if (deferredZeroMode && isImmediatePromotionZeroMode(prevPos, attackUsi)) {
        if (deferredZeroMode->size() < maxOut) {
            deferredZeroMode->append(Candidate{sfen, tag, attackUsi});
        }
        return;
    }
    out.append(Candidate{sfen, tag, attackUsi});
}

/// 移動先 dst から攻方駒を盤上移動で戻す（逆利きビットボード列挙＋捕獲復活）
void unwindBlackPieceMove(const shogi::Position& checkedPos, int dst, int kingSq,
                          const shogi::Position& targetPos, const QString& defenseUsi,
                          const QString& tagPrefix, bool mustBeSliderBlocker, int sliderSq,
                          const std::vector<int>& heldKinds, const Limits& limits,
                          int maxOut, std::mt19937_64& rng, QSet<QString>& seen, QList<Candidate>& out,
                          QList<Candidate>* deferredZeroMode = nullptr)
{
    const int movedCode = checkedPos.piece_at(dst);
    if (movedCode <= 0) return;
    const PieceType landedType = shogi::piece_type(movedCode);
    std::vector<std::pair<PieceType, bool>> originVariants;
    originVariants.push_back({landedType, false});
    if (shogi::is_promoted(landedType)) {
        originVariants.push_back({shogi::unpromote(landedType), true});
    }

    shogi::Position base = checkedPos;
    base.set_piece(dst, Color::Black, PieceType::Empty);

    const Bitboard blockerMask = mustBeSliderBlocker
        ? shogi::Position::between_squares(sliderSq, kingSq)
        : Bitboard{};

    int triedForPiece = 0;
    for (const auto& [origType, wasPromoted] : originVariants) {
        // 先手 origType が from -> dst に届く ⇔ 後手 origType が dst -> from に届く
        Bitboard reach = base.attacks_from(dst, origType, Color::White, base.occupied());
        std::vector<int> candidateFroms;
        while (reach.any()) {
            const int sq = reach.pop_lsb();
            if (sq == dst || !shogi::is_empty(base.piece_at(sq))) continue;
            if (mustBeSliderBlocker && !blockerMask.test(sq)) continue;
            if (wasPromoted && !canPromoteMove(Color::Black, origType, sq, dst)) continue;
            if (shogi::must_promote(origType, Color::Black, shogi::square_row(sq))) continue;
            candidateFroms.push_back(sq);
        }
        shuffleList(candidateFroms, rng);

        for (const int from : candidateFroms) {
            if (out.size() >= maxOut || triedForPiece >= 12) break;
            ++triedForPiece;
            const QString attackUsi = makeMoveUsi(from, dst, wasPromoted);

            // (1) 非捕獲移動の戻し
            shogi::Position nonCap = base;
            nonCap.set_piece(from, Color::Black, origType);
            tryEmitCandidate(nonCap, attackUsi, defenseUsi, targetPos,
                             tagPrefix + QStringLiteral("_move"), limits, maxOut, seen, out, deferredZeroMode);

            // (2) 捕獲を伴う移動の戻し（攻方持駒を1枚玉方駒として dst へ戻す）
            if (!heldKinds.empty()) {
                std::vector<int> capOrder = heldKinds;
                shuffleList(capOrder, rng);
                for (std::size_t ci = 0; ci < capOrder.size() && ci < 2; ++ci) {
                    const auto capPt = static_cast<PieceType>(capOrder[ci]);
                    shogi::Position capPos = nonCap;
                    const int curHand = capPos.hand_count(Color::Black, capPt);
                    if (curHand <= 0 || !capPos.set_hand_count(Color::Black, capPt, curHand - 1)) continue;

                    if (!shogi::must_promote(capPt, Color::White, shogi::square_row(dst))) {
                        shogi::Position plain = capPos;
                        plain.set_piece(dst, Color::White, capPt);
                        tryEmitCandidate(plain, attackUsi, defenseUsi, targetPos,
                                         tagPrefix + QStringLiteral("_cap"), limits, maxOut, seen, out, deferredZeroMode);
                    }
                    if (shogi::can_promote(capPt) && randChance(rng, 35)) {
                        shogi::Position promoted = capPos;
                        promoted.set_piece(dst, Color::White, shogi::promote(capPt));
                        tryEmitCandidate(promoted, attackUsi, defenseUsi, targetPos,
                                         tagPrefix + QStringLiteral("_cap_pro"), limits, maxOut, seen, out, deferredZeroMode);
                    }
                }
            }
        }
    }
}

/// 玉方手番・王手中の局面 checkedPos から攻方の直前王手1手を逆算し、検証済み候補を out へ追加する
void unwindAttackCheck(const shogi::Position& checkedPos, const shogi::Position& targetPos,
                       const QString& defenseUsi, const QString& baseTag,
                       const Limits& limits, int maxOut, std::mt19937_64& rng,
                       QSet<QString>& seen, QList<Candidate>& out,
                       QList<Candidate>* deferredZeroMode = nullptr)
{
    if (out.size() >= maxOut) return;
    const int kingSq = checkedPos.find_king(Color::White);
    if (kingSq < 0) return;

    const std::vector<int> checkers = findBlackCheckers(checkedPos, kingSq);
    if (checkers.empty() || checkers.size() > 2) return;

    std::vector<int> heldKinds;
    for (int k = 1; k <= 7; ++k) {
        if (checkedPos.hand_count(Color::Black, static_cast<PieceType>(k)) > 0) heldKinds.push_back(k);
    }

    if (checkers.size() == 2) {
        for (int idx = 0; idx < 2; ++idx) {
            const int sliderSq = checkers[static_cast<std::size_t>(idx)];
            const int moverSq = checkers[static_cast<std::size_t>(1 - idx)];
            const PieceType sliderType = shogi::piece_type(checkedPos.piece_at(sliderSq));
            if (!isSlider(sliderType)) continue;
            if (shogi::Position::between_squares(sliderSq, kingSq).none()) continue;
            unwindBlackPieceMove(checkedPos, moverSq, kingSq, targetPos, defenseUsi,
                                 baseTag + QStringLiteral("_double"), true, sliderSq,
                                 heldKinds, limits, maxOut, rng, seen, out, deferredZeroMode);
        }
        return;
    }

    const int checkerSq = checkers[0];
    const PieceType checkerType = shogi::piece_type(checkedPos.piece_at(checkerSq));

    // 1. 駒打ちの戻し（生駒のみ）
    if (!shogi::is_promoted(checkerType) && checkerType != PieceType::King) {
        shogi::Position dropPrev = checkedPos;
        dropPrev.set_piece(checkerSq, Color::Black, PieceType::Empty);
        if (dropPrev.set_hand_count(Color::Black, checkerType,
                                    dropPrev.hand_count(Color::Black, checkerType) + 1)) {
            tryEmitCandidate(dropPrev, makeDropUsi(checkerType, checkerSq), defenseUsi, targetPos,
                             baseTag + QStringLiteral("_drop"), limits, maxOut, seen, out, deferredZeroMode);
        }
    }

    // 2. チェッカー自身の盤上移動の戻し
    unwindBlackPieceMove(checkedPos, checkerSq, kingSq, targetPos, defenseUsi,
                         baseTag, false, -1, heldKinds, limits, maxOut, rng, seen, out, deferredZeroMode);

    // 3. 開き王手（空き王手）の戻し
    if (isSlider(checkerType) && shogi::Position::between_squares(checkerSq, kingSq).any()) {
        std::vector<int> otherAttackers;
        Bitboard blacks = checkedPos.color_bb(Color::Black);
        while (blacks.any()) {
            const int sq = blacks.pop_lsb();
            if (sq != checkerSq) otherAttackers.push_back(sq);
        }
        shuffleList(otherAttackers, rng);
        for (std::size_t i = 0; i < otherAttackers.size() && i < 4; ++i) {
            unwindBlackPieceMove(checkedPos, otherAttackers[i], kingSq, targetPos, defenseUsi,
                                 baseTag + QStringLiteral("_disc"), true, checkerSq,
                                 heldKinds, limits, maxOut, rng, seen, out, deferredZeroMode);
        }
    }
}

/// 玉の移動および玉による攻方駒取り（捨駒）の逆算候補を集める
void collectKingDefenseUnwinds(const shogi::Position& current, int kingSq, bool includeSacrifice,
                               std::mt19937_64& rng, std::vector<DefenseUnwind>& out)
{
    const int kr = shogi::square_row(kingSq);
    const int kc = shogi::square_col(kingSq);
    for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
            if (dr == 0 && dc == 0) continue;
            const int pr = kr + dr;
            const int pc = kc + dc;
            if (!shogi::is_on_board(pr, pc)) continue;
            const int prevKingSq = shogi::make_square(pr, pc);
            if (!shogi::is_empty(current.piece_at(prevKingSq))) continue;

            const QString defUsi = makeMoveUsi(prevKingSq, kingSq, false);

            shogi::Position escapePos = current;
            escapePos.set_piece(kingSq, Color::White, PieceType::Empty);
            escapePos.set_piece(prevKingSq, Color::White, PieceType::King);
            if (!findBlackCheckers(escapePos, prevKingSq).empty()) {
                out.push_back({escapePos, defUsi, QStringLiteral("retro_escape"), true});
            }

            if (!includeSacrifice) continue;
            std::vector<PieceType> sacTypes = checkingPieceTypesFor(kingSq, prevKingSq, escapePos);
            shuffleList(sacTypes, rng);
            for (std::size_t i = 0; i < sacTypes.size() && i < 4; ++i) {
                shogi::Position sacPos = escapePos;
                sacPos.set_piece(kingSq, Color::Black, sacTypes[i]);
                const auto checkers = findBlackCheckers(sacPos, prevKingSq);
                if (!checkers.empty() && checkers.size() <= 2) {
                    out.push_back({sacPos, defUsi, QStringLiteral("retro_kingsac"), false});
                }
            }
        }
    }
}

/// 玉方の合駒打ち・移動合・取り返し（捨駒）の逆算候補を集める
void collectPieceDefenseUnwinds(const shogi::Position& current, int kingSq, bool includeSacrifice,
                                std::mt19937_64& rng, std::vector<DefenseUnwind>& out)
{
    std::vector<int> defenderSquares;
    Bitboard whites = current.color_bb(Color::White);
    while (whites.any()) {
        const int sq = whites.pop_lsb();
        if (sq == kingSq) continue;
        defenderSquares.push_back(sq);

        // 合駒打ちの逆算（生駒のみ）
        const PieceType pt = shogi::piece_type(current.piece_at(sq));
        if (!shogi::is_promoted(pt)) {
            shogi::Position noInterpose = current;
            noInterpose.set_piece(sq, Color::White, PieceType::Empty);
            const auto checkers = findBlackCheckers(noInterpose, kingSq);
            if (!checkers.empty() && checkers.size() <= 2) {
                out.push_back({noInterpose, makeDropUsi(pt, sq), QStringLiteral("retro_dropint"), true});
            }
        }
    }

    shuffleList(defenderSquares, rng);
    for (const int dstSq : defenderSquares) {
        const PieceType landedType = shogi::piece_type(current.piece_at(dstSq));
        std::vector<std::pair<PieceType, bool>> defOrigins;
        defOrigins.push_back({landedType, false});
        if (shogi::is_promoted(landedType)) {
            defOrigins.push_back({shogi::unpromote(landedType), true});
        }

        shogi::Position cleared = current;
        cleared.set_piece(dstSq, Color::White, PieceType::Empty);

        int addedForDef = 0;
        for (const auto& [origType, wasPromoted] : defOrigins) {
            // 後手 origType が src -> dstSq に届く ⇔ 先手 origType が dstSq -> src に届く
            Bitboard reach = cleared.attacks_from(dstSq, origType, Color::Black, cleared.occupied());
            std::vector<int> candidateSrcs;
            while (reach.any()) {
                const int srcSq = reach.pop_lsb();
                if (srcSq == dstSq || !shogi::is_empty(cleared.piece_at(srcSq))) continue;
                if (wasPromoted && !canPromoteMove(Color::White, origType, srcSq, dstSq)) continue;
                if (shogi::must_promote(origType, Color::White, shogi::square_row(srcSq))) continue;
                candidateSrcs.push_back(srcSq);
            }
            shuffleList(candidateSrcs, rng);

            for (const int srcSq : candidateSrcs) {
                if (addedForDef >= 6) break;
                shogi::Position movedBack = cleared;
                movedBack.set_piece(srcSq, Color::White, origType);
                const QString defUsi = makeMoveUsi(srcSq, dstSq, wasPromoted);

                const auto checkers = findBlackCheckers(movedBack, kingSq);
                if (!checkers.empty() && checkers.size() <= 2) {
                    out.push_back({movedBack, defUsi, QStringLiteral("retro_moveint"), true});
                    ++addedForDef;
                }

                if (!includeSacrifice) continue;
                std::vector<PieceType> sacTypes = checkingPieceTypesFor(dstSq, kingSq, movedBack);
                shuffleList(sacTypes, rng);
                for (std::size_t si = 0; si < sacTypes.size() && si < 2; ++si) {
                    shogi::Position recapPos = movedBack;
                    recapPos.set_piece(dstSq, Color::Black, sacTypes[si]);
                    const auto recapCheckers = findBlackCheckers(recapPos, kingSq);
                    if (!recapCheckers.empty() && recapCheckers.size() <= 2) {
                        out.push_back({recapPos, defUsi, QStringLiteral("retro_recap"), false});
                        ++addedForDef;
                    }
                }
            }
        }
    }
}

/// ランダムな0手詰み上がり候補局面を1つ組み立てる
bool buildRandomMateEnding(const Limits& limits, std::mt19937_64& rng, shogi::Position& pos)
{
    pos.clear_board();
    int kingRow = 0;
    int kingCol = 0;
    if (randChance(rng, 55)) {
        const int edge = randInt(rng, 0, 3);
        if (edge == 0) {
            kingRow = randInt(rng, 0, 1);
            kingCol = randInt(rng, 0, 8);
        } else if (edge == 1) {
            kingRow = randInt(rng, 7, 8);
            kingCol = randInt(rng, 0, 8);
        } else if (edge == 2) {
            kingRow = randInt(rng, 0, 8);
            kingCol = randInt(rng, 0, 1);
        } else {
            kingRow = randInt(rng, 0, 8);
            kingCol = randInt(rng, 7, 8);
        }
    } else {
        kingRow = randInt(rng, 1, 7);
        kingCol = randInt(rng, 1, 7);
    }
    const int kingSq = shogi::make_square(kingRow, kingCol);
    pos.set_piece(kingSq, Color::White, PieceType::King);

    // 1. 王手をかける主力攻め駒を1枚配置
    std::vector<std::pair<int, PieceType>> checkerPlacements;
    for (int dr = -2; dr <= 2; ++dr) {
        for (int dc = -2; dc <= 2; ++dc) {
            if (dr == 0 && dc == 0) continue;
            const int r = kingRow + dr;
            const int c = kingCol + dc;
            if (!shogi::is_on_board(r, c)) continue;
            const int sq = shogi::make_square(r, c);
            for (const PieceType pt : checkingPieceTypesFor(sq, kingSq, pos)) {
                checkerPlacements.push_back({sq, pt});
            }
        }
    }
    if (checkerPlacements.empty()) return false;
    const auto chosenChecker = checkerPlacements[static_cast<std::size_t>(
        randInt(rng, 0, static_cast<int>(checkerPlacements.size()) - 1))];
    pos.set_piece(chosenChecker.first, Color::Black, chosenChecker.second);

    // 2. 王手駒を支える・玉の逃げ道を塞ぐ攻め駒を 1〜4 枚配置
    const int extraAttackers = randInt(rng, 1, std::min(4, std::max(1, limits.maxAttackPieces - 1)));
    for (int i = 0; i < extraAttackers; ++i) {
        for (int tries = 0; tries < 20; ++tries) {
            const int r = kingRow + randInt(rng, -2, 2);
            const int c = kingCol + randInt(rng, -2, 2);
            if (!shogi::is_on_board(r, c)) continue;
            const int sq = shogi::make_square(r, c);
            if (!shogi::is_empty(pos.piece_at(sq))) continue;
            PieceType pt = randomUsefulPiece(rng);
            if (shogi::can_promote(pt) && (shogi::must_promote(pt, Color::Black, r) || randChance(rng, 30))) {
                pt = shogi::promote(pt);
            }
            if (shogi::must_promote(pt, Color::Black, r)) continue;
            pos.set_piece(sq, Color::Black, pt);
            break;
        }
    }

    // 3. 玉の周囲に残った逃げマスの一部を玉方壁駒で埋める
    const int maxWall = std::min(4, limits.maxDefendPieces);
    const int walls = maxWall > 0 ? randInt(rng, 0, maxWall) : 0;
    std::vector<int> adjEmpty;
    for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
            if (dr == 0 && dc == 0) continue;
            const int r = kingRow + dr;
            const int c = kingCol + dc;
            if (!shogi::is_on_board(r, c)) continue;
            const int sq = shogi::make_square(r, c);
            if (shogi::is_empty(pos.piece_at(sq))) adjEmpty.push_back(sq);
        }
    }
    shuffleList(adjEmpty, rng);
    static constexpr PieceType kWallPieces[] = {
        PieceType::Pawn, PieceType::Lance, PieceType::Knight, PieceType::Silver, PieceType::Gold
    };
    for (int w = 0; w < walls && static_cast<std::size_t>(w) < adjEmpty.size(); ++w) {
        const int sq = adjEmpty[static_cast<std::size_t>(w)];
        const int r = shogi::square_row(sq);
        PieceType pt = kWallPieces[static_cast<std::size_t>(
            randInt(rng, 0, static_cast<int>(std::size(kWallPieces)) - 1))];
        if (shogi::must_promote(pt, Color::White, r)) {
            if (shogi::can_promote(pt)) pt = shogi::promote(pt);
            else continue;
        }
        pos.set_piece(sq, Color::White, pt);
    }

    return finalizeSingleKingPosition(pos, Color::White, limits) && TsumePositionOps::isMateEnding(pos);
}

} // namespace

bool isMateEnding(const QString& sfen)
{
    return TsumePositionOps::isMateEnding(sfen);
}

bool hasImmediatePromotionZeroMode(const shogi::Position& pos, const QString& attackUsi)
{
    return isImmediatePromotionZeroMode(pos, attackUsi);
}

bool hasImmediatePromotionZeroMode(const QString& sfen, const QString& attackUsi)
{
    shogi::Position pos;
    if (!loadSingleKingProblem(sfen, pos)) return false;
    return isImmediatePromotionZeroMode(pos, attackUsi);
}

QString normalizeProblemSfen(const QString& sfen, bool addRemainingToDefenderHand)
{
    shogi::Position pos;
    if (!loadSingleKingProblem(sfen, pos)) return {};
    Limits unlimited;
    unlimited.maxAttackPieces = 40;
    unlimited.maxDefendPieces = 40;
    unlimited.maxTotalBoardPieces = 40;
    unlimited.addRemainingToDefenderHand = addRemainingToDefenderHand;
    if (!finalizeSingleKingPosition(pos, Color::Black, unlimited, false, true)) return {};
    if (pos.is_in_check(Color::White)) return {};
    return toSfenMoveOne(pos);
}

QList<EndingSeed> generateEndingSeeds(const Limits& limits, int count, std::mt19937_64& rng)
{
    QList<EndingSeed> results;
    results.reserve(std::max(0, count));
    QSet<QString> seen;
    const int maxAttempts = std::max(count * 80, 200);

    for (int attempt = 0; attempt < maxAttempts && results.size() < count; ++attempt) {
        shogi::Position pos;
        if (!buildRandomMateEnding(limits, rng, pos)) continue;
        const QString sfen = toSfenMoveOne(pos);
        if (seen.contains(sfen)) continue;

        QList<Candidate> reversed;
        QSet<QString> revSeen;
        unwindAttackCheck(pos, pos, QString(), QStringLiteral("ending"), limits, 6, rng, revSeen, reversed);
        if (reversed.isEmpty()) continue;

        EndingSeed seed;
        seed.endingSfen = sfen;
        seed.onePlyCandidates.reserve(reversed.size());
        bool hasUniqueOnePly = false;
        for (Candidate& cand : reversed) {
            shogi::Position candPos;
            const bool unique = loadSingleKingProblem(cand.sfen, candPos)
                && candPos.side_to_move() == Color::Black
                && !candPos.is_in_check(Color::White)
                && TsumePositionOps::findImmediateMates(candPos, 2).size() == 1;
            if (unique) hasUniqueOnePly = true;
            seed.onePlyCandidates.append(EndingOnePlyCandidate{std::move(cand), unique});
        }
        if (!hasUniqueOnePly && attempt < maxAttempts / 2) continue;

        seen.insert(sfen);
        results.append(std::move(seed));
    }
    return results;
}

QStringList generateMateEndings(const Limits& limits, int count, std::mt19937_64& rng)
{
    const QList<EndingSeed> seeds = generateEndingSeeds(limits, count, rng);
    QStringList results;
    results.reserve(seeds.size());
    for (const EndingSeed& seed : seeds) results.append(seed.endingSfen);
    return results;
}

QList<Candidate> reverseFromMateEnding(const QString& mateEndingSfen, const Limits& limits,
                                       int maxCandidates, std::mt19937_64& rng)
{
    QList<Candidate> out;
    if (maxCandidates <= 0) return out;
    shogi::Position targetPos;
    if (!loadSingleKingProblem(mateEndingSfen, targetPos)) return out;
    if (!TsumePositionOps::isMateEnding(targetPos)) return out;

    QSet<QString> seen;
    unwindAttackCheck(targetPos, targetPos, QString(), QStringLiteral("ending"), limits,
                      maxCandidates, rng, seen, out);
    return out;
}

QList<Candidate> generatePredecessors(const QString& sfen, const Limits& limits,
                                      int maxCandidates, std::mt19937_64& rng)
{
    return generatePredecessors(sfen, limits, maxCandidates, rng, PredecessorOptions{});
}

QList<Candidate> generatePredecessors(const QString& sfen, const Limits& limits,
                                      int maxCandidates, std::mt19937_64& rng,
                                      const PredecessorOptions& options)
{
    QList<Candidate> out;
    if (maxCandidates <= 0) return out;
    shogi::Position targetPos;
    if (!loadSingleKingProblem(sfen, targetPos)) return out;
    if (targetPos.side_to_move() != Color::Black || targetPos.is_in_check(Color::White)) return out;

    const int kingSq = targetPos.find_king(Color::White);
    if (kingSq < 0) return out;

    Limits effLimits = limits;
    if (options.zeroLossOnly) {
        effLimits.maxAttackPieces = std::min(limits.maxAttackPieces, countAttackPieces(targetPos));
    }

    const bool includeSacrifice = !options.zeroLossOnly;
    std::vector<DefenseUnwind> defenseUnwinds;
    collectKingDefenseUnwinds(targetPos, kingSq, includeSacrifice, rng, defenseUnwinds);
    collectPieceDefenseUnwinds(targetPos, kingSq, includeSacrifice, rng, defenseUnwinds);
    if (defenseUnwinds.empty()) return out;

    QSet<QString> seen;
    seen.insert(sfen);
    QList<Candidate> zeroModeFallback;

    auto expandList = [&](const std::vector<DefenseUnwind>& list, int cap) {
        if (list.empty() || out.size() >= cap) return;
        const int perDefenseCap = std::max(2, (cap - static_cast<int>(out.size()) + static_cast<int>(list.size()) - 1)
                                              / static_cast<int>(list.size()));
        for (const auto& du : list) {
            if (out.size() >= cap) break;
            const int targetSize = std::min(cap, static_cast<int>(out.size()) + perDefenseCap);
            unwindAttackCheck(du.checkedPos, targetPos, du.defenseUsi, du.tag, effLimits,
                              targetSize, rng, seen, out, &zeroModeFallback);
        }
        if (out.size() < cap) {
            for (const auto& du : list) {
                if (out.size() >= cap) break;
                unwindAttackCheck(du.checkedPos, targetPos, du.defenseUsi, du.tag, effLimits,
                                  cap, rng, seen, out, &zeroModeFallback);
            }
        }
    };

    if (options.preferZeroLoss && !options.zeroLossOnly) {
        std::vector<DefenseUnwind> zeroLossList;
        std::vector<DefenseUnwind> sacrificeList;
        for (auto& du : defenseUnwinds) {
            if (du.zeroLoss) zeroLossList.push_back(std::move(du));
            else sacrificeList.push_back(std::move(du));
        }
        shuffleList(zeroLossList, rng);
        shuffleList(sacrificeList, rng);
        // ゼロロス逆算に枠の約 75% を優先配分し、残りを捨て駒逆算・全逆算で補う
        const int zeroLossCap = sacrificeList.empty()
            ? maxCandidates
            : std::max(2, (maxCandidates * 3) / 4);
        expandList(zeroLossList, zeroLossCap);
        expandList(sacrificeList, maxCandidates);
        if (out.size() < maxCandidates) expandList(zeroLossList, maxCandidates);
    } else {
        shuffleList(defenseUnwinds, rng);
        expandList(defenseUnwinds, maxCandidates);
    }

    // 非ゼロモード候補が1件も得られなかった特殊局面だけ、退避候補からフォールバックを許す
    if (out.isEmpty() && !zeroModeFallback.isEmpty()) {
        for (const auto& cand : std::as_const(zeroModeFallback)) {
            if (out.size() >= maxCandidates) break;
            out.append(cand);
        }
    }
    return out;
}

std::optional<SuffixSlice> sliceToTargetLength(const QString& sfen, const QStringList& pv, int targetMoves)
{
    if (targetMoves < 1 || targetMoves % 2 == 0) return std::nullopt;
    // 生成できる手数より長い手順は指さない（除外ファイル・途中保存の手順は外から来る）
    if (pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return std::nullopt;
    const int pvSize = static_cast<int>(pv.size());
    if (pvSize < targetMoves || pvSize % 2 == 0) return std::nullopt;
    const int skip = pvSize - targetMoves;
    if (skip % 2 != 0) return std::nullopt;

    shogi::Position pos;
    if (!loadSingleKingProblem(sfen, pos)) return std::nullopt;
    if (pos.side_to_move() != Color::Black || pos.is_in_check(Color::White)) return std::nullopt;

    for (int i = 0; i < skip; ++i) {
        const bool isAttack = (i % 2 == 0);
        if (!TsumePositionOps::tryApplyUsiMove(pos, pv.at(i))) return std::nullopt;
        if (isAttack && !pos.is_in_check(Color::White)) return std::nullopt;
        if (!isAttack && pos.is_in_check(Color::White)) return std::nullopt;
    }

    Limits unlimited;
    unlimited.maxAttackPieces = 40;
    unlimited.maxDefendPieces = 40;
    unlimited.maxTotalBoardPieces = 40;
    unlimited.addRemainingToDefenderHand = true;
    if (!finalizeSingleKingPosition(pos, Color::Black, unlimited, false, true)) return std::nullopt;
    if (pos.is_in_check(Color::White)) return std::nullopt;

    const QString slicedSfen = toSfenMoveOne(pos);
    const QStringList slicedPv = pv.mid(skip);
    if (!TsumeLineMetrics::analyzeLine(slicedSfen, slicedPv)) return std::nullopt;
    return SuffixSlice{slicedSfen, slicedPv};
}

} // namespace TsumeRetrogradeOps
