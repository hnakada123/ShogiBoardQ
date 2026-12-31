#ifndef TSUMESPLICERUNNER_H
#define TSUMESPLICERUNNER_H

/// @file tsumesplicerunner.h
/// @brief De Bruijn エクソン接合・反復連鎖・内蔵 df-pn 厳密検証を駆動するドメインランナー

#include "tsumediversityregistry.h"
#include "tsumeedittypes.h"
#include "tsumeexonsplicer.h"
#include "tsumegeneratorlimits.h"
#include "tsumeimmunefilter.h"
#include "tsumelocalsolver.h"
#include "tsumematecache.h"
#include "tsumeproblemline.h"

#include <QElapsedTimer>
#include <QMetaType>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <vector>

/**
 * @brief エクソン接合（prefix / infix / fba_2hop）と任意の反復厳密検証を実行する CLI 非依存ランナー
 *
 * 厳密検証は TsumeCertificationPipeline::Policy::localStrict + TsumeLocalSolver::driveCertifier に一元委譲し、
 * 出力・進捗表示・中断イベント処理は Callbacks を介して上位（CLI 等）へ委ねる。
 */
class TsumeSpliceRunner
{
public:
    struct Config {
        int targetMoves = 0;
        int minTargetMoves = 15;
        int maxTargetMoves = TsumeGeneratorLimits::kMaxTargetMoves;
        int minPrefixPlies = 2;
        int maxPrefixPlies = 20;
        int maxPositions = 100;
        int iterations = 1;
        int maxPerSuffix = 8;
        int minEfficiencyX10 = 0;
        int verifyTimeoutMs = 1500;
        bool verify = false;
        bool allowFinalMoveAlternatives = false;
        bool requireNoSurplus = true;
        bool preferZeroLoss = false;
        bool mirrorDonors = true;
        bool enableInfix = true;
        bool enableFbaMultihop = true;
        bool enableImmuneFilter = true;
        bool excludeSimilar = true;
        bool useWideJunction = false;
        TsumeEditBoard::Limits limits;
        std::uint64_t rngSeed = 0;
        QStringList suffixLines;
        QStringList donorLines;
        QStringList excludeLines;

        /// 範囲（TsumeGeneratorLimits）に収めた条件。targetMoves の 0 は「範囲の手数ならどれでも」、
        /// maxPositions の 0 は無制限のまま残す
        Config normalized() const;
    };

    struct IndexSummary {
        int suffixes = 0;
        int donors = 0;
        int exons = 0;
        int zeroLossExons = 0;
        int introns = 0;
        int junctionKeys = 0;
        int effectiveIterations = 1;
    };

    struct Stats {
        int generated = 0;
        int found = 0;
        int rejected = 0;
        int skippedSimilar = 0;
        int deferredSimilar = 0;
        int skippedImmune = 0;
        int immuneEpitopes = 0;
        int currentRound = 0;
        int totalRounds = 1;
        int exons = 0;
        bool stopped = false;
        bool abortedByCallback = false;
        qint64 elapsedMs = 0;
    };

    struct FoundRecord {
        int index = 0;
        int round = 0;
        bool verified = false;
        TsumeExonSplicer::SplicedCandidate candidate;
        QString sfen;
        QStringList pv;
        int plies = 0;
        int attackPieces = 0;
        int removedPieces = 0;
        int verifyQueries = 0;
        std::optional<double> mdlBits;
        std::optional<double> logicalDepth;
        qint64 elapsedMs = 0;
    };

    struct RoundSummary {
        int round = 0;
        int roundVerified = 0;
        int totalFound = 0;
        int exons = 0;
        int zeroLossExons = 0;
        qint64 elapsedMs = 0;
    };

    struct Callbacks {
        std::function<void(const IndexSummary&)> onStarted;
        std::function<bool(const FoundRecord&)> onPositionFound;
        std::function<void(const QString&)> onEpitopeLearned;
        std::function<void(const Stats&)> onProgress;
        std::function<void(const RoundSummary&)> onRoundFinished;
        std::function<void()> onPoll;
    };

    explicit TsumeSpliceRunner(const Config& config);
    /// 実行中に別ワーカーで採択された局面を除外する（onPoll 内から呼ぶ）。
    void addExcludeLine(const QString& line);

    TsumeImmuneFilter::EpitopeLibrary& immuneLibrary() { return m_immuneLib; }
    const TsumeImmuneFilter::EpitopeLibrary& immuneLibrary() const { return m_immuneLib; }

    Stats run(const std::atomic_bool& stopFlag, const Callbacks& callbacks = {});

private:
    struct SuffixItem {
        TsumeProblemLine line;
        QString lineage;
        double priority = 0.0;
        std::uint64_t tie = 0;
    };

    void registerExisting(const QString& raw);
    bool verifyCandidate(const TsumeExonSplicer::SplicedCandidate& cand, int round, bool intermediate,
                         const std::atomic_bool& stopFlag, const Callbacks& callbacks,
                         QList<TsumeProblemLine>& roundNewLines);
    std::vector<SuffixItem> buildOrderedSuffixes(const QList<TsumeProblemLine>& lines, int round);
    void maybeEmitProgress(const Callbacks& callbacks);
    bool emitUnverified(const TsumeExonSplicer::SplicedCandidate& cand, int round, const Callbacks& callbacks);
    bool handleVerifiedOutcome(const QString& sfen, const QStringList& pv, int removedPieces, int verifyQueries,
                               const TsumeExonSplicer::SplicedCandidate& cand, int round,
                               QList<TsumeProblemLine>& roundNewLines, bool countAsFinal, const Callbacks& callbacks);
    QList<TsumeProblemLine> runRound(const QList<TsumeProblemLine>& suffixLines, int round, int effectiveIterations,
                                     const TsumeExonSplicer::Options& baseOpts, const std::atomic_bool& stopFlag,
                                     const Callbacks& callbacks);

    Config m_config;
    TsumeExonSplicer::ExonIndex m_index;
    TsumeImmuneFilter::EpitopeLibrary m_immuneLib;
    TsumeMateCache m_sharedCache{200000};
    TsumeLocalSolver m_solver;
    TsumeDiversityRegistry m_diversity;
    QSet<QString> m_liveExcludes;
    std::mt19937_64 m_rng;
    QElapsedTimer m_timer;
    Stats m_stats;
    qint64 m_lastProgressMs = 0;
};

Q_DECLARE_METATYPE(TsumeSpliceRunner::Stats)

#endif // TSUMESPLICERUNNER_H
