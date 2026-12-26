/// @file tsumeexonsplicer.cpp
/// @brief De Bruijn 局所 k-mer 索引と DMRG 左掃引逆適用による長手数詰将棋キメラ合成の実装

#include "tsumeexonsplicer.h"

#include "tsumeeditrandom.h"
#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace TsumeExonSplicer {
namespace {

using shogi::Color;
using TsumePositionOps::countAttackPieces;

std::vector<std::size_t> selectIntronCandidates(const std::vector<std::size_t>& bucket,
                                                const std::vector<IntronExon>& introns,
                                                std::mt19937_64& rng)
{
    std::vector<std::size_t> cids = bucket;
    std::sort(cids.begin(), cids.end(), [&](std::size_t a, std::size_t b) {
        const IntronExon& ia = introns[a];
        const IntronExon& ib = introns[b];
        const bool aSame = (ia.kingDr == 0 && ia.kingDc == 0);
        const bool bSame = (ib.kingDr == 0 && ib.kingDc == 0);
        if (aSame != bSame) return aSame > bSame;
        if (ia.netAttackDelta != ib.netAttackDelta) return ia.netAttackDelta < ib.netAttackDelta;
        return ia.plies > ib.plies;
    });
    if (cids.size() > 12) {
        TsumeEditRandom::shuffleRange(cids.begin() + 4, cids.end(), rng);
        cids.resize(12);
    }
    return cids;
}

} // namespace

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
        TsumeEditRandom::shuffleList(b, rng);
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

        const std::vector<std::size_t> cids = selectIntronCandidates(it->second, m_introns, rng);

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
