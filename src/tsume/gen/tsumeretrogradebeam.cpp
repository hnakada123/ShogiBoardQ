/// @file tsumeretrogradebeam.cpp
/// @brief 逆算生成の探索の状態と、候補の供給・保存と復元の実装

#include "tsumeretrogradebeam.h"

#include "tsumegeneratorlimits.h"
#include "tsumepositionedits.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {
constexpr std::size_t kMaxVisitedHashes = 400000;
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
    m_visitedHashes.clear();
    m_visitedOrder.clear();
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

std::uint64_t TsumeRetrogradeBeam::hashSfen(const QString& sfen)
{
    // 64-bit FNV-1a + SplitMix64 終端ミキシング（SHA-256 を廃止して高速化）
    std::uint64_t h = 14695981039346656037ULL;
    const QChar* data = sfen.constData();
    const qsizetype len = sfen.size();
    for (qsizetype i = 0; i < len; ++i) {
        const std::uint16_t ch = data[i].unicode();
        h ^= static_cast<std::uint8_t>(ch & 0xFFU);
        h *= 1099511628211ULL;
        if (ch > 0xFFU) {
            h ^= static_cast<std::uint8_t>(ch >> 8);
            h *= 1099511628211ULL;
        }
    }
    h ^= h >> 30;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27;
    h *= 0x94d049bb133111ebULL;
    return h ^ (h >> 31);
}

bool TsumeRetrogradeBeam::markVisited(const QString& sfen)
{
    const std::uint64_t h = hashSfen(sfen);
    if (m_visitedHashes.find(h) != m_visitedHashes.end()) return false;
    m_visitedHashes.insert(h);
    m_visitedOrder.push_back(h);
    while (m_visitedOrder.size() > kMaxVisitedHashes) {
        m_visitedHashes.erase(m_visitedOrder.front());
        m_visitedOrder.pop_front();
    }
    return true;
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

void TsumeRetrogradeBeam::addSeedLine(const QString& raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) return;
    const qsizetype movesIdx = trimmed.indexOf(QLatin1String(" moves "));
    if (movesIdx >= 0) {
        const QString sfenPart = trimmed.left(movesIdx).trimmed();
        const QStringList pv = trimmed.mid(movesIdx + 7).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QString normalized = TsumeRetrogradeOps::normalizeProblemSfen(
            sfenPart, m_config.limits.addRemainingToDefenderHand);
        // PV付きシード自身も De Bruijn エクソン辞書へ登録する（種同士のスプライス接合を可能にする）
        if (!normalized.isEmpty() && pv.size() >= 5 && pv.size() % 2 == 1) {
            addDonorLine(normalized + QStringLiteral(" moves ") + pv.join(QLatin1Char(' ')));
        }
        // 目標手数より長い手順はビームに入れないので、指して調べない
        if (!normalized.isEmpty() && !pv.isEmpty() && pv.size() <= m_config.targetMoves) {
            const auto metrics = TsumeLineMetrics::analyzeLine(normalized, pv);
            if (metrics) {
                markVisited(normalized);
                addToFrontier(makeNode(normalized, pv, *metrics, true));
                if (metrics->plies > m_stats.maxPliesReached) m_stats.maxPliesReached = metrics->plies;
                return;
            }
        }
    }
    if (TsumeRetrogradeOps::isMateEnding(trimmed)) {
        const auto reversed = TsumeRetrogradeOps::reverseFromMateEnding(trimmed, m_config.limits, 8, m_rng);
        ++m_rngDraws;
        for (const auto& cand : reversed) {
            if (markVisited(cand.sfen)) {
                m_evalQueue.push_back({cand.sfen, cand.tag, 1, false});
                ++m_stats.generatedCandidates;
            }
        }
    } else {
        const QString sfenOnly = movesIdx >= 0 ? trimmed.left(movesIdx).trimmed() : trimmed;
        const QString normalized = TsumeRetrogradeOps::normalizeProblemSfen(
            sfenOnly, m_config.limits.addRemainingToDefenderHand);
        if (!normalized.isEmpty() && markVisited(normalized)) {
            m_evalQueue.push_back({normalized, QStringLiteral("seed"), 1, false});
            ++m_stats.generatedCandidates;
        }
    }
}

void TsumeRetrogradeBeam::enqueueEndingSeeds(int count)
{
    const QStringList endings = TsumeRetrogradeOps::generateMateEndings(m_config.limits, count, m_rng);
    ++m_rngDraws;
    const bool strictFinal = !m_config.allowFinalMoveAlternatives;
    for (const QString& ending : endings) {
        const auto candidates = TsumeRetrogradeOps::reverseFromMateEnding(ending, m_config.limits, 6, m_rng);
        ++m_rngDraws;
        int added = 0;
        for (const auto& cand : candidates) {
            if (strictFinal && TsumeLineMetrics::countImmediateMates(cand.sfen) != 1) continue;
            if (!markVisited(cand.sfen)) continue;
            m_evalQueue.push_back({cand.sfen, cand.tag, 1, false});
            ++m_stats.generatedCandidates;
            if (++added >= 3) break;
        }
        if (added == 0) {
            for (const auto& cand : candidates) {
                if (!markVisited(cand.sfen)) continue;
                m_evalQueue.push_back({cand.sfen, cand.tag, 1, false});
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
    for (const QString& trimmed : TsumePositionOps::onePieceRemovedSfens(sfen)) {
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
    std::uniform_int_distribution<int> pct(0, 99);
    const int roll = pct(m_rng);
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

    // 3. フロンティアから親ノードを選択
    int chosenLayer = 0;
    Node* chosen = chooseParent(roll < 75, &chosenLayer);
    if (!chosen) return;
    expandNode(*chosen, chosenLayer);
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

TsumeRetrogradeBeam::Node* TsumeRetrogradeBeam::chooseParent(bool focusTop, int* chosenLayer)
{
    Node* chosen = nullptr;
    if (focusTop) {
        double bestScore = -1e18;
        int inspectedLayers = 0;
        std::uniform_real_distribution<double> jitter(0.0, 28.0);
        for (auto rit = m_frontier.rbegin(); rit != m_frontier.rend() && inspectedLayers < 3; ++rit, ++inspectedLayers) {
            for (Node& node : rit->second) {
                // 統一 ExpansionPenaltyPolicy＋Well-Tempered CV バイアス＋ポートフォリオ補正を適用
                const double effective = node.baseScore - ExpansionPenaltyPolicy::selectionPenalty(node.expansions, true)
                    - cvBiasFor(node.cvBin) + portfolioAdjustmentFor(node) + jitter(m_rng);
                ++m_rngDraws;
                if (effective > bestScore) {
                    bestScore = effective;
                    chosen = &node;
                    *chosenLayer = rit->first;
                }
            }
        }
        return chosen;
    }

    std::vector<std::pair<int, int>> allRefs;
    for (const auto& [plies, list] : m_frontier) {
        for (int i = 0; i < list.size(); ++i) allRefs.push_back({plies, i});
    }
    if (allRefs.empty()) return nullptr;
    double bestScore = -1e18;
    std::uniform_int_distribution<std::size_t> pick(0, allRefs.size() - 1);
    for (int t = 0; t < 6; ++t) {
        const auto [plies, idx] = allRefs[pick(m_rng)];
        ++m_rngDraws;
        Node& cand = m_frontier[plies][idx];
        const double effective = cand.baseScore - ExpansionPenaltyPolicy::selectionPenalty(cand.expansions, false)
            - cvBiasFor(cand.cvBin) + portfolioAdjustmentFor(cand);
        if (effective > bestScore) {
            bestScore = effective;
            chosen = &cand;
            *chosenLayer = plies;
        }
    }
    return chosen;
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
        TsumeExonSplicer::Options inOpts = spOpts;
        inOpts.maxCandidates = 2;
        const QString chosenLine = chosen.sfen + QStringLiteral(" moves ") + chosen.pv.join(QLatin1Char(' '));
        const auto infixed = m_exonIndex.spliceInfixOntoLine(chosenLine, inOpts, m_rng);
        ++m_rngDraws;
        for (const auto& cand : infixed) {
            if (!markVisited(cand.sfen)) continue;
            m_evalQueue.push_back({cand.sfen, QStringLiteral("exon_infix"),
                                   std::min(cand.expectedPlies, m_config.targetMoves), false});
            ++m_stats.generatedCandidates;
            ++splicedAdded;
        }
    }
    return splicedAdded;
}

void TsumeRetrogradeBeam::expandNode(Node& chosen, int chosenLayer)
{
    ++chosen.expansions;
    // 統一 ExpansionPenaltyPolicy から O(1) でスコア更新（PV フルリプレイを廃止）
    chosen.score = chosen.baseScore - ExpansionPenaltyPolicy::layerPenalty(chosen.expansions);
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
    auto& layer = m_frontier[node.plies];
    for (const Node& existing : layer) {
        if (existing.sfen == node.sfen) return;
    }

    // 同一系統（signature）の過集中を防ぐ（1系統最大2個）
    int sameSigCount = 0;
    int worstSameSigIdx = -1;
    int sameLineageCount = 0;
    int worstSameLineageIdx = -1;
    for (int i = 0; i < layer.size(); ++i) {
        if (layer.at(i).signature == node.signature) {
            ++sameSigCount;
            if (worstSameSigIdx < 0 || layer.at(i).score < layer.at(worstSameSigIdx).score) {
                worstSameSigIdx = i;
            }
        }
        if (!node.lineage.isEmpty() && layer.at(i).lineage == node.lineage) {
            ++sameLineageCount;
            if (worstSameLineageIdx < 0 || layer.at(i).score < layer.at(worstSameLineageIdx).score) {
                worstSameLineageIdx = i;
            }
        }
    }
    const int lineageCap = m_config.beamWidth >= 12 ? std::max(3, m_config.beamWidth / 3) : 0;
    if (sameSigCount >= 2 && worstSameSigIdx >= 0) {
        if (node.score <= layer.at(worstSameSigIdx).score) return;
        layer[worstSameSigIdx] = node;
    } else if (lineageCap > 0 && sameLineageCount >= lineageCap && worstSameLineageIdx >= 0) {
        if (node.score <= layer.at(worstSameLineageIdx).score) return;
        layer[worstSameLineageIdx] = node;
    } else {
        layer.append(node);
    }

    std::sort(layer.begin(), layer.end(),
              [](const Node& a, const Node& b) { return a.score > b.score; });
    while (layer.size() > m_config.beamWidth) layer.removeLast();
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
    const auto it = m_frontier.find(metrics.plies);
    if (it == m_frontier.end() || it->second.size() < m_config.beamWidth) return true;
    const double optimisticScore = TsumeLineMetrics::scoreNode(
        metrics,
        TsumeLineMetrics::ScoreOptions{m_config.targetMoves, 0, true,
                                       m_config.requireNoSurplus, !m_config.allowFinalMoveAlternatives,
                                       m_config.preferZeroLoss});
    return optimisticScore > it->second.last().score;
}

int TsumeRetrogradeBeam::frontierNodeCount() const
{
    int count = 0;
    for (const auto& [plies, list] : m_frontier) count += static_cast<int>(list.size());
    return count;
}

void TsumeRetrogradeBeam::removeParentOf(const QString& sfen, const QStringList& pv)
{
    // その手数の層が無ければ、手順を指して親を求めるまでもない（除外ファイルの行ごとに指さない）
    auto it = m_frontier.find(static_cast<int>(pv.size()) - 2);
    if (it == m_frontier.end()) return;
    const auto parentSlice = TsumeRetrogradeOps::sliceToTargetLength(sfen, pv, static_cast<int>(pv.size()) - 2);
    if (!parentSlice) return;
    auto& list = it->second;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Node& n) { return n.sfen == parentSlice->sfen; }),
               list.end());
    if (list.isEmpty()) m_frontier.erase(it);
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
// 厳密証明待ち・採択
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
