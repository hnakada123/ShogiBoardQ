/// @file tsumeretrogradebeam.cpp
/// @brief 逆算生成の探索の状態と、候補の供給・保存と復元の実装

#include "tsumeretrogradebeam.h"

#include "tsumepositionedits.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"
#include "usimove.h"

#include <QJsonArray>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace {
constexpr std::size_t kMaxVisitedHashes = 400000;
constexpr std::size_t kMaxRepairQueue = 256;
constexpr std::size_t kMaxSavedEvalItems = 256;
constexpr std::size_t kMaxSavedVisitedHashes = 50000;
/// 途中保存から戻す回数・時間の上限（足していってもあふれないよう、型の上限より十分小さくする）
constexpr int kMaxRestoredCount = 1000000000;
constexpr qint64 kMaxRestoredInt64 = 1000000000000000LL;
/// 余詰の修復を試した回数の上限（優先度の「手数×10 − 回数×15」があふれないように）
constexpr int kMaxRepairAttempts = 1000000;
/// Well-Tempered Metadynamics パラメータ（上限を 1回展開ペナルティ以下に抑え、枯渇親への固執を数学的に防ぐ）
constexpr int kCvBinCount = 27;
constexpr double kCvInitialHeight = 6.0;
constexpr double kCvDeltaT = 24.0;
constexpr double kCvMaxBias = 45.0;

qint64 readInt64(const QJsonObject& obj, const QString& key)
{
    const QJsonValue val = obj.value(key);
    if (val.isString()) {
        bool ok = false;
        const qint64 parsed = val.toString().toLongLong(&ok);
        return ok ? std::clamp<qint64>(parsed, 0, kMaxRestoredInt64) : 0;
    }
    // 範囲外の小数を整数へ変換すると未定義動作なので、変換の前に範囲に収める
    const double value = val.toDouble();
    if (!(value > 0.0)) return 0;
    return value >= static_cast<double>(kMaxRestoredInt64) ? kMaxRestoredInt64 : static_cast<qint64>(value);
}

int readCount(const QJsonObject& obj, const QString& key, int defaultValue = 0)
{
    return std::clamp(obj.value(key).toInt(defaultValue), 0, kMaxRestoredCount);
}

/// 途中保存の文字列から乱数の状態を戻す。戻せないか使えない状態なら false（rng は変えない）
///
/// すべて 0 の状態（細工した途中保存）は 0 だけを返し続け、範囲が2の冪でない一様分布が棄却の
/// ループから抜けなくなる。周期の外にある状態はこれだけで、生成し直しを2回経ればどれも 0 だけの列になるので、
/// 2巡分を捨てた後の1巡分がすべて 0 かで見分ける（周期の上の状態は、1巡分続けて 0 を返さない）
bool restoreRngState(const QString& text, std::mt19937_64& rng)
{
    if (text.isEmpty()) return false;
    std::istringstream stream(text.toStdString());
    std::mt19937_64 restored = rng;
    if (!(stream >> restored)) return false;
    std::mt19937_64 probe = restored;
    probe.discard(2 * std::mt19937_64::state_size);
    for (std::size_t i = 0; i < std::mt19937_64::state_size; ++i) {
        if (probe() != 0) {
            rng = restored;
            return true;
        }
    }
    return false;
}

QJsonObject evalItemJson(const TsumeRetrogradeBeam::EvalItem& item)
{
    QJsonObject eo;
    eo[QStringLiteral("sfen")] = item.sfen;
    eo[QStringLiteral("tag")] = item.tag;
    eo[QStringLiteral("min_plies")] = item.minDesiredPlies;
    eo[QStringLiteral("from_repair")] = item.fromRepair;
    return eo;
}

QJsonObject nodeJson(const TsumeRetrogradeBeam::Node& node)
{
    QJsonObject n;
    n[QStringLiteral("sfen")] = node.sfen;
    n[QStringLiteral("pv")] = QJsonArray::fromStringList(node.pv);
    n[QStringLiteral("plies")] = node.plies;
    n[QStringLiteral("surplus")] = node.surplusCount;
    n[QStringLiteral("base_score")] = node.baseScore;
    n[QStringLiteral("score")] = node.score;
    n[QStringLiteral("expansions")] = node.expansions;
    n[QStringLiteral("first_unique")] = node.firstMoveUnique;
    n[QStringLiteral("sig")] = node.signature;
    if (node.cvBin >= 0) n[QStringLiteral("cv_bin")] = node.cvBin;
    return n;
}

TsumeRetrogradeBeam::Node nodeFromJson(const QJsonObject& o)
{
    TsumeRetrogradeBeam::Node node;
    node.sfen = o.value(QStringLiteral("sfen")).toString();
    for (const auto& mv : o.value(QStringLiteral("pv")).toArray()) node.pv.append(mv.toString());
    node.plies = o.value(QStringLiteral("plies")).toInt();
    node.surplusCount = readCount(o, QStringLiteral("surplus"));
    node.score = o.value(QStringLiteral("score")).toDouble();
    node.expansions = readCount(o, QStringLiteral("expansions"));
    node.baseScore = o.contains(QStringLiteral("base_score"))
        ? o.value(QStringLiteral("base_score")).toDouble()
        : node.score + TsumeLineMetrics::expansionPenalty(node.expansions);
    node.firstMoveUnique = o.value(QStringLiteral("first_unique")).toBool();
    node.signature = o.value(QStringLiteral("sig")).toString();
    if (o.contains(QStringLiteral("cv_bin"))) {
        const int bin = o.value(QStringLiteral("cv_bin")).toInt(-1);
        if (bin >= 0 && bin < kCvBinCount) node.cvBin = bin;
    }
    return node;
}

QJsonObject repairItemJson(const TsumeRetrogradeBeam::RepairItem& item)
{
    QJsonObject r;
    r[QStringLiteral("sfen")] = item.sfen;
    if (!item.cook.path.isEmpty()) r[QStringLiteral("path")] = QJsonArray::fromStringList(item.cook.path);
    r[QStringLiteral("main_move")] = item.cook.mainMove;
    r[QStringLiteral("cook_move")] = item.cook.cookMove;
    r[QStringLiteral("plies")] = item.plies;
    r[QStringLiteral("attempts")] = item.attempts;
    return r;
}

QJsonObject pendingCertifyJson(const TsumeRetrogradeBeam::PendingCertifyItem& item)
{
    QJsonObject obj;
    obj[QStringLiteral("sfen")] = item.sfen;
    obj[QStringLiteral("allow_trim")] = item.allowTrimOnReject;
    return obj;
}

QJsonObject foundPositionJson(const TsumeRetrogradeBeam::FoundPosition& fp)
{
    QJsonObject fo;
    fo[QStringLiteral("sfen")] = fp.sfen;
    fo[QStringLiteral("pv")] = QJsonArray::fromStringList(fp.pv);
    fo[QStringLiteral("removed_pieces")] = fp.removedPieces;
    fo[QStringLiteral("verify_queries")] = fp.verifyQueries;
    fo[QStringLiteral("verify_ms")] = QString::number(fp.verifyMs);
    return fo;
}

TsumeRetrogradeBeam::FoundPosition foundPositionFromJson(const QJsonObject& o)
{
    TsumeRetrogradeBeam::FoundPosition fp;
    fp.sfen = o.value(QStringLiteral("sfen")).toString();
    for (const auto& mv : o.value(QStringLiteral("pv")).toArray()) fp.pv.append(mv.toString());
    fp.removedPieces = readCount(o, QStringLiteral("removed_pieces"));
    fp.verifyQueries = readCount(o, QStringLiteral("verify_queries"));
    fp.verifyMs = readInt64(o, QStringLiteral("verify_ms"));
    return fp;
}

QJsonObject statsJson(const TsumeRetrogradeBeam::Stats& stats, qint64 elapsedMs)
{
    QJsonObject st;
    st[QStringLiteral("elapsed_ms")] = QString::number(elapsedMs);
    st[QStringLiteral("max_plies_reached")] = stats.maxPliesReached;
    st[QStringLiteral("generated_candidates")] = QString::number(stats.generatedCandidates);
    st[QStringLiteral("engine_queries")] = QString::number(stats.engineQueries);
    st[QStringLiteral("certified_rejected")] = stats.certifiedRejected;
    st[QStringLiteral("certified_inconclusive")] = stats.certifiedInconclusive;
    st[QStringLiteral("repair_succeeded")] = stats.repairSucceeded;
    st[QStringLiteral("engine_restarts")] = stats.engineRestarts;
    st[QStringLiteral("batches_since_progress")] = stats.batchesSinceProgress;
    return st;
}

TsumeRetrogradeBeam::Stats statsFromJson(const QJsonObject& st)
{
    TsumeRetrogradeBeam::Stats stats;
    stats.accumulatedElapsedMs = readInt64(st, QStringLiteral("elapsed_ms"));
    stats.maxPliesReached = readCount(st, QStringLiteral("max_plies_reached"));
    stats.generatedCandidates = readInt64(st, QStringLiteral("generated_candidates"));
    stats.engineQueries = readInt64(st, QStringLiteral("engine_queries"));
    stats.certifiedRejected = readCount(st, QStringLiteral("certified_rejected"));
    stats.certifiedInconclusive = readCount(st, QStringLiteral("certified_inconclusive"));
    stats.repairSucceeded = readCount(st, QStringLiteral("repair_succeeded"));
    stats.engineRestarts = readCount(st, QStringLiteral("engine_restarts"));
    stats.batchesSinceProgress = readCount(st, QStringLiteral("batches_since_progress"));
    return stats;
}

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
    m_foundSfens.clear();
    m_certifiedQueuedOrDone.clear();
    m_diversityKeys.clear();
    m_foundPositions.clear();
    m_exonIndex.clear();
    m_cvBias.clear();
    m_portfolio.clear();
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
    const QString line = raw.trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) return;
    const qsizetype movesIdx = line.indexOf(QLatin1String(" moves "));
    const QString sfenPart = movesIdx >= 0 ? line.left(movesIdx).trimmed() : line;
    const QString norm = TsumeRetrogradeOps::normalizeProblemSfen(sfenPart, m_config.limits.addRemainingToDefenderHand);
    if (!norm.isEmpty()) {
        m_foundSfens.insert(norm);
        m_certifiedQueuedOrDone.insert(norm);
    }
    if (movesIdx >= 0 && m_config.excludeSimilar) {
        const QStringList pv = line.mid(movesIdx + 7).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!norm.isEmpty() && !pv.isEmpty()) {
            registerDiversityKeys(norm, pv);
            if (pv.size() >= 9) removeParentOf(norm, pv);
        }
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
    EvalItem item = m_evalQueue.front();
    m_evalQueue.pop_front();
    return item;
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
    const auto score = [](const RepairItem& item) {
        return item.plies * 10 - item.attempts * 15 - (item.cook.path.isEmpty() ? 0 : 5);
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

    const int repairBranch = std::min(m_config.branchFactor, 16);
    const auto repairs = TsumePositionEdits::generateCookRepairs(
        item.sfen, item.cook, m_config.limits, repairBranch, m_rng);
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
                // baseScore から単一の展開回数ペナルティと Well-Tempered CV バイアスを適用
                const double effective = node.baseScore - static_cast<double>(node.expansions) * 45.0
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
        const double effective = cand.baseScore - static_cast<double>(cand.expansions) * 40.0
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
    // キャッシュ済みの baseScore から O(1) でスコア更新（PV フルリプレイを廃止）
    chosen.score = chosen.baseScore - TsumeLineMetrics::expansionPenalty(chosen.expansions);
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

    const int effMutateBudget = std::max(1, mutateBudget - trimProbeCount);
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
    node.signature = TsumeLineMetrics::structuralSignature(sfen, pv);
    node.lineage = TsumeExonSplicer::lineageKeyTail8(sfen, pv);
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

void TsumeRetrogradeBeam::addToRepairQueue(const QString& sfen, const TsumeEditBoard::Cook& cook, int plies)
{
    if (cook.cookMove.isEmpty()) return;
    for (const RepairItem& existing : m_repairQueue) {
        if (existing.sfen == sfen && existing.cook.cookMove == cook.cookMove && existing.cook.path == cook.path) return;
    }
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
    return m_foundSfens.contains(sfen) || m_certifiedQueuedOrDone.contains(sfen);
}

bool TsumeRetrogradeBeam::isSimilarToAccepted(const QString& sfen, const QStringList& pv) const
{
    if (!m_config.excludeSimilar || pv.isEmpty()) return false;
    for (const QString& key : TsumeLineMetrics::diversityKeys(sfen, pv)) {
        if (m_diversityKeys.contains(key)) return true;
    }
    return false;
}

void TsumeRetrogradeBeam::registerDiversityKeys(const QString& sfen, const QStringList& pv)
{
    if (!m_config.excludeSimilar || pv.isEmpty()) return;
    for (const QString& key : TsumeLineMetrics::diversityKeys(sfen, pv)) {
        m_diversityKeys.insert(key);
    }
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
        if (m_foundSfens.contains(item.sfen)) continue;
        return item;
    }
    return std::nullopt;
}

void TsumeRetrogradeBeam::addFound(const FoundPosition& found)
{
    m_foundSfens.insert(found.sfen);
    registerDiversityKeys(found.sfen, found.pv);
    m_foundPositions.append(found);
}

// ============================================================
// 途中保存（v2: 完全 RNG 状態・allowTrimOnReject・64bit 文字列整数）
// ============================================================

void TsumeRetrogradeBeam::writeJson(QJsonObject& root, qint64 elapsedMs,
                                    const std::optional<EvalItem>& inFlight) const
{
    QJsonObject rngObj;
    rngObj[QStringLiteral("seed")] = QString::number(m_rngSeedUsed);
    rngObj[QStringLiteral("draws")] = QString::number(m_rngDraws);
    std::ostringstream rngStream;
    rngStream << m_rng;
    rngObj[QStringLiteral("state")] = QString::fromStdString(rngStream.str());
    root[QStringLiteral("rng")] = rngObj;
    root[QStringLiteral("stats")] = statsJson(m_stats, elapsedMs);

    QJsonArray frontierArr;
    for (const auto& [plies, list] : m_frontier) {
        for (const Node& node : list) frontierArr.append(nodeJson(node));
    }
    root[QStringLiteral("frontier")] = frontierArr;

    QJsonArray repairArr;
    for (const RepairItem& item : m_repairQueue) repairArr.append(repairItemJson(item));
    root[QStringLiteral("repair_queue")] = repairArr;

    QJsonArray pendingArr;
    for (const PendingCertifyItem& item : m_pendingCertify) pendingArr.append(pendingCertifyJson(item));
    root[QStringLiteral("pending_certify")] = pendingArr;

    QJsonArray evalArr;
    if (inFlight) evalArr.append(evalItemJson(*inFlight));
    const std::size_t evalCap = std::min<std::size_t>(m_evalQueue.size(), kMaxSavedEvalItems);
    for (std::size_t i = 0; i < evalCap; ++i) evalArr.append(evalItemJson(m_evalQueue[i]));
    root[QStringLiteral("eval_queue")] = evalArr;

    QJsonArray foundArr;
    for (const FoundPosition& fp : m_foundPositions) foundArr.append(foundPositionJson(fp));
    root[QStringLiteral("found_positions")] = foundArr;

    QJsonArray certDoneArr;
    for (const QString& sfen : m_certifiedQueuedOrDone) certDoneArr.append(sfen);
    root[QStringLiteral("certified_seen")] = certDoneArr;

    QJsonArray visitedArr;
    const std::size_t visitKeep = std::min<std::size_t>(m_visitedOrder.size(), kMaxSavedVisitedHashes);
    const std::size_t startIdx = m_visitedOrder.size() - visitKeep;
    for (std::size_t i = startIdx; i < m_visitedOrder.size(); ++i) {
        visitedArr.append(QString::number(m_visitedOrder[i], 16));
    }
    root[QStringLiteral("visited_hashes")] = visitedArr;

    if (!m_cvBias.empty()) {
        QJsonObject cvObj;
        for (const auto& [bin, val] : m_cvBias) {
            cvObj[QString::number(bin)] = val;
        }
        root[QStringLiteral("cv_bias")] = cvObj;
    }
    if (m_portfolio.totalExpansions() > 0) {
        root[QStringLiteral("portfolio_state")] = m_portfolio.toJson();
    }
}

void TsumeRetrogradeBeam::restoreFrontierFromJson(const QJsonObject& root, int maxPlies)
{
    const auto isMove = [](const QString& text) { return UsiMove::parse(text).has_value(); };
    for (const auto& item : root.value(QStringLiteral("frontier")).toArray()) {
        Node node = nodeFromJson(item.toObject());
        node.sfen = TsumePositionOps::canonicalProblemSfen(node.sfen);
        if (node.sfen.isEmpty() || node.plies < 1 || node.plies > maxPlies || node.pv.size() != node.plies
            || !std::all_of(node.pv.cbegin(), node.pv.cend(), isMove)) {
            continue;
        }
        node.signature = TsumeLineMetrics::structuralSignature(node.sfen, node.pv);
        node.lineage = TsumeExonSplicer::lineageKeyTail8(node.sfen, node.pv);
        if (const auto metrics = TsumeLineMetrics::analyzeLine(node.sfen, node.pv)) {
            node.attackPieces = metrics->attackPieces;
            node.defendBoardPieces = metrics->defendBoardPieces;
            node.initialKingFile = metrics->initialKingFile;
            node.initialKingRank = metrics->initialKingRank;
            node.sacrificeRatio = metrics->sacrificeRatio;
            node.pieceEfficiency = metrics->pieceEfficiency;
            if (node.cvBin < 0) node.cvBin = TsumeLineMetrics::collectiveVariableBin(*metrics);
        }
        addToFrontier(node);
    }
}

void TsumeRetrogradeBeam::restoreQueuesFromJson(const QJsonObject& root, int maxPlies)
{
    const auto isMove = [](const QString& text) { return UsiMove::parse(text).has_value(); };
    for (const auto& item : root.value(QStringLiteral("repair_queue")).toArray()) {
        const QJsonObject o = item.toObject();
        const QString sfen = TsumePositionOps::canonicalProblemSfen(o.value(QStringLiteral("sfen")).toString());
        const QString mainMove = o.value(QStringLiteral("main_move")).toString();
        const QString cook = o.value(QStringLiteral("cook_move")).toString();
        if (sfen.isEmpty() || !isMove(cook) || (!mainMove.isEmpty() && !isMove(mainMove))) continue;
        QStringList path;
        const QJsonArray pathArray = o.value(QStringLiteral("path")).toArray();
        bool pathOk = pathArray.size() % 2 == 0 && pathArray.size() < maxPlies;
        for (qsizetype i = 0; pathOk && i < pathArray.size(); ++i) {
            path.append(pathArray.at(i).toString());
            pathOk = isMove(path.last());
        }
        if (!pathOk) continue;
        m_repairQueue.push_back(RepairItem{sfen, TsumeEditBoard::Cook{path, mainMove, cook},
                                           std::clamp(o.value(QStringLiteral("plies")).toInt(), 0, maxPlies),
                                           std::clamp(o.value(QStringLiteral("attempts")).toInt(), 0, kMaxRepairAttempts)});
    }
    for (const auto& item : root.value(QStringLiteral("pending_certify")).toArray()) {
        const bool isObject = item.isObject();
        const QJsonObject o = item.toObject();
        const QString sfen = TsumePositionOps::canonicalProblemSfen(
            isObject ? o.value(QStringLiteral("sfen")).toString() : item.toString());
        if (!sfen.isEmpty()) {
            m_pendingCertify.push_back(
                PendingCertifyItem{sfen, isObject && o.value(QStringLiteral("allow_trim")).toBool(true)});
        }
    }
    for (const auto& item : root.value(QStringLiteral("eval_queue")).toArray()) {
        const QJsonObject o = item.toObject();
        const QString sfen = TsumePositionOps::canonicalProblemSfen(o.value(QStringLiteral("sfen")).toString());
        if (sfen.isEmpty()) continue;
        m_evalQueue.push_back(EvalItem{sfen, o.value(QStringLiteral("tag")).toString(),
                                       std::clamp(o.value(QStringLiteral("min_plies")).toInt(1), 1, maxPlies),
                                       o.value(QStringLiteral("from_repair")).toBool()});
    }
}

void TsumeRetrogradeBeam::readJson(const QJsonObject& root)
{
    const QJsonObject rngObj = root.value(QStringLiteral("rng")).toObject();
    bool seedOk = false;
    m_rngSeedUsed = rngObj.value(QStringLiteral("seed")).toString().toULongLong(&seedOk);
    if (!seedOk || m_rngSeedUsed == 0) {
        m_rngSeedUsed = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    }
    m_rngDraws = readInt64(rngObj, QStringLiteral("draws"));
    if (!restoreRngState(rngObj.value(QStringLiteral("state")).toString(), m_rng)) {
        m_rng.seed(m_rngSeedUsed ^ (static_cast<std::uint64_t>(m_rngDraws) * 0x9e3779b97f4a7c15ULL));
    }

    m_stats = statsFromJson(root.value(QStringLiteral("stats")).toObject());

    if (root.contains(QStringLiteral("portfolio_state"))) {
        m_portfolio.loadJson(root.value(QStringLiteral("portfolio_state")).toObject());
    }

    // 途中保存は人から受け取ることもあるので、ファイルの中身を確かめてから戻す
    const int maxPlies = std::max(1, m_config.targetMoves);
    restoreFrontierFromJson(root, maxPlies);
    restoreQueuesFromJson(root, maxPlies);

    // 採択した局面は、結果の一覧・出力ファイルに出るので、目標手数の正しい詰み手順のものだけを戻す
    for (const auto& item : root.value(QStringLiteral("found_positions")).toArray()) {
        FoundPosition fp = foundPositionFromJson(item.toObject());
        fp.sfen = TsumePositionOps::canonicalProblemSfen(fp.sfen);
        if (fp.sfen.isEmpty() || fp.pv.size() != m_config.targetMoves
            || !TsumePositionOps::validateMateLine(fp.sfen, fp.pv).valid) {
            continue;
        }
        addFound(fp);
    }
    for (const auto& item : root.value(QStringLiteral("certified_seen")).toArray()) {
        const QString sfen = TsumePositionOps::canonicalProblemSfen(item.toString());
        if (!sfen.isEmpty()) m_certifiedQueuedOrDone.insert(sfen);
    }
    for (const auto& item : root.value(QStringLiteral("visited_hashes")).toArray()) {
        bool ok = false;
        const std::uint64_t h = item.toString().toULongLong(&ok, 16);
        if (ok && m_visitedHashes.insert(h).second) m_visitedOrder.push_back(h);
    }
    const QJsonObject cvObj = root.value(QStringLiteral("cv_bias")).toObject();
    for (auto it = cvObj.constBegin(); it != cvObj.constEnd(); ++it) {
        bool ok = false;
        const int bin = it.key().toInt(&ok);
        const double val = it.value().toDouble(0.0);
        if (ok && bin >= 0 && bin < kCvBinCount && std::isfinite(val) && val > 0.0) {
            m_cvBias[bin] = std::clamp(val, 0.0, kCvMaxBias);
        }
    }
}
