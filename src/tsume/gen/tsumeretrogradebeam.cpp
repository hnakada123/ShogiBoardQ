/// @file tsumeretrogradebeam.cpp
/// @brief 逆算生成の探索の状態と、候補の供給・保存と復元の実装

#include "tsumeretrogradebeam.h"

#include "tsumeeditrandom.h"
#include "tsumegeneratorlimits.h"
#include "tsumelineio.h"
#include "tsumepositionedits.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr std::size_t kMaxRepairQueue = 256;
constexpr int kLongPlies = TsumeGeneratorLimits::kLongPliesThreshold;

QString cookPair(const QString& a, const QString& b)
{
    return std::min(a, b) + QLatin1Char('|') + std::max(a, b);
}

/// Well-Tempered Metadynamics パラメータ（上限を 1回展開ペナルティ以下に抑え、枯渇親への固執を数学的に防ぐ）
constexpr double kCvInitialHeight = 6.0;
constexpr double kCvDeltaT = 24.0;
} // namespace

void TsumeRetrogradeBeam::reset(const Config& config)
{
    m_config = config;
    m_stats = Stats{};
    m_frontier.clear();
    m_repairQueue.clear();
    m_evalQueue.clear();
    m_pendingCertify.clear();
    m_visited.clear();
    m_diversity.clear();
    m_certifiedQueuedOrDone.clear();
    m_foundPositions.clear();
    m_exonIndex.clear();
    m_cvBias.clear();
    m_portfolio.clear();
    m_patterns = {};
    m_cookCounts.clear();
}

double TsumeRetrogradeBeam::portfolioAdjustmentFor(const Node& node) const
{
    if (!m_config.enablePortfolioEconomics) return 0.0;
    TsumeRetrogradePortfolio::Query q;
    q.lineage = node.lineage;
    q.feature = TsumeRetrogradePortfolio::SpatialFeature::make(
        node.initialKingFile, node.initialKingRank, node.attackPieces, node.defendBoardPieces,
        node.sacrificeRatio, node.pieceEfficiency);
    q.plies = node.plies;
    q.targetMoves = m_config.targetMoves;
    q.kingFile = node.initialKingFile;
    q.attackPieces = node.attackPieces;
    q.defendBoardPieces = node.defendBoardPieces;
    q.pieceEfficiency = node.pieceEfficiency;
    q.maxAttackPieces = m_config.limits.maxAttackPieces;
    return m_portfolio.scoreAdjustment(q);
}

double TsumeRetrogradeBeam::cvBiasFor(int cvBin) const
{
    if (!m_config.enableWellTemperedCv || cvBin < 0) return 0.0;
    const auto it = m_cvBias.find(cvBin);
    return it != m_cvBias.end() ? it->second : 0.0;
}

void TsumeRetrogradeBeam::depositCvBias(int cvBin)
{
    if (!m_config.enableWellTemperedCv || cvBin < 0 || cvBin >= kCvBinCount) return;
    double& v = m_cvBias[cvBin];
    const double delta = kCvInitialHeight * std::exp(-v / kCvDeltaT);
    v = std::min(kCvMaxBias, v + delta);
}

void TsumeRetrogradeBeam::seedRng(std::uint64_t seed)
{
    m_rngSeedUsed = seed;
    m_rng.seed(m_rngSeedUsed);
    m_rngDraws = 0;
}

// ============================================================
// 種・除外
// ============================================================

void TsumeRetrogradeBeam::addExcludeLine(const QString& raw)
{
    QStringList pv;
    const QString norm = m_diversity.registerLine(
        raw, m_config.limits.addRemainingToDefenderHand, m_config.excludeSimilar, &pv);
    if (!norm.isEmpty()) {
        m_certifiedQueuedOrDone.insert(norm);
        if (m_config.targetMoves >= kLongPlies && pv.size() == m_config.targetMoves) m_patterns.observe(norm, pv);
        if (m_config.excludeSimilar && pv.size() >= 9) removeParentOf(norm, pv);
    }
}

void TsumeRetrogradeBeam::addDonorLine(const QString& raw)
{
    const int maxPrefix = std::clamp(m_config.targetMoves - 3, 2, 20);
    m_exonIndex.addDonorLine(raw, 2, maxPrefix);
}

void TsumeRetrogradeBeam::addDonorLine(const TsumeProblemLine& line)
{
    const int maxPrefix = std::clamp(m_config.targetMoves - 3, 2, 20);
    m_exonIndex.addDonorLine(line, 2, maxPrefix);
}

void TsumeRetrogradeBeam::addSeedLine(const QString& raw, bool exonsOnly)
{
    const auto parsed = TsumeLineIo::parseSfenMovesLine(raw);
    if (!parsed) return;

    if (exonsOnly) {
        if (!parsed->hasMoves || parsed->pv.size() < 5 || parsed->pv.size() % 2 == 0) return;
        const QString normalized = TsumeRetrogradeOps::normalizeProblemSfen(
            parsed->sfen, m_config.limits.addRemainingToDefenderHand);
        if (normalized.isEmpty()) return;
        if (const auto donor = TsumeProblemLine::fromSfenAndPv(normalized, parsed->pv)) {
            addDonorLine(*donor);
        }
        return;
    }

    if (parsed->hasMoves) {
        const QString normalized = TsumeRetrogradeOps::normalizeProblemSfen(
            parsed->sfen, m_config.limits.addRemainingToDefenderHand);
        if (!normalized.isEmpty()) {
            const auto problemLine = TsumeProblemLine::fromSfenAndPv(normalized, parsed->pv);
            // PV付きシード自身も De Bruijn エクソン辞書へ登録する（種同士のスプライス接合を可能にする）
            if (problemLine && parsed->pv.size() >= 5 && parsed->pv.size() % 2 == 1) {
                addDonorLine(*problemLine);
            }
            // 目標手数より長い手順はビームに入れないので、指して調べない
            if (problemLine && !parsed->pv.isEmpty() && parsed->pv.size() <= m_config.targetMoves) {
                const auto metrics = TsumeLineMetrics::analyzeLine(problemLine->startPosition, parsed->pv);
                if (metrics) {
                    markVisited(normalized);
                    addToFrontier(makeNode(normalized, parsed->pv, *metrics, true));
                    if (metrics->plies > m_stats.maxPliesReached) m_stats.maxPliesReached = metrics->plies;
                    return;
                }
            }
        }
    }

    if (!parsed->hasMoves && TsumeRetrogradeOps::isMateEnding(parsed->sfen)) {
        const auto reversed = TsumeRetrogradeOps::reverseFromMateEnding(parsed->sfen, m_config.limits, 8, m_rng);
        ++m_rngDraws;
        for (const auto& cand : reversed) {
            if (markVisited(cand.sfen)) {
                m_evalQueue.push_back({cand.sfen, cand.tag, 1, false});
                ++m_stats.generatedCandidates;
            }
        }
    } else {
        const QString normalized = TsumeRetrogradeOps::normalizeProblemSfen(
            parsed->sfen, m_config.limits.addRemainingToDefenderHand);
        if (!normalized.isEmpty() && markVisited(normalized)) {
            m_evalQueue.push_back({normalized, QStringLiteral("seed"), 1, false});
            ++m_stats.generatedCandidates;
        }
    }
}

void TsumeRetrogradeBeam::enqueueEndingSeeds(int count)
{
    const QList<TsumeRetrogradeOps::EndingSeed> seeds =
        TsumeRetrogradeOps::generateEndingSeeds(m_config.limits, count, m_rng);
    ++m_rngDraws;
    const bool strictFinal = !m_config.allowFinalMoveAlternatives;
    for (const TsumeRetrogradeOps::EndingSeed& seed : seeds) {
        int added = 0;
        for (const TsumeRetrogradeOps::EndingOnePlyCandidate& entry : seed.onePlyCandidates) {
            if (strictFinal && !entry.uniqueImmediateMate) continue;
            if (!markVisited(entry.candidate.sfen)) continue;
            m_evalQueue.push_back({entry.candidate.sfen, entry.candidate.tag, 1, false});
            ++m_stats.generatedCandidates;
            if (++added >= 3) break;
        }
        if (added == 0) {
            for (const TsumeRetrogradeOps::EndingOnePlyCandidate& entry : seed.onePlyCandidates) {
                if (!markVisited(entry.candidate.sfen)) continue;
                m_evalQueue.push_back({entry.candidate.sfen, entry.candidate.tag, 1, false});
                ++m_stats.generatedCandidates;
                if (++added >= 2) break;
            }
        }
    }
}

// ============================================================
// 評価待ち・展開（案A/B）
// ============================================================

TsumeRetrogradeBeam::EvalItem TsumeRetrogradeBeam::takeEvalItem()
{
    EvalItem item = std::move(m_evalQueue.front());
    m_evalQueue.pop_front();
    return item;
}

void TsumeRetrogradeBeam::prependEvalItems(const QList<EvalItem>& items)
{
    for (qsizetype i = items.size(); i > 0; --i) {
        m_evalQueue.push_front(items.at(i - 1));
    }
}

int TsumeRetrogradeBeam::enqueueTrims(const QString& sfen, const QString& tag, int maxCount)
{
    int added = 0;
    const QStringList trimmedSfens = TsumePositionOps::onePieceRemovedSfens(sfen);
    for (const QString& trimmed : trimmedSfens) {
        if (markVisited(trimmed)) {
            m_evalQueue.push_front({trimmed, tag, m_config.targetMoves, true});
            ++m_stats.generatedCandidates;
            if (++added >= maxCount) break;
        }
    }
    return added;
}

void TsumeRetrogradeBeam::expandNextBatch()
{
    const int roll = TsumeEditRandom::randInt(m_rng, 0, 99);
    ++m_rngDraws;

    // 1. 余詰リペアキューからの展開（キューがあれば約15%の確率）
    if (!m_repairQueue.empty() && (roll < 15 || m_frontier.empty())) {
        expandFromRepairQueue();
        return;
    }

    // 2. フロンティアが空、またはシード未指定のボトムアップ探索で停滞したら新しい0手詰み局面を注入
    if (m_frontier.empty()
        || (!m_config.hasSeedLines && (roll >= 92 || m_stats.batchesSinceProgress >= 25))) {
        m_stats.batchesSinceProgress = 0;
        enqueueEndingSeeds(std::max(4, m_config.beamWidth / 2));
        if (!m_evalQueue.empty()) return;
    }

    // 3. フロンティアから親ノードを選択し、展開記録と同時に降順ソート不変条件を回復する
    const auto scorer = [this](const Node& node, bool focusTop) {
        return node.baseScore - ExpansionPenaltyPolicy::selectionPenalty(node.expansions, focusTop)
            - cvBiasFor(node.cvBin) + portfolioAdjustmentFor(node);
    };
    const RetrogradeFrontier::Selection sel = m_frontier.chooseParent(roll < 75, scorer, m_rng, m_rngDraws);
    if (!sel.valid()) return;
    const Node chosen = m_frontier.recordExpansion(sel, &ExpansionPenaltyPolicy::layerPenalty);
    expandNode(chosen, sel.layerPlies);
}

void TsumeRetrogradeBeam::expandFromRepairQueue()
{
    // 手数の長い局面から。同じ手数なら初手の余詰を先に試す（途中の余詰の修復候補は、厳密証明まで進んでから落ちることが多い）
    const auto score = [this](const RepairItem& item) {
        const int bonus = std::clamp(cookFrequency(item.cook) - 1, 0, 3) * 4;
        return item.plies * 10 - item.attempts * 15 - (item.cook.path.isEmpty() ? 0 : 5) + bonus;
    };
    auto bestIt = m_repairQueue.begin();
    for (auto it = m_repairQueue.begin(); it != m_repairQueue.end(); ++it) {
        if (score(*it) > score(*bestIt)) bestIt = it;
    }
    RepairItem item = *bestIt;
    m_repairQueue.erase(bestIt);
    ++item.attempts;
    // 初手の余詰は2回、途中の余詰は1回だけ試す
    if (item.attempts < (item.cook.path.isEmpty() ? 2 : 1)) m_repairQueue.push_back(item);

    const bool frequent = cookFrequency(item.cook) >= 2;
    if (frequent) ++m_stats.frequentRepairs;
    const int repairBranch = std::min(m_config.branchFactor, frequent ? 24 : 16);
    const auto repairs = TsumePositionEdits::generateCookRepairs(
        item.sfen, item.cook, m_config.limits, repairBranch, m_rng, frequent);
    ++m_rngDraws;
    for (const auto& cand : repairs) {
        if (!markVisited(cand.sfen)) continue;
        m_evalQueue.push_back({cand.sfen, cand.tag, item.plies, true});
        ++m_stats.generatedCandidates;
    }
}

int TsumeRetrogradeBeam::enqueueSpliceCandidates(const Node& chosen, int chosenLayer)
{
    int splicedAdded = 0;
    if (m_exonIndex.isEmpty() || chosenLayer >= m_config.targetMoves) return 0;

    TsumeExonSplicer::Options spOpts;
    spOpts.targetMoves = 0;
    spOpts.minTargetMoves = chosenLayer + 2;
    spOpts.maxTargetMoves = m_config.targetMoves;
    spOpts.maxCandidates = std::max(2, m_config.branchFactor / 4);
    spOpts.preferCrossLineage = true;
    spOpts.preferZeroLoss = m_config.preferZeroLoss
        || (chosenLayer >= 45 && chosen.attackPieces >= std::max(10, m_config.limits.maxAttackPieces - 2));
    spOpts.filterZeroMode = true;
    spOpts.useWideJunction = false;
    spOpts.limits = m_config.limits;
    const auto spliced = m_exonIndex.spliceOntoPosition(
        chosen.sfen, chosenLayer, chosen.lineage, spOpts, m_rng);
    ++m_rngDraws;
    for (const auto& cand : spliced) {
        if (!markVisited(cand.sfen)) continue;
        const QString tag = cand.crossLineage
            ? QStringLiteral("exon_splice_cross")
            : QStringLiteral("exon_splice");
        EvalItem item{cand.sfen, tag, std::min(cand.expectedPlies, m_config.targetMoves), false};
        if (cand.expectedPlies == m_config.targetMoves) {
            m_evalQueue.push_front(std::move(item));
        } else {
            m_evalQueue.push_back(std::move(item));
        }
        ++m_stats.generatedCandidates;
        ++splicedAdded;
    }

    // CFG 中間埋め込み（Infix-Splice）：Prefix と直交する中割りキメラ候補を少量混入
    if (m_exonIndex.intronCount() > 0 && chosenLayer >= 13 && !chosen.pv.isEmpty()) {
        if (const auto chosenLine = TsumeProblemLine::fromSfenAndPv(chosen.sfen, chosen.pv)) {
            TsumeExonSplicer::Options inOpts = spOpts;
            inOpts.maxCandidates = 2;
            const auto infixed = m_exonIndex.spliceInfixOntoLine(*chosenLine, chosen.lineage, inOpts, m_rng);
            ++m_rngDraws;
            for (const auto& cand : infixed) {
                if (!markVisited(cand.sfen)) continue;
                m_evalQueue.push_back({cand.sfen, QStringLiteral("exon_infix"),
                                       std::min(cand.expectedPlies, m_config.targetMoves), false});
                ++m_stats.generatedCandidates;
                ++splicedAdded;
            }
        }
    }
    return splicedAdded;
}

void TsumeRetrogradeBeam::expandNode(const Node& chosen, int chosenLayer)
{
    depositCvBias(chosen.cvBin);
    if (m_config.enablePortfolioEconomics) {
        m_portfolio.recordExpansion(chosen.lineage, chosen.initialKingFile);
    }

    // 1. De Bruijn 前方エクソン接合 ＋ CFG 中間埋め込み（Infix-Splice）
    const int splicedAdded = enqueueSpliceCandidates(chosen, chosenLayer);

    const int remainingBranch = std::max(4, m_config.branchFactor - splicedAdded);
    const int retroBudget = (chosenLayer >= m_config.targetMoves)
        ? 0
        : std::max(4, (remainingBranch * 2) / 3);
    const int mutateBudget = std::max(2, remainingBranch - retroBudget);

    if (retroBudget > 0) {
        TsumeRetrogradeOps::PredecessorOptions predOpts;
        predOpts.preferZeroLoss = m_config.preferZeroLoss
            || (chosenLayer >= 45 && chosen.attackPieces >= std::max(10, m_config.limits.maxAttackPieces - 2));
        const auto predecessors = TsumeRetrogradeOps::generatePredecessors(
            chosen.sfen, m_config.limits, retroBudget, m_rng, predOpts);
        ++m_rngDraws;
        for (const auto& cand : predecessors) {
            if (!markVisited(cand.sfen)) continue;
            m_evalQueue.push_back({cand.sfen, cand.tag, chosenLayer + 2, false});
            ++m_stats.generatedCandidates;
        }
    }

    // 2. 臨界上側の過密抑制プローブ（攻方駒数が上限に近い長手数親では 1〜2 件の1枚除去弱化を混ぜる）
    int trimProbeCount = 0;
    if (chosenLayer >= 21 && chosen.attackPieces >= std::max(10, m_config.limits.maxAttackPieces - 2)) {
        const QStringList trims = TsumePositionOps::onePieceRemovedSfens(chosen.sfen);
        for (const QString& trimmed : trims) {
            if (trimProbeCount >= 2) break;
            if (!markVisited(trimmed)) continue;
            m_evalQueue.push_back({trimmed, QStringLiteral("critical_weaken"), chosenLayer, false});
            ++m_stats.generatedCandidates;
            ++trimProbeCount;
        }
    }

    int effMutateBudget = std::max(1, mutateBudget - trimProbeCount);
    if (chosenLayer == m_config.targetMoves && chosenLayer >= kLongPlies) {
        const auto proposals = m_patterns.propose(chosen.sfen, chosen.pv, m_config.limits, effMutateBudget / 3, m_rng);
        ++m_rngDraws;
        for (const QString& candidate : proposals) {
            if (isKnown(candidate) || !markVisited(candidate)) continue;
            m_evalQueue.push_back({candidate, QStringLiteral("mutate_learned"), chosenLayer, false});
            ++m_stats.generatedCandidates;
            ++m_stats.learnedMutations;
            --effMutateBudget;
        }
    }
    const auto mutations = TsumePositionEdits::generateMutations(chosen.sfen, m_config.limits, effMutateBudget, m_rng);
    ++m_rngDraws;
    for (const auto& cand : mutations) {
        if (!markVisited(cand.sfen)) continue;
        m_evalQueue.push_back({cand.sfen, cand.tag, chosenLayer, false});
        ++m_stats.generatedCandidates;
    }

    ++m_stats.batchesSinceProgress;
}

// ============================================================
// ビーム・余詰の修復待ち
// ============================================================

TsumeRetrogradeBeam::Node TsumeRetrogradeBeam::makeNode(const QString& sfen, const QStringList& pv,
                                                        const TsumeLineMetrics::Metrics& metrics,
                                                        bool firstMoveUnique, double penalty) const
{
    Node node;
    node.sfen = sfen;
    node.pv = pv;
    node.plies = metrics.plies;
    node.surplusCount = metrics.surplusCount;
    node.attackPieces = metrics.attackPieces;
    node.defendBoardPieces = metrics.defendBoardPieces;
    node.initialKingFile = metrics.initialKingFile;
    node.initialKingRank = metrics.initialKingRank;
    node.sacrificeRatio = metrics.sacrificeRatio;
    node.pieceEfficiency = metrics.pieceEfficiency;
    node.cvBin = TsumeLineMetrics::collectiveVariableBin(metrics);
    node.firstMoveUnique = firstMoveUnique;
    node.signature = TsumeLineMetrics::structuralSignature(metrics.initialKingFile, metrics.initialKingRank, pv);
    node.lineage = metrics.terminalKingSq >= 0
        ? TsumeExonSplicer::lineageKeyTail8FromKing(metrics.terminalKingSq, pv)
        : TsumeExonSplicer::lineageKeyTail8(sfen, pv);
    node.baseScore = TsumeLineMetrics::scoreNode(
        metrics,
        TsumeLineMetrics::ScoreOptions{m_config.targetMoves, 0, firstMoveUnique,
                                       m_config.requireNoSurplus, !m_config.allowFinalMoveAlternatives,
                                       m_config.preferZeroLoss}) - penalty;
    node.score = node.baseScore;
    return node;
}

void TsumeRetrogradeBeam::addToFrontier(const Node& node)
{
    if (!m_frontier.insert(node, m_config.beamWidth)) return;
    if (m_config.enablePortfolioEconomics && !node.lineage.isEmpty()) {
        m_portfolio.registerLineageFeature(
            node.lineage,
            TsumeRetrogradePortfolio::SpatialFeature::make(
                node.initialKingFile, node.initialKingRank, node.attackPieces, node.defendBoardPieces,
                node.sacrificeRatio, node.pieceEfficiency));
    }
}

bool TsumeRetrogradeBeam::layerAccepts(const TsumeLineMetrics::Metrics& metrics) const
{
    const double optimisticScore = TsumeLineMetrics::scoreNode(
        metrics,
        TsumeLineMetrics::ScoreOptions{m_config.targetMoves, 0, true,
                                       m_config.requireNoSurplus, !m_config.allowFinalMoveAlternatives,
                                       m_config.preferZeroLoss});
    return m_frontier.layerAccepts(metrics.plies, optimisticScore, m_config.beamWidth);
}

void TsumeRetrogradeBeam::removeParentOf(const QString& sfen, const QStringList& pv)
{
    const int parentLayer = static_cast<int>(pv.size()) - 2;
    if (m_frontier.layers().find(parentLayer) == m_frontier.layers().end()) return;
    const auto parentSlice = TsumeRetrogradeOps::sliceToTargetLength(sfen, pv, parentLayer);
    if (!parentSlice) return;
    m_frontier.removeBySfen(parentLayer, parentSlice->sfen);
}

void TsumeRetrogradeBeam::noteCookPair(const QString& moveA, const QString& moveB)
{
    if (m_config.targetMoves < kLongPlies || moveA.isEmpty() || moveB.isEmpty()) return;
    const QString key = cookPair(moveA, moveB);
    if (m_cookCounts.size() >= 2048 && !m_cookCounts.contains(key)) return;
    int& count = m_cookCounts[key];
    count = std::min(4, count + 1);
}

int TsumeRetrogradeBeam::cookFrequency(const TsumeEditBoard::Cook& cook) const
{
    return m_cookCounts.isEmpty() ? 0 : m_cookCounts.value(cookPair(cook.mainMove, cook.cookMove));
}

void TsumeRetrogradeBeam::addToRepairQueue(const QString& sfen, const TsumeEditBoard::Cook& cook, int plies)
{
    if (cook.cookMove.isEmpty()) return;
    for (const RepairItem& existing : m_repairQueue) {
        if (existing.sfen == sfen && existing.cook.cookMove == cook.cookMove && existing.cook.path == cook.path) return;
    }
    noteCookPair(cook.mainMove, cook.cookMove);
    m_repairQueue.push_back(RepairItem{sfen, cook, plies, 0});
    while (m_repairQueue.size() > kMaxRepairQueue) {
        auto worst = std::min_element(m_repairQueue.begin(), m_repairQueue.end(),
                                      [](const RepairItem& a, const RepairItem& b) {
                                          return a.plies < b.plies;
                                      });
        m_repairQueue.erase(worst);
    }
}

// ============================================================
// 厳密証明待ち・採択・スナップショット復元
// ============================================================

bool TsumeRetrogradeBeam::isKnown(const QString& sfen) const
{
    return m_diversity.containsSfen(sfen) || m_certifiedQueuedOrDone.contains(sfen);
}

bool TsumeRetrogradeBeam::isSimilarToAccepted(const QString& sfen, const QStringList& pv) const
{
    return m_diversity.isSimilar(sfen, pv, m_config.excludeSimilar);
}

void TsumeRetrogradeBeam::enqueueForCertification(const QString& sfen, const QStringList& pv,
                                                  bool allowTrimOnReject)
{
    if (isKnown(sfen)) return;
    if (isSimilarToAccepted(sfen, pv)) return;
    m_certifiedQueuedOrDone.insert(sfen);
    m_pendingCertify.push_back(PendingCertifyItem{sfen, allowTrimOnReject});
}

std::optional<TsumeRetrogradeBeam::PendingCertifyItem> TsumeRetrogradeBeam::takePendingCertify()
{
    while (!m_pendingCertify.empty()) {
        PendingCertifyItem item = m_pendingCertify.front();
        m_pendingCertify.pop_front();
        if (m_diversity.containsSfen(item.sfen)) continue;
        return item;
    }
    return std::nullopt;
}

void TsumeRetrogradeBeam::addFound(const FoundPosition& found)
{
    if (m_config.targetMoves >= kLongPlies && found.pv.size() == m_config.targetMoves) {
        m_patterns.observe(found.sfen, found.pv);
    }
    m_diversity.registerAccepted(found.sfen, found.pv, m_config.excludeSimilar);
    m_foundPositions.append(found);
}

void TsumeRetrogradeBeam::restoreFromSnapshot(RestoredState&& state)
{
    m_rngSeedUsed = state.rngSeedUsed;
    m_rngDraws = state.rngDraws;
    m_rng = state.rng;
    m_stats = state.stats;

    if (state.portfolioState) {
        m_portfolio.loadJson(*state.portfolioState);
    }

    for (const Node& node : std::as_const(state.frontierNodes)) {
        addToFrontier(node);
        // 再開時にフロンティア由来の PV からエクソン辞書も復元し、再開後の接合力を保つ
        if (node.pv.size() >= 5 && node.pv.size() % 2 == 1) {
            if (const auto line = TsumeProblemLine::fromSfenAndPv(node.sfen, node.pv)) {
                addDonorLine(*line);
            }
        }
    }

    m_repairQueue = std::move(state.repairQueue);
    m_pendingCertify = std::move(state.pendingCertify);
    m_evalQueue = std::move(state.evalQueue);

    for (const FoundPosition& fp : std::as_const(state.foundPositions)) {
        addFound(fp);
    }
    for (const QString& sfen : std::as_const(state.certifiedSeen)) {
        m_certifiedQueuedOrDone.insert(sfen);
    }
    for (const std::uint64_t h : std::as_const(state.visitedHashes)) {
        m_visited.insertHash(h);
    }
    m_cvBias = std::move(state.cvBias);
}
