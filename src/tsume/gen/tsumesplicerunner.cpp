/// @file tsumesplicerunner.cpp
/// @brief De Bruijn エクソン接合・反復連鎖・内蔵 df-pn 厳密検証ランナーの実装

#include "tsumesplicerunner.h"

#include "tsumecertificationpipeline.h"
#include "tsumelinemetrics.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"

#include <position.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace {

constexpr qint64 kProgressIntervalMs = 1000;

bool passesEfficiencyFilter(const TsumeProblemLine& line, int minEffX10)
{
    if (!line.hasOddMoves() || line.attackPieces <= 0) return false;
    if (minEffX10 <= 0) return true;
    return line.plies() * 10 >= minEffX10 * line.attackPieces;
}

/// prefix / infix / fba_2hop 候補を 2:1:1 のラウンドロビンで混成し、
/// maxPerSuffix 上限や時間枠で新演算子（infix / fba_2hop）が枯渇しないようにする
QList<TsumeExonSplicer::SplicedCandidate> interleaveCandidates(
    const QList<TsumeExonSplicer::SplicedCandidate>& prefix,
    const QList<TsumeExonSplicer::SplicedCandidate>& infix,
    const QList<TsumeExonSplicer::SplicedCandidate>& fba)
{
    QList<TsumeExonSplicer::SplicedCandidate> merged;
    merged.reserve(prefix.size() + infix.size() + fba.size());
    qsizetype ip = 0;
    qsizetype ii = 0;
    qsizetype ifb = 0;
    while (ip < prefix.size() || ii < infix.size() || ifb < fba.size()) {
        for (int k = 0; k < 2 && ip < prefix.size(); ++k) merged.append(prefix.at(ip++));
        if (ii < infix.size()) merged.append(infix.at(ii++));
        if (ifb < fba.size()) merged.append(fba.at(ifb++));
    }
    return merged;
}

} // namespace

TsumeSpliceRunner::TsumeSpliceRunner(const Config& config)
    : m_config(config.normalized())
{
}

TsumeSpliceRunner::Config TsumeSpliceRunner::Config::normalized() const
{
    using Limits = TsumeGeneratorLimits;
    Config out = *this;
    if (targetMoves != 0) out.targetMoves = Limits::oddTargetMoves(targetMoves);
    out.minTargetMoves = qBound(Limits::kMinTargetMoves, minTargetMoves, Limits::kMaxTargetMoves);
    out.maxTargetMoves = qBound(Limits::kMinTargetMoves, maxTargetMoves, Limits::kMaxTargetMoves);
    out.minPrefixPlies = qBound(Limits::kMinSplicePrefixPlies, minPrefixPlies, Limits::kMaxSplicePrefixPlies);
    out.maxPrefixPlies = qBound(Limits::kMinSplicePrefixPlies, maxPrefixPlies, Limits::kMaxSplicePrefixPlies);
    out.maxPositions = qBound(0, maxPositions, Limits::kMaxPositions);
    // 次の段の種にするのは検証済みの作だけなので、検証しないときは1段だけ
    out.iterations = verify ? qBound(Limits::kMinSpliceIterations, iterations, Limits::kMaxSpliceIterations) : 1;
    out.maxPerSuffix = qBound(Limits::kMinSpliceMaxPerSuffix, maxPerSuffix, Limits::kMaxSpliceMaxPerSuffix);
    out.minEfficiencyX10 = qBound(Limits::kMinSpliceEfficiencyX10, minEfficiencyX10, Limits::kMaxSpliceEfficiencyX10);
    out.verifyTimeoutMs =
        qBound(Limits::kMinSpliceVerifyTimeoutMs, verifyTimeoutMs, Limits::kMaxSpliceVerifyTimeoutMs);
    out.limits.maxAttackPieces =
        qBound(Limits::kMinAttackPieces, limits.maxAttackPieces, Limits::kMaxRetroAttackPieces);
    out.limits.maxDefendPieces = qBound(0, limits.maxDefendPieces, Limits::kMaxRetroDefendPieces);
    out.limits.maxTotalBoardPieces =
        qBound(Limits::kMinTotalBoardPieces, limits.maxTotalBoardPieces, Limits::kMaxTotalBoardPieces);
    return out;
}

void TsumeSpliceRunner::registerExisting(const QString& raw)
{
    m_diversity.registerLine(raw, m_config.limits.addRemainingToDefenderHand, m_config.excludeSimilar);
}

void TsumeSpliceRunner::addExcludeLine(const QString& line)
{
    const QString sfen = m_diversity.registerLine(line, m_config.limits.addRemainingToDefenderHand,
                                                  m_config.excludeSimilar);
    if (!sfen.isEmpty()) m_liveExcludes.insert(sfen);
}

std::vector<TsumeSpliceRunner::SuffixItem> TsumeSpliceRunner::buildOrderedSuffixes(
    const QList<TsumeProblemLine>& lines, int round)
{
    std::vector<SuffixItem> items;
    items.reserve(static_cast<std::size_t>(lines.size()));
    const int effFilter = (round == 1) ? m_config.minEfficiencyX10 : 0;
    for (const TsumeProblemLine& line : lines) {
        if (!passesEfficiencyFilter(line, effFilter)) continue;
        const int plies = line.plies();
        const int atk = line.attackPieces;
        const double eff = static_cast<double>(plies) / static_cast<double>(std::max(1, atk));
        double prio = m_config.preferZeroLoss
            ? static_cast<double>(plies) + eff * 6.0
            : static_cast<double>(plies);
        // Python 側で混ぜた種が手数順に戻らないよう、4〜8手の接合を同じ優先度にする。
        if (m_config.targetMoves >= TsumeGeneratorLimits::kLongPliesThreshold) {
            const int gap = m_config.targetMoves - plies;
            prio = (gap >= 4 && gap <= 8 ? 2.0 : gap == 2 ? 1.0 : 0.0)
                   + (m_config.preferZeroLoss ? std::min(0.9, eff * 0.1) : 0.0);
        }
        const QString lineage = TsumeExonSplicer::lineageKeyTail8(line.startPosition, line.pv);
        items.push_back({line, lineage, prio, m_rng()});
    }
    std::sort(items.begin(), items.end(), [](const SuffixItem& a, const SuffixItem& b) {
        if (std::abs(a.priority - b.priority) > 1e-6) return a.priority > b.priority;
        return a.tie < b.tie;
    });
    return items;
}

void TsumeSpliceRunner::maybeEmitProgress(const Callbacks& callbacks)
{
    if (!callbacks.onProgress || m_timer.elapsed() - m_lastProgressMs < kProgressIntervalMs) return;
    m_lastProgressMs = m_timer.elapsed();
    m_stats.immuneEpitopes = m_immuneLib.size();
    m_stats.exons = m_index.exonCount();
    m_stats.elapsedMs = m_lastProgressMs;
    callbacks.onProgress(m_stats);
}

bool TsumeSpliceRunner::emitUnverified(const TsumeExonSplicer::SplicedCandidate& cand, int round,
                                       const Callbacks& callbacks)
{
    FoundRecord rec;
    rec.index = m_stats.found + 1;
    rec.round = round;
    rec.verified = false;
    rec.candidate = cand;
    rec.sfen = cand.sfen;
    rec.elapsedMs = m_timer.elapsed();
    if (callbacks.onPositionFound && !callbacks.onPositionFound(rec)) {
        m_stats.abortedByCallback = true;
        return false;
    }
    ++m_stats.found;
    return true;
}

bool TsumeSpliceRunner::handleVerifiedOutcome(const QString& sfen, const QStringList& pv,
                                              int removedPieces, int verifyQueries,
                                              const TsumeExonSplicer::SplicedCandidate& cand, int round,
                                              QList<TsumeProblemLine>& roundNewLines, bool countAsFinal,
                                              const Callbacks& callbacks)
{
    if (sfen != cand.sfen && m_diversity.containsSfen(sfen)) {
        ++m_stats.skippedSimilar;
        return false;
    }
    if (m_diversity.isSimilar(sfen, pv, m_config.excludeSimilar)) {
        ++m_stats.skippedSimilar;
        return false;
    }
    m_diversity.registerAccepted(sfen, pv, m_config.excludeSimilar);

    const auto parsedLine = TsumeProblemLine::fromSfenAndPv(sfen, pv);
    if (parsedLine) {
        roundNewLines.append(*parsedLine);
        m_index.addDonorLine(*parsedLine, m_config.minPrefixPlies, m_config.maxPrefixPlies, m_config.mirrorDonors);
    }

    if (!countAsFinal) return true;

    FoundRecord rec;
    rec.index = m_stats.found + 1;
    rec.round = round;
    rec.verified = true;
    rec.candidate = cand;
    rec.sfen = sfen;
    rec.pv = pv;
    rec.plies = static_cast<int>(pv.size());
    rec.attackPieces = parsedLine ? parsedLine->attackPieces : 0;
    rec.removedPieces = removedPieces;
    rec.verifyQueries = verifyQueries;
    if (parsedLine) {
        if (const auto complexity = TsumeLineMetrics::analyzeComplexity(parsedLine->startPosition, pv)) {
            rec.mdlBits = std::round(complexity->positionMdlBits * 10.0) / 10.0;
            rec.logicalDepth = std::round(complexity->logicalDepthIndex * 100.0) / 100.0;
        }
    }
    rec.elapsedMs = m_timer.elapsed();
    if (callbacks.onPositionFound && !callbacks.onPositionFound(rec)) {
        m_stats.abortedByCallback = true;
        return false;
    }
    ++m_stats.found;
    return true;
}

bool TsumeSpliceRunner::verifyCandidate(const TsumeExonSplicer::SplicedCandidate& cand, int round, bool intermediate,
                                       const std::atomic_bool& stopFlag, const Callbacks& callbacks,
                                       QList<TsumeProblemLine>& roundNewLines)
{
    if (m_liveExcludes.contains(cand.sfen)) {
        ++m_stats.skippedSimilar;
        return false;
    }
    auto* immune = m_config.enableImmuneFilter ? &m_immuneLib : nullptr;
    const auto policy = TsumeCertificationPipeline::Policy::localStrict(
        intermediate ? 0 : m_config.targetMoves, intermediate ? cand.suffixPlies + 2 : m_config.minTargetMoves,
        intermediate ? m_config.targetMoves : m_config.maxTargetMoves, m_config.verifyTimeoutMs,
        m_config.allowFinalMoveAlternatives, m_config.requireNoSurplus, immune);
    TsumeCertificationPipeline cert(cand.sfen, policy);
    cert.attachSharedCache(&m_sharedCache);
    m_solver.driveCertifier(cert, m_config.verifyTimeoutMs, stopFlag);
    if (stopFlag.load(std::memory_order_relaxed)) return false;
    if (cert.rejectionReason() == TsumeCertificationPipeline::RejectionReason::ImmuneFiltered) {
        ++m_stats.skippedImmune;
        return false;
    }
    if (cert.stage() != TsumeCertificationPipeline::Stage::Certified || !cert.outcome()) {
        ++m_stats.rejected;
        if (cert.rejectionReason() == TsumeCertificationPipeline::RejectionReason::Multiple
            && cert.cookInfo() && immune) {
            const auto& cook = *cert.cookInfo();
            const QString token = immune->learnFromLine(cert.candidateSfen(), cook.path, cook.mainMove, cook.cookMove);
            if (!token.isEmpty() && callbacks.onEpitopeLearned) callbacks.onEpitopeLearned(token);
        }
        return false;
    }
    const auto& out = *cert.outcome();
    const bool isFinal = m_config.targetMoves == 0 || out.pv.size() == m_config.targetMoves;
    return handleVerifiedOutcome(out.sfen, out.pv, out.removedPieces, out.queries, cand, round,
                                 roundNewLines, isFinal, callbacks);
}

QList<TsumeProblemLine> TsumeSpliceRunner::runRound(const QList<TsumeProblemLine>& suffixLines, int round,
                                                    int effectiveIterations, const TsumeExonSplicer::Options& baseOpts,
                                                    const std::atomic_bool& stopFlag, const Callbacks& callbacks)
{
    const std::vector<SuffixItem> orderedSuffixes = buildOrderedSuffixes(suffixLines, round);
    const bool isIntermediateExact = (m_config.targetMoves > 0 && round < effectiveIterations && m_config.verify);
    using Candidate = TsumeExonSplicer::SplicedCandidate;
    std::vector<std::pair<std::size_t, Candidate>> deferred;
    std::vector<int> accepted(orderedSuffixes.size(), 0);
    QList<TsumeProblemLine> roundNewLines;

    const auto reachedMax = [this]() {
        return m_config.maxPositions > 0 && m_stats.found >= m_config.maxPositions;
    };

    for (std::size_t index = 0; index < orderedSuffixes.size(); ++index) {
        const SuffixItem& suf = orderedSuffixes[index];
        if (callbacks.onPoll) callbacks.onPoll();
        if (stopFlag.load(std::memory_order_relaxed) || reachedMax() || m_stats.abortedByCallback) {
            break;
        }

        TsumeExonSplicer::Options opts = baseOpts;
        if (isIntermediateExact) {
            opts.targetMoves = 0;
            opts.minTargetMoves = suf.line.plies() + 2;
            opts.maxTargetMoves = m_config.targetMoves;
        }
        const QList<TsumeExonSplicer::SplicedCandidate> prefixCands =
            m_index.spliceOntoLine(suf.line, suf.lineage, opts, m_rng, &m_diversity.seenSfens());
        QList<TsumeExonSplicer::SplicedCandidate> fbaCands;
        if (m_config.enableFbaMultihop) {
            TsumeExonSplicer::Options fbaOpts = opts;
            fbaOpts.maxCandidates = std::max(1, opts.maxCandidates / 5);
            fbaCands = m_index.spliceFbaTwoHopOntoLine(suf.line, suf.lineage, fbaOpts, m_rng, &m_diversity.seenSfens());
        }
        QList<TsumeExonSplicer::SplicedCandidate> infixCands;
        if (m_config.enableInfix && m_index.intronCount() > 0) {
            TsumeExonSplicer::Options inOpts = opts;
            inOpts.maxCandidates = std::max(2, opts.maxCandidates / 4);
            infixCands = m_index.spliceInfixOntoLine(suf.line, suf.lineage, inOpts, m_rng, &m_diversity.seenSfens());
        }
        const QList<TsumeExonSplicer::SplicedCandidate> candidates =
            interleaveCandidates(prefixCands, infixCands, fbaCands);

        int& acceptedFromSuffix = accepted[index];
        for (const auto& cand : candidates) {
            if (callbacks.onPoll) callbacks.onPoll();
            if (stopFlag.load(std::memory_order_relaxed) || reachedMax() || m_stats.abortedByCallback) {
                break;
            }
            if (acceptedFromSuffix >= m_config.maxPerSuffix) break;
            ++m_stats.generated;

            if (!m_config.verify) {
                if (emitUnverified(cand, round, callbacks)) ++acceptedFromSuffix;
            } else if (m_config.excludeSimilar && deferred.size() < 4096
                       && m_diversity.isSimilar(cand.sfen, cand.expectedPrefix + suf.line.pv.mid(cand.infixCutPly))) {
                // 予想手順と証明後の手順は異なり得る。除外せず、他の種を先に試す。
                deferred.emplace_back(index, cand);
                ++m_stats.deferredSimilar;
            } else if (verifyCandidate(cand, round, isIntermediateExact, stopFlag, callbacks, roundNewLines)) {
                ++acceptedFromSuffix;
            }
            maybeEmitProgress(callbacks);
        }
    }
    for (const auto& [index, cand] : deferred) {
        if (callbacks.onPoll) callbacks.onPoll();
        if (stopFlag.load(std::memory_order_relaxed) || reachedMax() || m_stats.abortedByCallback) break;
        if (accepted[index] >= m_config.maxPerSuffix) continue;
        if (verifyCandidate(cand, round, isIntermediateExact, stopFlag, callbacks, roundNewLines)) ++accepted[index];
        maybeEmitProgress(callbacks);
    }
    return roundNewLines;
}

TsumeSpliceRunner::Stats TsumeSpliceRunner::run(const std::atomic_bool& stopFlag, const Callbacks& callbacks)
{
    m_stats = Stats{};
    m_stats.totalRounds = m_config.iterations;
    m_lastProgressMs = 0;
    m_index.clear();
    m_diversity.clear();
    m_liveExcludes.clear();
    m_sharedCache.clear();
    m_timer.start();

    const QStringList& donors = m_config.donorLines.isEmpty() ? m_config.suffixLines : m_config.donorLines;
    QList<TsumeProblemLine> initialSuffixes;
    initialSuffixes.reserve(m_config.suffixLines.size());
    for (const QString& raw : std::as_const(m_config.suffixLines)) {
        if (stopFlag.load(std::memory_order_relaxed)) break;
        if (auto parsed = TsumeProblemLine::parse(raw, true)) {
            if (m_config.donorLines.isEmpty()) {
                if (m_config.minEfficiencyX10 == 0 || passesEfficiencyFilter(*parsed, m_config.minEfficiencyX10)) {
                    m_index.addDonorLine(*parsed, m_config.minPrefixPlies, m_config.maxPrefixPlies, m_config.mirrorDonors);
                }
            }
            initialSuffixes.append(std::move(*parsed));
        }
        registerExisting(raw);
    }
    if (!m_config.donorLines.isEmpty()) {
        for (const QString& raw : donors) {
            if (stopFlag.load(std::memory_order_relaxed)) break;
            if (const auto parsed = TsumeProblemLine::parse(raw, true)) {
                if (m_config.minEfficiencyX10 == 0 || passesEfficiencyFilter(*parsed, m_config.minEfficiencyX10)) {
                    m_index.addDonorLine(*parsed, m_config.minPrefixPlies, m_config.maxPrefixPlies, m_config.mirrorDonors);
                }
            }
            registerExisting(raw);
        }
    }
    for (const QString& line : std::as_const(m_config.excludeLines)) {
        if (stopFlag.load(std::memory_order_relaxed)) break;
        registerExisting(line);
    }
    m_stats.exons = m_index.exonCount();

    m_rng.seed(m_config.rngSeed > 0
        ? m_config.rngSeed
        : static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));

    TsumeExonSplicer::Options baseOpts;
    baseOpts.targetMoves = m_config.targetMoves;
    baseOpts.minTargetMoves = m_config.minTargetMoves;
    baseOpts.maxTargetMoves = m_config.maxTargetMoves;
    baseOpts.maxCandidates = std::min(32, std::max(m_config.maxPerSuffix * 2, m_config.maxPositions));
    baseOpts.preferCrossLineage = true;
    baseOpts.preferZeroLoss = m_config.preferZeroLoss;
    baseOpts.filterZeroMode = true;
    baseOpts.useWideJunction = m_config.useWideJunction;
    baseOpts.limits = m_config.limits;

    if (callbacks.onStarted) {
        callbacks.onStarted(IndexSummary{
            static_cast<int>(m_config.suffixLines.size()),
            m_index.donorCount(),
            m_index.exonCount(),
            m_index.zeroLossExonCount(),
            m_index.intronCount(),
            m_index.junctionKeyCount(),
            m_config.iterations,
        });
    }

    QList<TsumeProblemLine> currentSuffixes = std::move(initialSuffixes);
    for (int round = 1; round <= m_config.iterations; ++round) {
        const bool reachedLimit = (m_config.maxPositions > 0 && m_stats.found >= m_config.maxPositions);
        if (stopFlag.load(std::memory_order_relaxed) || reachedLimit
            || m_stats.abortedByCallback || currentSuffixes.isEmpty()) {
            break;
        }
        m_stats.currentRound = round;
        m_stats.exons = m_index.exonCount();
        const QList<TsumeProblemLine> nextSuffixes = runRound(currentSuffixes, round, m_config.iterations,
                                                              baseOpts, stopFlag, callbacks);
        if (m_config.iterations > 1 && !m_stats.abortedByCallback && callbacks.onRoundFinished) {
            callbacks.onRoundFinished(RoundSummary{
                round,
                static_cast<int>(nextSuffixes.size()),
                m_stats.found,
                m_index.exonCount(),
                m_index.zeroLossExonCount(),
                m_timer.elapsed(),
            });
        }
        currentSuffixes = nextSuffixes;
    }

    m_stats.immuneEpitopes = m_immuneLib.size();
    m_stats.exons = m_index.exonCount();
    m_stats.stopped = stopFlag.load(std::memory_order_relaxed);
    m_stats.elapsedMs = m_timer.elapsed();
    return m_stats;
}
