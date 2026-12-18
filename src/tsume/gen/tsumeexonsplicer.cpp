/// @file tsumeexonsplicer.cpp
/// @brief De Bruijn 局所 k-mer 索引と DMRG 左掃引逆適用による長手数詰将棋キメラ合成の実装

#include "tsumeexonsplicer.h"

#include "tsumeeditboard.h"
#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"
#include "usimove.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace TsumeExonSplicer {
namespace {

using shogi::Color;
using shogi::PieceType;
using TsumePositionOps::countAttackPieces;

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

/// 1 手の USI 指し手を PrefixStep へ展開し cur を進める共通ヘルパ
bool parseAndApplyPrefixStep(shogi::Position& cur, const QString& mv, bool requireCheckAlternation,
                             PrefixStep& stepOut, bool* isSacrificeOut = nullptr)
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

} // namespace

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

std::uint64_t ExonIndex::wideJunctionKey(int kingSq, int lastToSq, int lastLandedPiece)
{
    return (static_cast<std::uint64_t>(kingSq) << 20)
         | (static_cast<std::uint64_t>(lastToSq) << 10)
         | static_cast<std::uint64_t>(lastLandedPiece + 64);
}

void ExonIndex::clear()
{
    m_donorCount = 0;
    m_zeroLossExonCount = 0;
    m_exons.clear();
    m_byKmer3x3.clear();
    m_byWideKey.clear();
    m_seenExonSigs.clear();
    m_introns.clear();
    m_byIntronEndKmer.clear();
    m_seenIntronSigs.clear();
}

void ExonIndex::indexCompactIntrons(const std::vector<shogi::Position>& states,
                                    const std::vector<PrefixStep>& steps,
                                    const QString& donorLineage, bool mirrored)
{
    constexpr int kMaxBucketIntrons = 48;
    const int nSteps = static_cast<int>(steps.size());
    for (int t = 0; t + 2 <= nSteps; t += 2) {
        const shogi::Position& pA = states[static_cast<std::size_t>(t)];
        const int kA = pA.find_king(Color::White);
        if (kA < 0) continue;
        const int atkA = countAttackPieces(pA);
        for (const int len : {2, 4, 6, 8}) {
            if (t + len > nSteps) break;
            const shogi::Position& pB = states[static_cast<std::size_t>(t + len)];
            const int kB = pB.find_king(Color::White);
            if (kB < 0) continue;
            const int dr = shogi::square_row(kB) - shogi::square_row(kA);
            const int dc = shogi::square_col(kB) - shogi::square_col(kA);
            if (std::abs(dr) > 1 || std::abs(dc) > 1) continue;
            const int dAtk = atkA - countAttackPieces(pB);
            if (dAtk > 1) continue;
            if (countBoardDiffSquares(pA, pB) > 4) continue;

            const std::uint64_t endK = kmer3x3WithKing(pB);
            if (endK == 0) continue;
            auto& bucket = m_byIntronEndKmer[endK];
            if (static_cast<int>(bucket.size()) >= kMaxBucketIntrons) continue;

            const std::string sig = std::to_string(endK) + "|" + std::to_string(len) + "|"
                + steps[static_cast<std::size_t>(t)].usi + "|"
                + steps[static_cast<std::size_t>(t + len - 1)].usi;
            if (!m_seenIntronSigs.insert(sig).second) continue;

            IntronExon intron;
            intron.plies = len;
            intron.netAttackDelta = dAtk;
            intron.kingDr = dr;
            intron.kingDc = dc;
            intron.mirrored = mirrored;
            intron.endKmer3x3King = endK;
            intron.donorLineage = donorLineage;
            intron.steps.assign(steps.begin() + t, steps.begin() + t + len);
            const std::size_t idx = m_introns.size();
            m_introns.push_back(std::move(intron));
            bucket.push_back(idx);
        }
    }
}

bool ExonIndex::indexDonorSequence(const shogi::Position& startPos, const QStringList& pv,
                                   const QString& donorLineage, int minPrefixPlies, int maxPrefixPlies,
                                   bool mirrored)
{
    const int pvSize = static_cast<int>(pv.size());
    const int clampedMin = std::max(2, (minPrefixPlies % 2 == 0) ? minPrefixPlies : (minPrefixPlies + 1));
    const int clampedMax = std::min(maxPrefixPlies, pvSize - 3);
    if (clampedMin > clampedMax) return false;

    shogi::Position pos = startPos;
    const int startAttack = countAttackPieces(pos);
    std::vector<shogi::Position> states;
    states.reserve(static_cast<std::size_t>(clampedMax + 1));
    states.push_back(pos);
    std::vector<PrefixStep> accSteps;
    accSteps.reserve(static_cast<std::size_t>(clampedMax));
    std::string moveSig;
    int sacrifices = 0;
    bool addedAny = false;

    for (int i = 0; i < clampedMax; ++i) {
        PrefixStep step;
        bool isSacrifice = false;
        if (!parseAndApplyPrefixStep(pos, pv.at(i), true, step, &isSacrifice)) break;
        if (isSacrifice) ++sacrifices;

        accSteps.push_back(step);
        states.push_back(pos);
        moveSig += step.usi;
        moveSig.push_back(';');

        const int len = i + 1;
        if (len < clampedMin || len % 2 != 0) continue;
        const int endKingSq = pos.find_king(Color::White);
        if (endKingSq < 0) break;
        const std::uint64_t kmer = kmer3x3WithKing(pos);
        if (kmer == 0) continue;

        std::string exonSig = std::to_string(kmer);
        exonSig.push_back('|');
        exonSig += moveSig;
        if (!m_seenExonSigs.insert(exonSig).second) continue;

        PrefixExon exon;
        exon.plies = len;
        exon.endKingSq = endKingSq;
        exon.lastToSq = step.toSq;
        exon.lastLandedPiece = pos.piece_at(step.toSq);
        exon.netAttackDelta = startAttack - countAttackPieces(pos);
        exon.sacrifices = sacrifices;
        exon.mirrored = mirrored;
        exon.kmer3x3King = kmer;
        exon.donorLineage = donorLineage;
        exon.steps = accSteps;

        if (exon.netAttackDelta <= 0) ++m_zeroLossExonCount;
        const std::size_t exonIdx = m_exons.size();
        m_exons.push_back(std::move(exon));
        m_byKmer3x3[kmer].push_back(exonIdx);
        m_byWideKey[wideJunctionKey(endKingSq, step.toSq, m_exons[exonIdx].lastLandedPiece)].push_back(exonIdx);
        addedAny = true;
    }
    if (accSteps.size() >= 2 && pvSize >= 11) {
        indexCompactIntrons(states, accSteps, donorLineage, mirrored);
    }
    return addedAny;
}

bool ExonIndex::addDonorLine(const QString& rawLine, int minPrefixPlies, int maxPrefixPlies, bool includeMirrored)
{
    const auto parsed = TsumeProblemLine::parse(rawLine, true);
    if (!parsed) return false;
    return addDonorLine(*parsed, minPrefixPlies, maxPrefixPlies, includeMirrored);
}

bool ExonIndex::addDonorLine(const TsumeProblemLine& line, int minPrefixPlies, int maxPrefixPlies, bool includeMirrored)
{
    const int pvSize = line.plies();
    if (pvSize < 5 || pvSize % 2 == 0 || pvSize > TsumeGeneratorLimits::kMaxTargetMoves) return false;
    if (line.startPosition.side_to_move() != Color::Black || line.startPosition.is_in_check(Color::White)) return false;

    const QString donorLineage = lineageKeyTail8(line.startPosition, line.pv);
    bool addedAny = indexDonorSequence(line.startPosition, line.pv, donorLineage,
                                       minPrefixPlies, maxPrefixPlies, false);
    if (includeMirrored) {
        if (const auto mirroredPv = mirrorPvHorizontal(line.pv)) {
            const shogi::Position mirroredPos = mirrorPositionHorizontal(line.startPosition);
            addedAny = indexDonorSequence(mirroredPos, *mirroredPv, donorLineage,
                                          minPrefixPlies, maxPrefixPlies, true) || addedAny;
        }
    }
    if (addedAny) ++m_donorCount;
    return addedAny;
}

QList<SplicedCandidate> ExonIndex::spliceOntoLine(const QString& suffixLine, const Options& options,
                                                  std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    const auto parsed = TsumeProblemLine::parse(suffixLine, true);
    if (!parsed || !parsed->hasOddMoves()) return {};
    const QString suffixLineage = lineageKeyTail8(parsed->startPosition, parsed->pv);
    return spliceOntoLine(*parsed, suffixLineage, options, rng, externalSeen);
}

QList<SplicedCandidate> ExonIndex::spliceOntoLine(const TsumeProblemLine& line, const QString& suffixLineage,
                                                  const Options& options, std::mt19937_64& rng,
                                                  QSet<QString>* externalSeen) const
{
    if (!line.hasOddMoves()) return {};
    return spliceOntoPosition(line.startPosition, line.plies(), suffixLineage, options, rng, externalSeen);
}

std::vector<std::size_t> ExonIndex::collectOrderedCandidates(const shogi::Position& targetPos, int suffixPlies,
                                                             const QString& suffixLineage, const Options& options,
                                                             std::mt19937_64& rng) const
{
    std::vector<std::size_t> rawIndices;
    if (!options.useWideJunction) {
        const auto it = m_byKmer3x3.find(kmer3x3WithKing(targetPos));
        if (it == m_byKmer3x3.end()) return {};
        rawIndices = it->second;
    } else {
        const int kingSq = targetPos.find_king(Color::White);
        if (kingSq < 0) return {};
        std::unordered_set<std::size_t> dedupIdx;
        for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
            const int pc = targetPos.piece_at(sq);
            if (shogi::is_empty(pc)) continue;
            const auto it = m_byWideKey.find(wideJunctionKey(kingSq, sq, pc));
            if (it == m_byWideKey.end()) continue;
            for (const std::size_t idx : it->second) {
                if (dedupIdx.insert(idx).second) rawIndices.push_back(idx);
            }
        }
    }
    if (rawIndices.empty()) return {};

    // 優先度バケット（0: 最優先 .. 3: 低優先）へ振り分け、各バケット内をシャッフルして多様性を保つ
    std::vector<std::size_t> buckets[4];
    for (const std::size_t idx : rawIndices) {
        const PrefixExon& exon = m_exons[idx];
        const int expected = suffixPlies + exon.plies;
        if (options.targetMoves > 0) {
            if (expected != options.targetMoves) continue;
        } else if (expected < options.minTargetMoves || expected > options.maxTargetMoves) {
            continue;
        }
        const bool isCross = !suffixLineage.isEmpty() && !exon.donorLineage.isEmpty()
                          && (exon.donorLineage != suffixLineage);
        int bucket = 3;
        if (options.preferZeroLoss) {
            if (isCross && exon.netAttackDelta <= 0) bucket = 0;
            else if (exon.netAttackDelta <= 0 || (isCross && exon.netAttackDelta <= 1)) bucket = 1;
            else if (isCross) bucket = 2;
        } else {
            bucket = (options.preferCrossLineage && isCross) ? 0 : 1;
        }
        buckets[bucket].push_back(idx);
    }

    std::vector<std::size_t> ordered;
    for (auto& b : buckets) {
        if (b.empty()) continue;
        std::shuffle(b.begin(), b.end(), rng);
        ordered.insert(ordered.end(), b.begin(), b.end());
    }
    return ordered;
}

QList<SplicedCandidate> ExonIndex::spliceOntoPosition(const QString& suffixSfen, int suffixPlies,
                                                      const QString& suffixLineage, const Options& options,
                                                      std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    shogi::Position targetPos;
    if (!TsumePositionOps::loadSingleKingProblem(suffixSfen, targetPos)) return {};
    return spliceOntoPosition(targetPos, suffixPlies, suffixLineage, options, rng, externalSeen);
}

QList<SplicedCandidate> ExonIndex::spliceOntoPosition(const shogi::Position& targetPos, int suffixPlies,
                                                      const QString& suffixLineage, const Options& options,
                                                      std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    QList<SplicedCandidate> out;
    if (m_exons.empty() || options.maxCandidates <= 0 || suffixPlies < 1 || suffixPlies % 2 == 0) {
        return out;
    }
    if (targetPos.side_to_move() != Color::Black || targetPos.is_in_check(Color::White)) return out;

    const std::vector<std::size_t> ordered =
        collectOrderedCandidates(targetPos, suffixPlies, suffixLineage, options, rng);
    if (ordered.empty()) return out;

    QSet<QString> localSeen;
    QSet<QString>& seen = externalSeen ? *externalSeen : localSeen;
    const QString normTarget = TsumePositionOps::toSfenMoveOne(targetPos);

    for (const std::size_t idx : ordered) {
        if (out.size() >= options.maxCandidates) break;
        const PrefixExon& exon = m_exons[idx];
        const std::optional<shogi::Position> chimera = unwindLeftSweep(targetPos, exon.steps, options.limits);
        if (!chimera) continue;

        const QString chimeraSfen = TsumePositionOps::toSfenMoveOne(*chimera);
        if (chimeraSfen == normTarget || seen.contains(chimeraSfen)) continue;

        if (options.filterZeroMode && !exon.steps.empty()) {
            const QString firstMove = QString::fromStdString(exon.steps.front().usi);
            if (TsumeRetrogradeOps::hasImmediatePromotionZeroMode(*chimera, firstMove)) {
                continue;
            }
        }

        seen.insert(chimeraSfen);
        SplicedCandidate cand;
        cand.sfen = chimeraSfen;
        cand.expectedPlies = suffixPlies + exon.plies;
        cand.prefixPlies = exon.plies;
        cand.suffixPlies = suffixPlies;
        cand.netAttackDelta = exon.netAttackDelta;
        cand.crossLineage = !suffixLineage.isEmpty() && !exon.donorLineage.isEmpty()
                         && (exon.donorLineage != suffixLineage);
        cand.mirroredDonor = exon.mirrored;
        cand.expectedPrefix.reserve(static_cast<qsizetype>(exon.steps.size()));
        for (const PrefixStep& s : exon.steps) {
            cand.expectedPrefix.append(QString::fromStdString(s.usi));
        }
        out.append(std::move(cand));
    }

    return out;
}

QList<SplicedCandidate> ExonIndex::spliceInfixOntoLine(const QString& suffixLine, const Options& options,
                                                       std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    const auto parsed = TsumeProblemLine::parse(suffixLine, true);
    if (!parsed) return {};
    const QString suffixLineage = lineageKeyTail8(parsed->startPosition, parsed->pv);
    return spliceInfixOntoLine(*parsed, suffixLineage, options, rng, externalSeen);
}

QList<SplicedCandidate> ExonIndex::spliceInfixOntoLine(const TsumeProblemLine& line, const QString& suffixLineage,
                                                       const Options& options, std::mt19937_64& rng,
                                                       QSet<QString>* externalSeen) const
{
    QList<SplicedCandidate> out;
    if (m_introns.empty() || options.maxCandidates <= 0) return out;

    const int suffixPlies = line.plies();
    const int maxCut = std::min(16, suffixPlies - 11);
    if (suffixPlies < 13 || suffixPlies % 2 == 0 || maxCut < 2) return out;

    const shogi::Position& startPos = line.startPosition;
    if (startPos.side_to_move() != Color::Black || startPos.is_in_check(Color::White)) return out;

    std::vector<shogi::Position> states;
    std::vector<PrefixStep> prefixSteps;
    if (!extractPrefixStates(startPos, line.pv, maxCut, states, prefixSteps)) return out;

    const int baseAtk = line.attackPieces > 0 ? line.attackPieces : countAttackPieces(startPos);
    const QString normStart = TsumePositionOps::toSfenMoveOne(startPos);
    QSet<QString> localSeen;
    QSet<QString>& seen = externalSeen ? *externalSeen : localSeen;

    for (int cut = 2; cut <= maxCut && out.size() < options.maxCandidates; cut += 2) {
        const shogi::Position& pt = states[static_cast<std::size_t>(cut)];
        const auto it = m_byIntronEndKmer.find(kmer3x3WithKing(pt));
        if (it == m_byIntronEndKmer.end() || it->second.empty()) continue;

        std::vector<std::size_t> cids = it->second;
        std::sort(cids.begin(), cids.end(), [&](std::size_t a, std::size_t b) {
            const IntronExon& ia = m_introns[a];
            const IntronExon& ib = m_introns[b];
            const bool aSame = (ia.kingDr == 0 && ia.kingDc == 0);
            const bool bSame = (ib.kingDr == 0 && ib.kingDc == 0);
            if (aSame != bSame) return aSame > bSame;
            if (ia.netAttackDelta != ib.netAttackDelta) return ia.netAttackDelta < ib.netAttackDelta;
            return ia.plies > ib.plies;
        });
        if (cids.size() > 12) {
            std::shuffle(cids.begin() + 4, cids.end(), rng);
            cids.resize(12);
        }

        const std::vector<PrefixStep> origPrefix(prefixSteps.begin(), prefixSteps.begin() + cut);
        for (const std::size_t cid : cids) {
            if (out.size() >= options.maxCandidates) break;
            const IntronExon& intron = m_introns[cid];
            const int expected = suffixPlies + intron.plies;
            if (options.targetMoves > 0) {
                if (expected != options.targetMoves) continue;
            } else if (expected < options.minTargetMoves || expected > options.maxTargetMoves) {
                continue;
            }
            const bool isCross = !suffixLineage.isEmpty() && !intron.donorLineage.isEmpty()
                              && (intron.donorLineage != suffixLineage);
            if (options.preferCrossLineage && !isCross) continue;

            const auto unwoundIntron = unwindLeftSweep(pt, intron.steps, options.limits);
            if (!unwoundIntron) continue;
            const auto shiftedPref = shiftPrefixSteps(origPrefix, -intron.kingDr, -intron.kingDc);
            if (!shiftedPref) continue;
            const auto stitchedRoot = unwindLeftSweep(*unwoundIntron, *shiftedPref, options.limits);
            if (!stitchedRoot) continue;

            const QString candSfen = TsumePositionOps::toSfenMoveOne(*stitchedRoot);
            if (candSfen == normStart || seen.contains(candSfen)) continue;
            if (options.filterZeroMode && !shiftedPref->empty()) {
                if (TsumeRetrogradeOps::hasImmediatePromotionZeroMode(
                        *stitchedRoot, QString::fromStdString(shiftedPref->front().usi))) {
                    continue;
                }
            }

            seen.insert(candSfen);
            SplicedCandidate cand;
            cand.sfen = candSfen;
            cand.expectedPlies = expected;
            cand.prefixPlies = intron.plies;
            cand.suffixPlies = suffixPlies;
            cand.netAttackDelta = countAttackPieces(*stitchedRoot) - baseAtk;
            cand.hops = 1;
            cand.infixCutPly = cut;
            cand.crossLineage = isCross;
            cand.mirroredDonor = intron.mirrored;
            cand.spliceMode = QStringLiteral("infix");
            for (const PrefixStep& s : *shiftedPref) cand.expectedPrefix.append(QString::fromStdString(s.usi));
            for (const PrefixStep& s : intron.steps) cand.expectedPrefix.append(QString::fromStdString(s.usi));
            out.append(std::move(cand));
        }
    }
    return out;
}

QList<SplicedCandidate> ExonIndex::spliceFbaTwoHopOntoLine(const QString& suffixLine, const Options& options,
                                                           std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    const auto parsed = TsumeProblemLine::parse(suffixLine, true);
    if (!parsed || !parsed->hasOddMoves()) return {};
    const QString suffixLineage = lineageKeyTail8(parsed->startPosition, parsed->pv);
    return spliceFbaTwoHopOntoLine(*parsed, suffixLineage, options, rng, externalSeen);
}

QList<SplicedCandidate> ExonIndex::spliceFbaTwoHopOntoLine(const TsumeProblemLine& line, const QString& suffixLineage,
                                                           const Options& options, std::mt19937_64& rng,
                                                           QSet<QString>* externalSeen) const
{
    if (!line.hasOddMoves()) return {};
    return spliceFbaTwoHopOntoPosition(line.startPosition, line.plies(), suffixLineage, options, rng, externalSeen);
}

QList<SplicedCandidate> ExonIndex::spliceFbaTwoHopOntoPosition(const QString& suffixSfen, int suffixPlies,
                                                               const QString& suffixLineage, const Options& options,
                                                               std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    shogi::Position targetPos;
    if (!TsumePositionOps::loadSingleKingProblem(suffixSfen, targetPos)) return {};
    return spliceFbaTwoHopOntoPosition(targetPos, suffixPlies, suffixLineage, options, rng, externalSeen);
}

QList<SplicedCandidate> ExonIndex::spliceFbaTwoHopOntoPosition(const shogi::Position& targetPos, int suffixPlies,
                                                               const QString& suffixLineage, const Options& options,
                                                               std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    QList<SplicedCandidate> out;
    if (m_exons.empty() || options.maxCandidates <= 0 || suffixPlies < 1 || suffixPlies % 2 == 0) {
        return out;
    }
    if (targetPos.side_to_move() != Color::Black || targetPos.is_in_check(Color::White)) return out;

    const int baseAtk = countAttackPieces(targetPos);
    const int maxTarget = (options.targetMoves > 0) ? options.targetMoves : options.maxTargetMoves;
    if (suffixPlies + 4 > maxTarget) return out;

    // 1ホップ目：3x3 高精度接点・ゼロロス／低駒増の中間局面を最大4個生成する
    Options hop1Opts = options;
    hop1Opts.targetMoves = 0;
    hop1Opts.minTargetMoves = suffixPlies + 2;
    hop1Opts.maxTargetMoves = maxTarget - 2;
    hop1Opts.maxCandidates = 6;
    hop1Opts.preferZeroLoss = true;
    hop1Opts.useWideJunction = false;
    QSet<QString> hop1LocalSeen;
    const QList<SplicedCandidate> hop1List =
        spliceOntoPosition(targetPos, suffixPlies, suffixLineage, hop1Opts, rng, &hop1LocalSeen);

    int expandedHop1 = 0;
    for (const SplicedCandidate& h1 : hop1List) {
        if (out.size() >= options.maxCandidates || expandedHop1 >= 4) break;
        if (h1.netAttackDelta > 1) continue;
        ++expandedHop1;

        Options hop2Opts = options;
        hop2Opts.maxCandidates = std::max(1, options.maxCandidates - static_cast<int>(out.size()));
        hop2Opts.preferZeroLoss = true;
        hop2Opts.useWideJunction = false;
        const QList<SplicedCandidate> hop2List =
            spliceOntoPosition(h1.sfen, h1.expectedPlies, suffixLineage, hop2Opts, rng, externalSeen);

        for (SplicedCandidate cand : hop2List) {
            shogi::Position finalPos;
            if (!TsumePositionOps::loadSingleKingProblem(cand.sfen, finalPos)) continue;
            cand.prefixPlies = h1.prefixPlies + cand.prefixPlies;
            cand.suffixPlies = suffixPlies;
            cand.netAttackDelta = countAttackPieces(finalPos) - baseAtk;
            cand.hops = 2;
            cand.crossLineage = h1.crossLineage || cand.crossLineage;
            cand.mirroredDonor = h1.mirroredDonor || cand.mirroredDonor;
            cand.spliceMode = QStringLiteral("fba_2hop");
            cand.expectedPrefix.append(h1.expectedPrefix);
            out.append(std::move(cand));
            if (out.size() >= options.maxCandidates) break;
        }
    }
    return out;
}

} // namespace TsumeExonSplicer
