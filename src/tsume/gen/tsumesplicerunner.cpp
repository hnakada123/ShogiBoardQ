/// @file tsumesplicerunner.cpp
/// @brief De Bruijn エクソン接合・反復連鎖・内蔵 df-pn 厳密検証ランナーの実装

#include "tsumesplicerunner.h"

#include "tsumecertificationpipeline.h"
#include "tsumelineio.h"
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

int countAttackPiecesSfen(const QString& sfen)
{
    shogi::Position pos;
    if (!TsumePositionOps::loadSingleKingProblem(sfen, pos)) return 0;
    return TsumePositionOps::countAttackPieces(pos);
}

bool passesEfficiencyFilter(const QString& line, int minEffX10, int* pliesOut = nullptr, int* atkOut = nullptr)
{
    const auto parsed = TsumeLineIo::parseSfenMovesLine(line);
    if (!parsed || !parsed->hasMoves) return false;
    const int plies = static_cast<int>(parsed->pv.size());
    if (plies < 1 || plies % 2 == 0) return false;
    const int atk = countAttackPiecesSfen(parsed->sfen);
    if (atk <= 0) return false;
    if (pliesOut) *pliesOut = plies;
    if (atkOut) *atkOut = atk;
    if (minEffX10 <= 0) return true;
    return plies * 10 >= minEffX10 * atk;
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

TsumeSpliceRunner::TsumeSpliceRunner(Config config)
    : m_config(std::move(config))
{
    m_config.maxPerSuffix = std::max(1, m_config.maxPerSuffix);
    m_config.minEfficiencyX10 = std::max(0, m_config.minEfficiencyX10);
    m_config.iterations = m_config.verify ? std::max(1, m_config.iterations) : 1;
}

void TsumeSpliceRunner::registerExisting(const QString& raw)
{
    const auto parsed = TsumeLineIo::parseSfenMovesLine(raw);
    if (!parsed) return;
    const QString norm = TsumeRetrogradeOps::normalizeProblemSfen(
        parsed->sfen, m_config.limits.addRemainingToDefenderHand);
    if (!norm.isEmpty()) m_seenSfens.insert(norm);
    if (parsed->hasMoves && m_config.excludeSimilar && !norm.isEmpty()) {
        for (const QString& key : TsumeLineMetrics::diversityKeys(norm, parsed->pv)) {
            m_diversityKeys.insert(key);
        }
    }
}

std::vector<TsumeSpliceRunner::SuffixItem> TsumeSpliceRunner::buildOrderedSuffixes(
    const QStringList& lines, int round)
{
    std::vector<SuffixItem> items;
    items.reserve(static_cast<std::size_t>(lines.size()));
    const int effFilter = (round == 1) ? m_config.minEfficiencyX10 : 0;
    for (const QString& line : lines) {
        int plies = 0;
        int atk = 0;
        if (!passesEfficiencyFilter(line, effFilter, &plies, &atk)) continue;
        const double eff = static_cast<double>(plies) / static_cast<double>(std::max(1, atk));
        const double prio = m_config.preferZeroLoss
            ? static_cast<double>(plies) + eff * 6.0
            : static_cast<double>(plies);
        items.push_back({line, plies, atk, prio, m_rng()});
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
                                              QStringList& roundNewLines, bool countAsFinal,
                                              const Callbacks& callbacks)
{
    if (sfen != cand.sfen && m_seenSfens.contains(sfen)) {
        ++m_stats.skippedSimilar;
        return false;
    }
    QStringList keys;
    if (m_config.excludeSimilar) {
        keys = TsumeLineMetrics::diversityKeys(sfen, pv);
        for (const QString& key : keys) {
            if (m_diversityKeys.contains(key)) {
                ++m_stats.skippedSimilar;
                return false;
            }
        }
    }
    m_seenSfens.insert(sfen);
    for (const QString& key : keys) m_diversityKeys.insert(key);

    const QString fullLine = sfen + QStringLiteral(" moves ") + pv.join(QLatin1Char(' '));
    roundNewLines.append(fullLine);
    m_index.addDonorLine(fullLine, m_config.minPrefixPlies, m_config.maxPrefixPlies, m_config.mirrorDonors);

    if (!countAsFinal) return true;

    FoundRecord rec;
    rec.index = m_stats.found + 1;
    rec.round = round;
    rec.verified = true;
    rec.candidate = cand;
    rec.sfen = sfen;
    rec.pv = pv;
    rec.plies = static_cast<int>(pv.size());
    rec.attackPieces = countAttackPiecesSfen(sfen);
    rec.removedPieces = removedPieces;
    rec.verifyQueries = verifyQueries;
    if (const auto metrics = TsumeLineMetrics::analyzeLine(sfen, pv)) {
        rec.mdlBits = std::round(metrics->positionMdlBits * 10.0) / 10.0;
        rec.logicalDepth = std::round(metrics->logicalDepthIndex * 100.0) / 100.0;
    }
    rec.elapsedMs = m_timer.elapsed();
    if (callbacks.onPositionFound && !callbacks.onPositionFound(rec)) {
        m_stats.abortedByCallback = true;
        return false;
    }
    ++m_stats.found;
    return true;
}

QStringList TsumeSpliceRunner::runRound(const QStringList& suffixLines, int round, int effectiveIterations,
                                        const TsumeExonSplicer::Options& baseOpts,
                                        const std::atomic_bool& stopFlag, const Callbacks& callbacks)
{
    const std::vector<SuffixItem> orderedSuffixes = buildOrderedSuffixes(suffixLines, round);
    const bool isIntermediateExact = (m_config.targetMoves > 0 && round < effectiveIterations && m_config.verify);
    TsumeImmuneFilter::EpitopeLibrary* immunePtr = m_config.enableImmuneFilter ? &m_immuneLib : nullptr;
    QStringList roundNewLines;

    const auto reachedMax = [this]() {
        return m_config.maxPositions > 0 && m_stats.found >= m_config.maxPositions;
    };

    for (const SuffixItem& suf : orderedSuffixes) {
        if (callbacks.onPoll) callbacks.onPoll();
        if (stopFlag.load(std::memory_order_relaxed) || reachedMax() || m_stats.abortedByCallback) {
            break;
        }

        TsumeExonSplicer::Options opts = baseOpts;
        if (isIntermediateExact) {
            opts.targetMoves = 0;
            opts.minTargetMoves = suf.plies + 2;
            opts.maxTargetMoves = m_config.targetMoves;
        }
        const QList<TsumeExonSplicer::SplicedCandidate> prefixCands =
            m_index.spliceOntoLine(suf.line, opts, m_rng, &m_seenSfens);
        QList<TsumeExonSplicer::SplicedCandidate> fbaCands;
        if (m_config.enableFbaMultihop) {
            TsumeExonSplicer::Options fbaOpts = opts;
            fbaOpts.maxCandidates = std::max(1, opts.maxCandidates / 5);
            fbaCands = m_index.spliceFbaTwoHopOntoLine(suf.line, fbaOpts, m_rng, &m_seenSfens);
        }
        QList<TsumeExonSplicer::SplicedCandidate> infixCands;
        if (m_config.enableInfix && m_index.intronCount() > 0) {
            TsumeExonSplicer::Options inOpts = opts;
            inOpts.maxCandidates = std::max(2, opts.maxCandidates / 4);
            infixCands = m_index.spliceInfixOntoLine(suf.line, inOpts, m_rng, &m_seenSfens);
        }
        const QList<TsumeExonSplicer::SplicedCandidate> candidates =
            interleaveCandidates(prefixCands, infixCands, fbaCands);

        int acceptedFromSuffix = 0;
        for (const auto& cand : candidates) {
            if (callbacks.onPoll) callbacks.onPoll();
            if (stopFlag.load(std::memory_order_relaxed) || reachedMax() || m_stats.abortedByCallback) {
                break;
            }
            if (acceptedFromSuffix >= m_config.maxPerSuffix) break;
            ++m_stats.generated;

            if (!m_config.verify) {
                if (emitUnverified(cand, round, callbacks)) ++acceptedFromSuffix;
            } else {
                const int vTarget = isIntermediateExact ? 0 : m_config.targetMoves;
                const int vMin = isIntermediateExact ? (suf.plies + 2) : m_config.minTargetMoves;
                const int vMax = isIntermediateExact ? m_config.targetMoves : m_config.maxTargetMoves;
                const auto policy = TsumeCertificationPipeline::Policy::localStrict(
                    vTarget, vMin, vMax, m_config.verifyTimeoutMs,
                    m_config.allowFinalMoveAlternatives, m_config.requireNoSurplus, immunePtr);
                TsumeCertificationPipeline cert(cand.sfen, policy);
                cert.attachSharedCache(&m_sharedCache);
                m_solver.driveCertifier(cert, m_config.verifyTimeoutMs, stopFlag);
                if (stopFlag.load(std::memory_order_relaxed)) break;

                if (cert.rejectionReason() == TsumeCertificationPipeline::RejectionReason::ImmuneFiltered) {
                    ++m_stats.skippedImmune;
                } else if (cert.stage() != TsumeCertificationPipeline::Stage::Certified || !cert.outcome()) {
                    ++m_stats.rejected;
                    if (cert.rejectionReason() == TsumeCertificationPipeline::RejectionReason::Multiple
                        && cert.cookInfo() && immunePtr) {
                        const TsumeCertificationPipeline::CookInfo& cook = *cert.cookInfo();
                        const QString token = immunePtr->learnFromLine(
                            cert.candidateSfen(), cook.path, cook.mainMove, cook.cookMove);
                        if (!token.isEmpty() && callbacks.onEpitopeLearned) callbacks.onEpitopeLearned(token);
                    }
                } else {
                    const TsumeCertificationPipeline::Outcome& out = *cert.outcome();
                    const bool isFinal = (m_config.targetMoves == 0 || out.pv.size() == m_config.targetMoves);
                    if (handleVerifiedOutcome(out.sfen, out.pv, out.removedPieces, out.queries,
                                              cand, round, roundNewLines, isFinal, callbacks)) {
                        ++acceptedFromSuffix;
                    }
                }
            }
            maybeEmitProgress(callbacks);
        }
    }
    return roundNewLines;
}

TsumeSpliceRunner::Stats TsumeSpliceRunner::run(const std::atomic_bool& stopFlag, const Callbacks& callbacks)
{
    m_stats = Stats{};
    m_stats.totalRounds = m_config.iterations;
    m_lastProgressMs = 0;
    m_index.clear();
    m_seenSfens.clear();
    m_diversityKeys.clear();
    m_sharedCache.clear();
    m_timer.start();

    const QStringList& donors = m_config.donorLines.isEmpty() ? m_config.suffixLines : m_config.donorLines;
    for (const QString& line : donors) {
        if (stopFlag.load(std::memory_order_relaxed)) break;
        if (m_config.minEfficiencyX10 > 0 && !passesEfficiencyFilter(line, m_config.minEfficiencyX10)) continue;
        m_index.addDonorLine(line, m_config.minPrefixPlies, m_config.maxPrefixPlies, m_config.mirrorDonors);
    }
    for (const QString& line : m_config.suffixLines) {
        if (stopFlag.load(std::memory_order_relaxed)) break;
        registerExisting(line);
    }
    for (const QString& line : donors) {
        if (stopFlag.load(std::memory_order_relaxed)) break;
        registerExisting(line);
    }
    for (const QString& line : m_config.excludeLines) {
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

    QStringList currentSuffixes = m_config.suffixLines;
    for (int round = 1; round <= m_config.iterations; ++round) {
        const bool reachedLimit = (m_config.maxPositions > 0 && m_stats.found >= m_config.maxPositions);
        if (stopFlag.load(std::memory_order_relaxed) || reachedLimit
            || m_stats.abortedByCallback || currentSuffixes.isEmpty()) {
            break;
        }
        m_stats.currentRound = round;
        m_stats.exons = m_index.exonCount();
        const QStringList nextSuffixes = runRound(currentSuffixes, round, m_config.iterations,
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
