/// @file tsumeclifields.cpp
/// @brief 詰将棋 CLI コマンド（generate-tsume / grow-tsume / splice-tsume）の単一正本 FieldSpec 表の実装

#include "tsumeclifields.h"

#include "tsumegeneratorlimits.h"

#include <QJsonValue>

using namespace FieldSpecs;
using namespace ParamSpecs;

namespace {

using Limits = TsumeGeneratorLimits;

QList<FieldSpec<TsumeshogiGenerator::Settings>> buildGenerateFields()
{
    const TsumeshogiGenerator::Settings d{};
    return {
        intField(QStringLiteral("target_moves"), QStringLiteral("Mate length in plies (odd)."),
                 Limits::kMinTargetMoves, Limits::kMaxTargetMoves, &TsumeshogiGenerator::Settings::targetMoves, d),
        intField(QStringLiteral("max_positions"), QStringLiteral("Stop after this many positions."),
                 1, Limits::kMaxPositions, &TsumeshogiGenerator::Settings::maxPositionsToFind, d),
        intField(QStringLiteral("timeout_ms"),
                 QStringLiteral("Engine time per candidate, per trimming step and per verification."),
                 Limits::kMinTimeoutSec * 1000, Limits::kMaxTimeoutSec * 1000,
                 &TsumeshogiGenerator::Settings::timeoutMs, d)
            .value(QStringLiteral("ms")),
        customField<TsumeshogiGenerator::Settings>(
            integer(QStringLiteral("max_attack_pieces"),
                    QStringLiteral("Maximum attacking pieces on board and in hand."),
                    Limits::kMinAttackPieces, Limits::kMaxAttackPieces)
                .withDefault(d.posGenSettings.maxAttackPieces)
                .alias(QStringLiteral("max-attack")),
            [](TsumeshogiGenerator::Settings& s, const QJsonValue& v) { s.posGenSettings.maxAttackPieces = v.toInt(); },
            [](const TsumeshogiGenerator::Settings& s) { return QJsonValue(s.posGenSettings.maxAttackPieces); }),
        customField<TsumeshogiGenerator::Settings>(
            integer(QStringLiteral("max_defend_pieces"),
                    QStringLiteral("Maximum defending pieces other than the king."),
                    0, Limits::kMaxDefendPieces)
                .withDefault(d.posGenSettings.maxDefendPieces)
                .alias(QStringLiteral("max-defend")),
            [](TsumeshogiGenerator::Settings& s, const QJsonValue& v) { s.posGenSettings.maxDefendPieces = v.toInt(); },
            [](const TsumeshogiGenerator::Settings& s) { return QJsonValue(s.posGenSettings.maxDefendPieces); }),
        customField<TsumeshogiGenerator::Settings>(
            integer(QStringLiteral("attack_range"), QStringLiteral("Placement range around the king."),
                    Limits::kMinAttackRange, Limits::kMaxAttackRange)
                .withDefault(d.posGenSettings.attackRange),
            [](TsumeshogiGenerator::Settings& s, const QJsonValue& v) { s.posGenSettings.attackRange = v.toInt(); },
            [](const TsumeshogiGenerator::Settings& s) { return QJsonValue(s.posGenSettings.attackRange); }),
        customField<TsumeshogiGenerator::Settings>(
            boolean(QStringLiteral("add_remaining_to_defender_hand"),
                    QStringLiteral("Give the pieces not on the board to the defender's hand."),
                    d.posGenSettings.addRemainingToDefenderHand)
                .aliasFlag(QStringLiteral("no-remaining-to-hand"), false),
            [](TsumeshogiGenerator::Settings& s, const QJsonValue& v) {
                s.posGenSettings.addRemainingToDefenderHand = v.toBool();
            },
            [](const TsumeshogiGenerator::Settings& s) {
                return QJsonValue(s.posGenSettings.addRemainingToDefenderHand);
            }),
        boolField(QStringLiteral("allow_final_move_alternatives"),
                  QStringLiteral("Accept positions whose final mating move has alternatives."),
                  &TsumeshogiGenerator::Settings::allowFinalMoveAlternatives, d)
            .aliasFlag(QStringLiteral("no-final-alternatives"), false),
    };
}

QList<FieldSpec<TsumeRetrogradeSettings>> buildGrowCoreFields(const TsumeRetrogradeSettings& d)
{
    return {
        intField(QStringLiteral("target_moves"), QStringLiteral("Target mate length in plies (odd, e.g. 101)."),
                 Limits::kMinTargetMoves, Limits::kMaxTargetMoves, &TsumeRetrogradeSettings::targetMoves, d),
        intField(QStringLiteral("max_positions"), QStringLiteral("Stop after this many certified positions."),
                 1, Limits::kMaxRetroCliPositions, &TsumeRetrogradeSettings::maxPositionsToFind, d),
        intField(QStringLiteral("beam_width"), QStringLiteral("Maximum beam nodes kept per ply layer."),
                 Limits::kMinBeamWidth, Limits::kMaxBeamWidth, &TsumeRetrogradeSettings::beamWidth, d),
        intField(QStringLiteral("branch_factor"),
                 QStringLiteral("Number of retrograde/mutation candidates per expansion."),
                 Limits::kMinBranchFactor, Limits::kMaxBranchFactor, &TsumeRetrogradeSettings::branchFactor, d),
        intField(QStringLiteral("max_attack_pieces"),
                 QStringLiteral("Maximum attacking pieces on board and in hand."),
                 Limits::kMinAttackPieces, Limits::kMaxRetroAttackPieces, &TsumeRetrogradeSettings::maxAttackPieces, d)
            .alias(QStringLiteral("max-attack")),
        intField(QStringLiteral("max_defend_pieces"),
                 QStringLiteral("Maximum defending pieces on board other than the king."),
                 0, Limits::kMaxRetroDefendPieces, &TsumeRetrogradeSettings::maxDefendPieces, d)
            .alias(QStringLiteral("max-defend")),
        intField(QStringLiteral("max_total_board_pieces"),
                 QStringLiteral("Maximum total pieces on the board including the king."),
                 Limits::kMinTotalBoardPieces, Limits::kMaxTotalBoardPieces,
                 &TsumeRetrogradeSettings::maxTotalBoardPieces, d),
        intField(QStringLiteral("step_timeout_ms"),
                 QStringLiteral("Engine time per growth candidate query in milliseconds."),
                 Limits::kMinStepTimeoutMs, Limits::kMaxStepTimeoutMs, &TsumeRetrogradeSettings::stepTimeoutMs, d)
            .value(QStringLiteral("ms")),
        intField(QStringLiteral("verify_query_timeout_ms"),
                 QStringLiteral("Engine time per strict verification/trimming query in milliseconds."),
                 Limits::kMinVerifyQueryTimeoutMs, Limits::kMaxVerifyQueryTimeoutMs,
                 &TsumeRetrogradeSettings::verifyQueryTimeoutMs, d)
            .value(QStringLiteral("ms")),
        scaledInt64Field(QStringLiteral("verify_budget_seconds"),
                         QStringLiteral("Total strict verification and trimming budget per candidate in seconds."),
                         Limits::kMinVerifyBudgetSec, Limits::kMaxVerifyBudgetSec,
                         &TsumeRetrogradeSettings::verifyBudgetMs, 1000LL, d)
            .value(QStringLiteral("seconds")),
        intField(QStringLiteral("hash_mb"),
                 QStringLiteral("Override engine USI_Hash in MiB (0 keeps the registered value)."),
                 0, Limits::kMaxEngineHashMb, &TsumeRetrogradeSettings::engineHashMb, d)
            .value(QStringLiteral("MiB"))
            .omitFromStarted(),
        intField(QStringLiteral("threads"),
                 QStringLiteral("Engine Threads (0 uses 1 thread; KomoringHeights 1.1.0 gives unreliable answers with more)."),
                 0, Limits::kMaxEngineThreads, &TsumeRetrogradeSettings::engineThreads, d)
            .omitFromStarted(),
    };
}

QList<FieldSpec<TsumeRetrogradeSettings>> buildGrowFlagFields(const TsumeRetrogradeSettings& d)
{
    return {
        intField(QStringLiteral("checkpoint_interval_seconds"),
                 QStringLiteral("Interval between automatic checkpoint saves in seconds."),
                 Limits::kMinCheckpointIntervalSec, Limits::kMaxCheckpointIntervalSec,
                 &TsumeRetrogradeSettings::checkpointIntervalSec, d)
            .value(QStringLiteral("seconds"))
            .omitFromStarted(),
        uint64Field(QStringLiteral("rng_seed"), QStringLiteral("Random seed (0 uses a time-based seed)."),
                    0, 2147483647, &TsumeRetrogradeSettings::rngSeed, d)
            .omitFromStarted(),
        boolField(QStringLiteral("add_remaining_to_defender_hand"),
                  QStringLiteral("Give the pieces not on the board to the defender's hand."),
                  &TsumeRetrogradeSettings::addRemainingToDefenderHand, d)
            .aliasFlag(QStringLiteral("no-remaining-to-hand"), false)
            .omitFromStarted(),
        boolField(QStringLiteral("allow_final_move_alternatives"),
                  QStringLiteral("Allow alternatives on the final mating move (default false for strict uniqueness)."),
                  &TsumeRetrogradeSettings::allowFinalMoveAlternatives, d),
        boolField(QStringLiteral("require_no_surplus"),
                  QStringLiteral("Require zero attacker hand pieces at every main-line mate ending."),
                  &TsumeRetrogradeSettings::requireNoSurplus, d),
        boolField(QStringLiteral("strict_min_length"),
                  QStringLiteral("Use go mate infinite and accept only naturally finished MinLength proofs during certification."),
                  &TsumeRetrogradeSettings::strictMinLength, d),
        boolField(QStringLiteral("exclude_similar"),
                  QStringLiteral("Exclude positions whose solution line is similar to an already accepted or excluded problem."),
                  &TsumeRetrogradeSettings::excludeSimilar, d)
            .omitFromStarted(),
        boolField(QStringLiteral("prefer_zero_loss"),
                  QStringLiteral("Prioritize zero-loss retrograde growth (non-increasing attack piece count) and high piece-efficiency scoring."),
                  &TsumeRetrogradeSettings::preferZeroLoss, d),
        boolField(QStringLiteral("cv_metadynamics"),
                  QStringLiteral("Enable Well-Tempered collective-variable metadynamics bias for beam parent diversification."),
                  &TsumeRetrogradeSettings::enableWellTemperedCv, d),
        boolField(QStringLiteral("portfolio_economics"),
                  QStringLiteral("Enable Markowitz covariance portfolio, real-options time value, and spatial Pigouvian congestion tax for beam parent selection."),
                  &TsumeRetrogradeSettings::enablePortfolioEconomics, d),
        boolField(QStringLiteral("immune_filter"),
                  QStringLiteral("Enable adaptive immune cook-epitope filtering and worker-to-worker sharing."),
                  &TsumeRetrogradeSettings::enableImmuneFilter, d),
    };
}

QList<FieldSpec<TsumeSpliceRunner::Config>> buildSpliceRangeFields(const TsumeSpliceRunner::Config& d)
{
    return {
        intField(QStringLiteral("target_moves"),
                 QStringLiteral("Exact target mate length in plies (0 allows any odd length in [min_target_moves, max_target_moves])."),
                 0, Limits::kMaxTargetMoves, &TsumeSpliceRunner::Config::targetMoves, d),
        intField(QStringLiteral("min_target_moves"),
                 QStringLiteral("Minimum mate length in plies when target_moves is 0."),
                 Limits::kMinTargetMoves, Limits::kMaxTargetMoves, &TsumeSpliceRunner::Config::minTargetMoves, d),
        intField(QStringLiteral("max_target_moves"),
                 QStringLiteral("Maximum mate length in plies when target_moves is 0."),
                 Limits::kMinTargetMoves, Limits::kMaxTargetMoves, &TsumeSpliceRunner::Config::maxTargetMoves, d),
        intField(QStringLiteral("min_prefix_plies"), QStringLiteral("Minimum even prefix exon length in plies."),
                 Limits::kMinSplicePrefixPlies, Limits::kMaxSplicePrefixPlies, &TsumeSpliceRunner::Config::minPrefixPlies, d)
            .omitFromStarted(),
        intField(QStringLiteral("max_prefix_plies"), QStringLiteral("Maximum even prefix exon length in plies."),
                 Limits::kMinSplicePrefixPlies, Limits::kMaxSplicePrefixPlies, &TsumeSpliceRunner::Config::maxPrefixPlies, d)
            .omitFromStarted(),
        intField(QStringLiteral("max_positions"),
                 QStringLiteral("Stop after emitting this many spliced candidates/problems."),
                 1, Limits::kMaxRetroCliPositions, &TsumeSpliceRunner::Config::maxPositions, d),
        customField<TsumeSpliceRunner::Config>(
            integer(QStringLiteral("max_attack_pieces"),
                    QStringLiteral("Maximum attacking pieces on board and in hand."),
                    Limits::kMinAttackPieces, Limits::kMaxRetroAttackPieces)
                .withDefault(d.limits.maxAttackPieces)
                .alias(QStringLiteral("max-attack")),
            [](TsumeSpliceRunner::Config& c, const QJsonValue& v) { c.limits.maxAttackPieces = v.toInt(); },
            [](const TsumeSpliceRunner::Config& c) { return QJsonValue(c.limits.maxAttackPieces); })
            .omitFromStarted(),
        customField<TsumeSpliceRunner::Config>(
            integer(QStringLiteral("max_defend_pieces"),
                    QStringLiteral("Maximum defending pieces on board other than the king."),
                    0, Limits::kMaxRetroDefendPieces)
                .withDefault(d.limits.maxDefendPieces)
                .alias(QStringLiteral("max-defend")),
            [](TsumeSpliceRunner::Config& c, const QJsonValue& v) { c.limits.maxDefendPieces = v.toInt(); },
            [](const TsumeSpliceRunner::Config& c) { return QJsonValue(c.limits.maxDefendPieces); })
            .omitFromStarted(),
        customField<TsumeSpliceRunner::Config>(
            integer(QStringLiteral("max_total_board_pieces"),
                    QStringLiteral("Maximum total pieces on the board including the king."),
                    Limits::kMinTotalBoardPieces, Limits::kMaxTotalBoardPieces)
                .withDefault(d.limits.maxTotalBoardPieces),
            [](TsumeSpliceRunner::Config& c, const QJsonValue& v) { c.limits.maxTotalBoardPieces = v.toInt(); },
            [](const TsumeSpliceRunner::Config& c) { return QJsonValue(c.limits.maxTotalBoardPieces); })
            .omitFromStarted(),
    };
}

QList<FieldSpec<TsumeSpliceRunner::Config>> buildSpliceOptionFields(const TsumeSpliceRunner::Config& d)
{
    return {
        boolField(QStringLiteral("wide_junction"),
                  QStringLiteral("Use wide (king + landing square) junctions in addition to exact 3x3+king k-mer junctions."),
                  &TsumeSpliceRunner::Config::useWideJunction, d),
        boolField(QStringLiteral("prefer_zero_loss"),
                  QStringLiteral("Prioritize zero-loss / low-piece-increase exons and sparse high-efficiency suffixes."),
                  &TsumeSpliceRunner::Config::preferZeroLoss, d),
        boolField(QStringLiteral("mirror_donors"),
                  QStringLiteral("Also index horizontally mirrored copies of donor prefix exons to double spatial junction coverage."),
                  &TsumeSpliceRunner::Config::mirrorDonors, d),
        boolField(QStringLiteral("enable_infix"),
                  QStringLiteral("Enable CFG center-embedding (Infix-Splice) inserting compact introns at internal plies alongside prefix splicing."),
                  &TsumeSpliceRunner::Config::enableInfix, d)
            .aliasFlag(QStringLiteral("no-infix"), false),
        boolField(QStringLiteral("enable_fba_multihop"),
                  QStringLiteral("Enable budgeted FBA 2-hop stoichiometric multi-hop splicing for larger ply jumps."),
                  &TsumeSpliceRunner::Config::enableFbaMultihop, d)
            .aliasFlag(QStringLiteral("no-fba-multihop"), false),
        boolField(QStringLiteral("immune_filter"),
                  QStringLiteral("Enable innate local-confluence and adaptive cook-epitope immune filtering during verification."),
                  &TsumeSpliceRunner::Config::enableImmuneFilter, d),
        intField(QStringLiteral("iterations"),
                 QStringLiteral("Iterative splicing rounds when verify is true (certified results feed back into suffixes and donor index)."),
                 Limits::kMinSpliceIterations, Limits::kMaxSpliceIterations, &TsumeSpliceRunner::Config::iterations, d)
            .omitFromStarted(), // started は effectiveIterations を使う
        intField(QStringLiteral("max_per_suffix"),
                 QStringLiteral("Maximum accepted candidates per suffix per round to preserve lineage diversity."),
                 Limits::kMinSpliceMaxPerSuffix, Limits::kMaxSpliceMaxPerSuffix, &TsumeSpliceRunner::Config::maxPerSuffix, d)
            .omitFromStarted(),
        intField(QStringLiteral("min_efficiency_x10"),
                 QStringLiteral("Minimum piece efficiency * 10 (e.g. 35 = 3.5 plies/attack piece) to filter initial suffixes and donors (0 disables)."),
                 Limits::kMinSpliceEfficiencyX10, Limits::kMaxSpliceEfficiencyX10, &TsumeSpliceRunner::Config::minEfficiencyX10, d)
            .omitFromStarted(),
        boolField(QStringLiteral("verify"),
                  QStringLiteral("Strictly certify each spliced candidate with the built-in proof-number search (shortest mate, unique main line, no surplus, no redundant pieces)."),
                  &TsumeSpliceRunner::Config::verify, d),
        intField(QStringLiteral("verify_timeout_ms"),
                 QStringLiteral("Built-in proof-number search timeout per query in milliseconds when verify is true."),
                 Limits::kMinSpliceVerifyTimeoutMs, Limits::kMaxSpliceVerifyTimeoutMs, &TsumeSpliceRunner::Config::verifyTimeoutMs, d)
            .value(QStringLiteral("ms"))
            .omitFromStarted(),
        boolField(QStringLiteral("allow_final_move_alternatives"),
                  QStringLiteral("Allow alternatives on the final mating move during verification (default false)."),
                  &TsumeSpliceRunner::Config::allowFinalMoveAlternatives, d)
            .omitFromStarted(),
        boolField(QStringLiteral("require_no_surplus"),
                  QStringLiteral("Require zero attacker hand pieces at every main-line mate ending during verification."),
                  &TsumeSpliceRunner::Config::requireNoSurplus, d)
            .omitFromStarted(),
        boolField(QStringLiteral("exclude_similar"),
                  QStringLiteral("Exclude verified problems whose solution line is similar to an already accepted or excluded problem."),
                  &TsumeSpliceRunner::Config::excludeSimilar, d)
            .omitFromStarted(),
        customField<TsumeSpliceRunner::Config>(
            boolean(QStringLiteral("add_remaining_to_defender_hand"),
                    QStringLiteral("Give the pieces not on the board to the defender's hand."),
                    d.limits.addRemainingToDefenderHand)
                .aliasFlag(QStringLiteral("no-remaining-to-hand"), false),
            [](TsumeSpliceRunner::Config& c, const QJsonValue& v) { c.limits.addRemainingToDefenderHand = v.toBool(); },
            [](const TsumeSpliceRunner::Config& c) { return QJsonValue(c.limits.addRemainingToDefenderHand); })
            .omitFromStarted(),
        uint64Field(QStringLiteral("rng_seed"), QStringLiteral("Random seed (0 uses a time-based seed)."),
                    0, 2147483647, &TsumeSpliceRunner::Config::rngSeed, d)
            .omitFromStarted(),
    };
}

} // namespace

const QList<FieldSpec<TsumeshogiGenerator::Settings>>& TsumeCliFields::generateFields()
{
    static const QList<FieldSpec<TsumeshogiGenerator::Settings>> fields = buildGenerateFields();
    return fields;
}

const QList<FieldSpec<TsumeRetrogradeSettings>>& TsumeCliFields::growFields()
{
    static const QList<FieldSpec<TsumeRetrogradeSettings>> fields = []() {
        const TsumeRetrogradeSettings d{};
        QList<FieldSpec<TsumeRetrogradeSettings>> out = buildGrowCoreFields(d);
        out.append(buildGrowFlagFields(d));
        return out;
    }();
    return fields;
}

const QList<FieldSpec<TsumeSpliceRunner::Config>>& TsumeCliFields::spliceFields()
{
    static const QList<FieldSpec<TsumeSpliceRunner::Config>> fields = []() {
        const TsumeSpliceRunner::Config d{};
        QList<FieldSpec<TsumeSpliceRunner::Config>> out = buildSpliceRangeFields(d);
        out.append(buildSpliceOptionFields(d));
        return out;
    }();
    return fields;
}
