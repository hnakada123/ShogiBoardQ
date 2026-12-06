/// @file clicommandspecs.cpp
/// @brief shogiboardq-cli のコマンドごとの引数の表と変換の実装

#include "clicommandspecs.h"
#include "boardsquaresize.h"
#include "kifuformat.h"
#include "tsumeshogisettings.h"

#include <QCommandLineParser>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <cmath>

using namespace ParamSpecs;
using Type = ParamSpec::Type;

namespace {
/// 全パラメータを JSON で渡すオプション（引数名は JSON の名前。コマンドラインのオプションが優先する）
QString paramsJsonOption()
{
    return QStringLiteral("params-json");
}

ParamSpec engine()
{
    return string(QStringLiteral("engine"),
                  QStringLiteral("Name of a USI engine registered in ShogiBoardQ, exactly as listed by list-engines."))
        .length(1, 256).require().value(QStringLiteral("name"));
}
ParamSpec sfen(bool required)
{
    ParamSpec spec = string(QStringLiteral("sfen"),
                            QStringLiteral("Position in SFEN (board, side to move b/w, hands, move number), or 'startpos' "
                                           "for the initial position. A leading 'position sfen ' is accepted."))
                         .length(1, 512).value(QStringLiteral("sfen"));
    return required ? spec.require() : spec.withDefault(QStringLiteral("startpos"));
}
ParamSpec moves()
{
    return stringArray(QStringLiteral("moves"),
                       QStringLiteral("USI moves played after the start position, e.g. [\"7g7f\", \"3c3d\"] "
                                      "(space separated on the command line). Drops use 'P*5e'."))
        .atMost(1000).withDefault(QJsonArray()).value(QStringLiteral("moves")).matching(usiMovePattern());
}
ParamSpec stdinControl()
{
    return boolean(QStringLiteral("stdin_control"), QStringLiteral("Stop when a line 'stop' arrives on stdin or stdin is closed."));
}
ParamSpec overwrite()
{
    return boolean(QStringLiteral("overwrite"),
                   QStringLiteral("Allow replacing an existing file. Without it an existing file is an error."));
}
ParamSpec path(const QString& name, const QString& description)
{
    return string(name, description).length(1, 4096).value(QStringLiteral("path"));
}
ParamSpec seconds(const QString& description, qint64 defaultValue)
{
    return integer(QStringLiteral("seconds"), description, 1, 600).withDefault(defaultValue);
}
/// 範囲のある設定の宣言（GUI の欄と同じ範囲と既定値）から作る整数の引数
ParamSpec bounded(const QString& name, const QString& description, const BoundedSetting<int>& setting)
{
    return integer(name, description, setting.minimum(), setting.maximum()).withDefault(setting.defaultValue());
}
/// 最終手の別の詰め方を許すか（旧名 --no-final-alternatives は false）
ParamSpec allowFinalAlternatives(const QString& description)
{
    return boolean(QStringLiteral("allow_final_move_alternatives"), description, true)
        .aliasFlag(QStringLiteral("no-final-alternatives"), false);
}

/// 棋譜の形式の名前（保存できる形式。形式の表 KifuFormats から作る）
QStringList kifuFormats()
{
    return KifuFormats::savableNames();
}

/// 既定値が true の真偽値を false にするオプション（--no-<名前>）
QString negatedOption(const ParamSpec& spec)
{
    return QStringLiteral("no-") + CliCommandSpecs::optionName(spec.name);
}

bool hasNegatedOption(const ParamSpec& spec)
{
    return spec.type == Type::Boolean && spec.defaultValue.toBool();
}

QString valueNameOf(const ParamSpec& spec)
{
    return spec.valueName.isEmpty() ? QStringLiteral("value") : spec.valueName;
}

/// 使い方に出す1つのオプション（任意のものは [] で囲む。既定値が true の真偽値は --no-<名前>）
QString optionUsage(const ParamSpec& spec)
{
    QString text = QStringLiteral("--") + (hasNegatedOption(spec) ? negatedOption(spec) : CliCommandSpecs::optionName(spec.name));
    if (spec.type != Type::Boolean) text += QLatin1Char(' ') + valueNameOf(spec);
    return spec.required ? text : QLatin1Char('[') + text + QLatin1Char(']');
}

/// オプションの文字列を引数の型の値にする（scale は旧名の単位の換算。整数は切り上げ）
std::optional<QJsonValue> optionValue(const ParamSpec& spec, const QString& text, double scale, const QString& option,
                                      QString* error)
{
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    switch (spec.type) {
    case Type::Integer: {
        bool ok = false;
        const qint64 number = text.toLongLong(&ok);
        if (!ok) {
            if (error) *error = QStringLiteral("--%1 must be an integer").arg(option);
            return std::nullopt;
        }
        return QJsonValue(scale == 1.0 ? static_cast<double>(number) : std::ceil(static_cast<double>(number) * scale));
    }
    case Type::StringArray:
        return QJsonValue(QJsonArray::fromStringList(text.split(whitespace, Qt::SkipEmptyParts)));
    default:
        return QJsonValue(text);
    }
}

/// --help に出す説明（範囲と既定値を添える）
QString optionHelp(const ParamSpec& spec)
{
    QString text = spec.description;
    QStringList notes;
    if (spec.type == Type::Integer && spec.minimum && spec.maximum)
        notes << QStringLiteral("%1-%2").arg(*spec.minimum).arg(*spec.maximum);
    if (spec.type != Type::Boolean && !spec.defaultValue.isUndefined())
        notes << QStringLiteral("default %1").arg(spec.defaultValue.toVariant().toString());
    if (spec.required) notes << QStringLiteral("required");
    if (!notes.isEmpty()) text += QStringLiteral(" (") + notes.join(QStringLiteral(", ")) + QLatin1Char(')');
    return text;
}
} // namespace

const QList<OperationSpec>& CliCommandSpecs::all()
{
    static const QList<OperationSpec> table = {
        {QStringLiteral("version"), QStringLiteral("Print the application version"), {}},
        {QStringLiteral("describe"), QStringLiteral("Print the parameters of every command and automation method as JSON Schema"), {}},
        {QStringLiteral("environment"),
         QStringLiteral("Print the version, automation socket, endpoint file, settings file, message limit, error kinds "
                        "and readable/writable file suffixes as JSON"), {}},
        {QStringLiteral("list-engines"), QStringLiteral("List USI engines registered in ShogiBoardQ"), {}},
        {QStringLiteral("validate-sfen"), QStringLiteral("Validate a SFEN and report turn/hands/check/legal moves"), {sfen(true)}},
        {QStringLiteral("convert-kifu"), QStringLiteral("Convert a kifu file or text to another format"),
         {path(QStringLiteral("input_path"), QStringLiteral("Input kifu file (absolute path). Either input_path or text is required."))
              .alias(QStringLiteral("input")),
          string(QStringLiteral("text"), QStringLiteral("Input kifu text. Either input_path or text is required."))
              .length(1, 2000000),
          choice(QStringLiteral("input_format"), QStringLiteral("Input format ('auto' detects it from the content)."),
                 QStringList{QStringLiteral("auto")} + kifuFormats())
              .withDefault(QStringLiteral("auto")),
          choice(QStringLiteral("output_format"), QStringLiteral("Output format ('sfen' lists the position after each move)."),
                 kifuFormats() + QStringList{QStringLiteral("sfen")})
              .require(),
          path(QStringLiteral("output_path"), QStringLiteral("Write the result to this file (absolute path) instead of returning it."))
              .alias(QStringLiteral("output")),
          overwrite()}},
        {QStringLiteral("render-board"), QStringLiteral("Render a position as a PNG image"),
         {sfen(false),
          path(QStringLiteral("output_path"), QStringLiteral("Output image path (absolute, .png recommended)."))
              .require().alias(QStringLiteral("output")),
          integer(QStringLiteral("square_size"), QStringLiteral("Square width in pixels."), BoardSquareSize::kMin,
                  BoardSquareSize::kMax).withDefault(BoardSquareSize::kDefault).value(QStringLiteral("px")),
          boolean(QStringLiteral("flip"), QStringLiteral("View from the white (gote) side.")),
          string(QStringLiteral("last_move"), QStringLiteral("USI move to highlight.")).value(QStringLiteral("move"))
              .matching(usiMovePattern()),
          string(QStringLiteral("black_name"), QStringLiteral("Name shown for black (sente).")).length(0, 64).value(QStringLiteral("name")),
          string(QStringLiteral("white_name"), QStringLiteral("Name shown for white (gote).")).length(0, 64).value(QStringLiteral("name")),
          overwrite()}},
        {QStringLiteral("analyze"), QStringLiteral("Analyse a position with a registered engine (JSON Lines)"),
         {engine(), sfen(false), moves(), stdinControl(), seconds(QStringLiteral("Thinking time in seconds."), 10),
          integer(QStringLiteral("multipv"), QStringLiteral("Number of candidate lines."), 1, 10).withDefault(1)}},
        {QStringLiteral("analyze-kifu"),
         QStringLiteral("Analyse every main-line position of a record with one engine process (JSON Lines)"),
         {engine(),
          path(QStringLiteral("input_path"), QStringLiteral("Kifu file (absolute path). Either input_path or text is required."))
              .alias(QStringLiteral("input")),
          string(QStringLiteral("text"), QStringLiteral("Kifu text. Either input_path or text is required.")).length(1, 2000000),
          choice(QStringLiteral("input_format"), QStringLiteral("Input format ('auto' detects it from the content)."),
                 QStringList{QStringLiteral("auto")} + kifuFormats())
              .withDefault(QStringLiteral("auto")),
          integer(QStringLiteral("from_ply"), QStringLiteral("First position (0 = the start position, N = after N moves)."), 0, 10000)
              .withDefault(0),
          integer(QStringLiteral("to_ply"), QStringLiteral("Last position (inclusive; default: the end of the main line)."), 0, 10000),
          integer(QStringLiteral("seconds_per_position"), QStringLiteral("Thinking time per position in seconds."), 1, 600)
              .withDefault(1),
          integer(QStringLiteral("multipv"), QStringLiteral("Number of candidate lines."), 1, 10).withDefault(1),
          stdinControl()}},
        {QStringLiteral("mate"),
         QStringLiteral("Search for a mate with an engine that supports go mate (JSON Lines). Like the GUI, a position "
                        "without moves where only one side has a king is searched with the other side (the attacker) to move"),
         {engine(), sfen(true), moves(), stdinControl(), seconds(QStringLiteral("Search time in seconds."), 10)}},
        {QStringLiteral("generate-tsume"), QStringLiteral("Generate tsume problems (JSON Lines)"),
         {engine(), stdinControl(),
          // 範囲と既定値は GUI の生成ダイアログと同じ宣言（TsumeshogiSettings。生成上限の 0 = 無制限は GUI だけ）
          bounded(QStringLiteral("target_moves"), QStringLiteral("Mate length in plies (odd)."),
                  TsumeshogiSettings::tsumeshogiGeneratorTargetMoves),
          integer(QStringLiteral("max_positions"), QStringLiteral("Stop after this many positions."), 1,
                  TsumeshogiSettings::tsumeshogiGeneratorMaxPositions.maximum())
              .withDefault(TsumeshogiSettings::tsumeshogiGeneratorMaxPositions.defaultValue()),
          integer(QStringLiteral("timeout_ms"), QStringLiteral("Engine time per candidate, per trimming step and per verification."),
                  TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec.minimum() * 1000,
                  TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec.maximum() * 1000)
              .withDefault(TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec.defaultValue() * 1000).value(QStringLiteral("ms")),
          bounded(QStringLiteral("max_attack_pieces"), QStringLiteral("Maximum attacking pieces on board and in hand."),
                  TsumeshogiSettings::tsumeshogiGeneratorMaxAttackPieces).alias(QStringLiteral("max-attack")),
          bounded(QStringLiteral("max_defend_pieces"), QStringLiteral("Maximum defending pieces other than the king."),
                  TsumeshogiSettings::tsumeshogiGeneratorMaxDefendPieces).alias(QStringLiteral("max-defend")),
          bounded(QStringLiteral("attack_range"), QStringLiteral("Placement range around the king."),
                  TsumeshogiSettings::tsumeshogiGeneratorAttackRange),
          boolean(QStringLiteral("add_remaining_to_defender_hand"),
                  QStringLiteral("Give the pieces not on the board to the defender's hand."), true)
              .aliasFlag(QStringLiteral("no-remaining-to-hand"), false),
          allowFinalAlternatives(QStringLiteral("Accept positions whose final mating move has alternatives."))}},
        {QStringLiteral("grow-tsume"),
         QStringLiteral("Grow long tsume problems from mate positions via retrograde search, mutation and strict verification (JSON Lines)"),
         {engine(), stdinControl(),
          integer(QStringLiteral("target_moves"), QStringLiteral("Target mate length in plies (odd, e.g. 101)."),
                  TsumeGeneratorLimits::kMinTargetMoves,
                  TsumeGeneratorLimits::kMaxTargetMoves)
              .withDefault(101),
          integer(QStringLiteral("max_positions"), QStringLiteral("Stop after this many certified positions."), 1,
                  TsumeGeneratorLimits::kMaxRetroCliPositions)
              .withDefault(1),
          integer(QStringLiteral("beam_width"), QStringLiteral("Maximum beam nodes kept per ply layer."),
                  TsumeGeneratorLimits::kMinBeamWidth, TsumeGeneratorLimits::kMaxBeamWidth)
              .withDefault(12),
          integer(QStringLiteral("branch_factor"), QStringLiteral("Number of retrograde/mutation candidates per expansion."),
                  TsumeGeneratorLimits::kMinBranchFactor, TsumeGeneratorLimits::kMaxBranchFactor)
              .withDefault(24),
          integer(QStringLiteral("max_attack_pieces"), QStringLiteral("Maximum attacking pieces on board and in hand."),
                  TsumeGeneratorLimits::kMinAttackPieces, TsumeGeneratorLimits::kMaxRetroAttackPieces)
              .withDefault(20).alias(QStringLiteral("max-attack")),
          integer(QStringLiteral("max_defend_pieces"), QStringLiteral("Maximum defending pieces on board other than the king."),
                  0, TsumeGeneratorLimits::kMaxRetroDefendPieces)
              .withDefault(14).alias(QStringLiteral("max-defend")),
          integer(QStringLiteral("max_total_board_pieces"), QStringLiteral("Maximum total pieces on the board including the king."),
                  TsumeGeneratorLimits::kMinTotalBoardPieces, TsumeGeneratorLimits::kMaxTotalBoardPieces)
              .withDefault(30),
          integer(QStringLiteral("step_timeout_ms"), QStringLiteral("Engine time per growth candidate query in milliseconds."),
                  TsumeGeneratorLimits::kMinStepTimeoutMs, TsumeGeneratorLimits::kMaxStepTimeoutMs)
              .withDefault(5000).value(QStringLiteral("ms")),
          integer(QStringLiteral("verify_query_timeout_ms"), QStringLiteral("Engine time per strict verification/trimming query in milliseconds."),
                  TsumeGeneratorLimits::kMinVerifyQueryTimeoutMs, TsumeGeneratorLimits::kMaxVerifyQueryTimeoutMs)
              .withDefault(15000).value(QStringLiteral("ms")),
          integer(QStringLiteral("verify_budget_seconds"), QStringLiteral("Total strict verification and trimming budget per candidate in seconds."),
                  TsumeGeneratorLimits::kMinVerifyBudgetSec, TsumeGeneratorLimits::kMaxVerifyBudgetSec)
              .withDefault(1800).value(QStringLiteral("seconds")),
          integer(QStringLiteral("hash_mb"), QStringLiteral("Override engine USI_Hash in MiB (0 keeps the registered value)."),
                  0, TsumeGeneratorLimits::kMaxEngineHashMb)
              .withDefault(0).value(QStringLiteral("MiB")),
          integer(QStringLiteral("threads"), QStringLiteral("Engine Threads (0 uses 1 thread; KomoringHeights 1.1.0 gives unreliable answers with more)."),
                  0, TsumeGeneratorLimits::kMaxEngineThreads)
              .withDefault(0),
          string(QStringLiteral("seed_sfen"),
                 QStringLiteral("Optional starting SFEN (a 0-ply mate ending or an attacker-to-move position)."))
              .length(1, 512).value(QStringLiteral("sfen")),
          path(QStringLiteral("seed_file"),
               QStringLiteral("Optional seed file containing one SFEN (or '<SFEN> moves <PV>') per line (absolute path).")),
          path(QStringLiteral("donor_file"),
               QStringLiteral("Optional De Bruijn exon donor file containing '<SFEN> moves <PV>' lines for chimera splicing (absolute path).")),
          path(QStringLiteral("exclude_file"),
               QStringLiteral("Optional file of already-accepted '<SFEN> moves <PV>' lines to skip duplicates and similar lines (absolute path).")),
          path(QStringLiteral("checkpoint_path"),
               QStringLiteral("Checkpoint JSON file for periodic saving and resume (absolute path)."))
              .alias(QStringLiteral("checkpoint")),
          boolean(QStringLiteral("resume"),
                  QStringLiteral("Resume search and verification from an existing checkpoint_path.")),
          integer(QStringLiteral("checkpoint_interval_seconds"),
                  QStringLiteral("Interval between automatic checkpoint saves in seconds."),
                  TsumeGeneratorLimits::kMinCheckpointIntervalSec, TsumeGeneratorLimits::kMaxCheckpointIntervalSec)
              .withDefault(30).value(QStringLiteral("seconds")),
          path(QStringLiteral("output_path"),
               QStringLiteral("Append certified positions as '<SFEN> moves <PV>' to this file (absolute path)."))
              .alias(QStringLiteral("output")),
          integer(QStringLiteral("rng_seed"), QStringLiteral("Random seed (0 uses a time-based seed)."), 0, 2147483647)
              .withDefault(0),
          boolean(QStringLiteral("add_remaining_to_defender_hand"),
                  QStringLiteral("Give the pieces not on the board to the defender's hand."), true)
              .aliasFlag(QStringLiteral("no-remaining-to-hand"), false),
          boolean(QStringLiteral("allow_final_move_alternatives"),
                  QStringLiteral("Allow alternatives on the final mating move (default false for strict uniqueness)."), false),
          boolean(QStringLiteral("require_no_surplus"),
                  QStringLiteral("Require zero attacker hand pieces at every main-line mate ending."), true),
          boolean(QStringLiteral("strict_min_length"),
                  QStringLiteral("Use go mate infinite and accept only naturally finished MinLength proofs during certification."), true),
          boolean(QStringLiteral("exclude_similar"),
                  QStringLiteral("Exclude positions whose solution line is similar to an already accepted or excluded problem."), true),
          boolean(QStringLiteral("prefer_zero_loss"),
                  QStringLiteral("Prioritize zero-loss retrograde growth (non-increasing attack piece count) and high piece-efficiency scoring."), false),
          boolean(QStringLiteral("cv_metadynamics"),
                  QStringLiteral("Enable Well-Tempered collective-variable metadynamics bias for beam parent diversification."), true),
          boolean(QStringLiteral("portfolio_economics"),
                  QStringLiteral("Enable Markowitz covariance portfolio, real-options time value, and spatial Pigouvian congestion tax for beam parent selection."), true),
          boolean(QStringLiteral("immune_filter"),
                  QStringLiteral("Enable adaptive immune cook-epitope filtering and worker-to-worker sharing."), true)}},
        {QStringLiteral("splice-tsume"),
         QStringLiteral("Synthesize long tsume candidates or strictly certified problems via De Bruijn exon splicing and DMRG left-sweep (JSON Lines)"),
         {stdinControl(),
          path(QStringLiteral("suffix_file"),
               QStringLiteral("Suffix exon collection file containing '<SFEN> moves <PV>' lines (absolute path)."))
              .require(),
          path(QStringLiteral("donor_file"),
               QStringLiteral("Optional prefix exon donor file containing '<SFEN> moves <PV>' lines (defaults to suffix_file, absolute path).")),
          path(QStringLiteral("exclude_file"),
               QStringLiteral("Optional file of already-accepted '<SFEN> moves <PV>' lines to skip duplicates and similar lines (absolute path).")),
          path(QStringLiteral("output_path"),
               QStringLiteral("Append generated positions to this file (absolute path)."))
              .alias(QStringLiteral("output")),
          integer(QStringLiteral("target_moves"),
                  QStringLiteral("Exact target mate length in plies (0 allows any odd length in [min_target_moves, max_target_moves])."),
                  0, TsumeGeneratorLimits::kMaxTargetMoves)
              .withDefault(0),
          integer(QStringLiteral("min_target_moves"), QStringLiteral("Minimum mate length in plies when target_moves is 0."),
                  TsumeGeneratorLimits::kMinTargetMoves, TsumeGeneratorLimits::kMaxTargetMoves)
              .withDefault(15),
          integer(QStringLiteral("max_target_moves"), QStringLiteral("Maximum mate length in plies when target_moves is 0."),
                  TsumeGeneratorLimits::kMinTargetMoves, TsumeGeneratorLimits::kMaxTargetMoves)
              .withDefault(TsumeGeneratorLimits::kMaxTargetMoves),
          integer(QStringLiteral("min_prefix_plies"), QStringLiteral("Minimum even prefix exon length in plies."), 2, 40)
              .withDefault(2),
          integer(QStringLiteral("max_prefix_plies"), QStringLiteral("Maximum even prefix exon length in plies."), 2, 40)
              .withDefault(20),
          integer(QStringLiteral("max_positions"), QStringLiteral("Stop after emitting this many spliced candidates/problems."),
                  1, TsumeGeneratorLimits::kMaxRetroCliPositions)
              .withDefault(100),
          integer(QStringLiteral("max_attack_pieces"), QStringLiteral("Maximum attacking pieces on board and in hand."),
                  TsumeGeneratorLimits::kMinAttackPieces, TsumeGeneratorLimits::kMaxRetroAttackPieces)
              .withDefault(20).alias(QStringLiteral("max-attack")),
          integer(QStringLiteral("max_defend_pieces"), QStringLiteral("Maximum defending pieces on board other than the king."),
                  0, TsumeGeneratorLimits::kMaxRetroDefendPieces)
              .withDefault(14).alias(QStringLiteral("max-defend")),
          integer(QStringLiteral("max_total_board_pieces"), QStringLiteral("Maximum total pieces on the board including the king."),
                  TsumeGeneratorLimits::kMinTotalBoardPieces, TsumeGeneratorLimits::kMaxTotalBoardPieces)
              .withDefault(30),
          boolean(QStringLiteral("wide_junction"),
                  QStringLiteral("Use wide (king + landing square) junctions in addition to exact 3x3+king k-mer junctions."), false),
          boolean(QStringLiteral("prefer_zero_loss"),
                  QStringLiteral("Prioritize zero-loss / low-piece-increase exons and sparse high-efficiency suffixes."), false),
          boolean(QStringLiteral("mirror_donors"),
                  QStringLiteral("Also index horizontally mirrored copies of donor prefix exons to double spatial junction coverage."), true),
          boolean(QStringLiteral("enable_infix"),
                  QStringLiteral("Enable CFG center-embedding (Infix-Splice) inserting compact introns at internal plies alongside prefix splicing."), true)
              .aliasFlag(QStringLiteral("no-infix"), false),
          boolean(QStringLiteral("enable_fba_multihop"),
                  QStringLiteral("Enable budgeted FBA 2-hop stoichiometric multi-hop splicing for larger ply jumps."), true)
              .aliasFlag(QStringLiteral("no-fba-multihop"), false),
          boolean(QStringLiteral("immune_filter"),
                  QStringLiteral("Enable innate local-confluence and adaptive cook-epitope immune filtering during verification."), true),
          integer(QStringLiteral("iterations"),
                  QStringLiteral("Iterative splicing rounds when verify is true (certified results feed back into suffixes and donor index)."),
                  1, 20)
              .withDefault(1),
          integer(QStringLiteral("max_per_suffix"),
                  QStringLiteral("Maximum accepted candidates per suffix per round to preserve lineage diversity."),
                  1, 64)
              .withDefault(8),
          integer(QStringLiteral("min_efficiency_x10"),
                  QStringLiteral("Minimum piece efficiency * 10 (e.g. 35 = 3.5 plies/attack piece) to filter initial suffixes and donors (0 disables)."),
                  0, 100)
              .withDefault(0),
          boolean(QStringLiteral("verify"),
                  QStringLiteral("Strictly certify each spliced candidate with the built-in proof-number search (shortest mate, unique main line, no surplus, no redundant pieces)."), false),
          integer(QStringLiteral("verify_timeout_ms"),
                  QStringLiteral("Built-in proof-number search timeout per query in milliseconds when verify is true."),
                  100, 60000)
              .withDefault(1500).value(QStringLiteral("ms")),
          boolean(QStringLiteral("allow_final_move_alternatives"),
                  QStringLiteral("Allow alternatives on the final mating move during verification (default false)."), false),
          boolean(QStringLiteral("require_no_surplus"),
                  QStringLiteral("Require zero attacker hand pieces at every main-line mate ending during verification."), true),
          boolean(QStringLiteral("exclude_similar"),
                  QStringLiteral("Exclude verified problems whose solution line is similar to an already accepted or excluded problem."), true),
          boolean(QStringLiteral("add_remaining_to_defender_hand"),
                  QStringLiteral("Give the pieces not on the board to the defender's hand."), true)
              .aliasFlag(QStringLiteral("no-remaining-to-hand"), false),
          integer(QStringLiteral("rng_seed"), QStringLiteral("Random seed (0 uses a time-based seed)."), 0, 2147483647)
              .withDefault(0)}},
        {QStringLiteral("verify-tsume"), QStringLiteral("Check a tsume problem for a unique solution"),
         {engine(), sfen(true),
          integer(QStringLiteral("target_moves"), QStringLiteral("Expected mate length in plies (odd)."),
                  TsumeshogiSettings::GeneratorLimits::kMinTargetMoves, TsumeshogiSettings::GeneratorLimits::kMaxTargetMoves)
              .require(),
          integer(QStringLiteral("timeout_seconds"), QStringLiteral("Total engine time budget in seconds."), 1, 120)
              .withDefault(15).value(QStringLiteral("seconds")).alias(QStringLiteral("timeout-ms"), 0.001),
          allowFinalAlternatives(QStringLiteral("Accept alternatives on the final mating move (otherwise they are a cook)."))}},
        {QStringLiteral("verify-match"),
         QStringLiteral("Verify a ShogiBoardQ match evidence file (.sbqmatch) offline: signatures, legality, clock "
                        "arithmetic and whether the result is mutually signed or determined by the record"),
         {path(QStringLiteral("input_path"), QStringLiteral("Evidence file (absolute path).")).require()}},
    };
    return table;
}

const OperationSpec* CliCommandSpecs::find(const QString& name)
{
    for (const OperationSpec& spec : all())
        if (spec.name == name) return &spec;
    return nullptr;
}

QString CliCommandSpecs::optionName(const QString& paramName)
{
    return QString(paramName).replace(QLatin1Char('_'), QLatin1Char('-'));
}

std::optional<QJsonObject> CliCommandSpecs::parse(const OperationSpec& command, const QStringList& args, QString* error)
{
    QCommandLineParser parser;
    parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
    parser.addOption({paramsJsonOption(), QStringLiteral("All parameters as a JSON object."), QStringLiteral("json")});
    for (const ParamSpec& spec : command.params) {
        const QString option = optionName(spec.name);
        if (spec.type == Type::Boolean) {
            parser.addOption({option, optionHelp(spec)});
            if (hasNegatedOption(spec)) parser.addOption({negatedOption(spec), optionHelp(spec)});
        } else {
            parser.addOption({option, optionHelp(spec), valueNameOf(spec)});
        }
        for (const ParamSpec::Alias& alias : spec.aliases) {
            if (alias.flagValue.isUndefined()) parser.addOption({alias.option, optionHelp(spec), valueNameOf(spec)});
            else parser.addOption({alias.option, optionHelp(spec)});
        }
    }
    if (!parser.parse(QStringList{QStringLiteral("shogiboardq-cli")} + args)) {
        if (error) *error = parser.errorText();
        return std::nullopt;
    }
    if (!parser.positionalArguments().isEmpty()) {
        if (error) *error = QStringLiteral("Unexpected argument: %1").arg(parser.positionalArguments().constFirst());
        return std::nullopt;
    }
    // --params-json の値に、コマンドラインのオプション（旧名・--no-<名前>・本来の名前の順で後が優先）を重ねる
    QJsonObject params;
    if (parser.isSet(paramsJsonOption())) {
        const QJsonDocument document = QJsonDocument::fromJson(parser.value(paramsJsonOption()).toUtf8());
        if (!document.isObject()) {
            if (error) *error = QStringLiteral("--%1 must be a JSON object").arg(paramsJsonOption());
            return std::nullopt;
        }
        params = document.object();
    }
    for (const ParamSpec& spec : command.params) {
        for (const ParamSpec::Alias& alias : spec.aliases) {
            if (!parser.isSet(alias.option)) continue;
            if (!alias.flagValue.isUndefined()) {
                params[spec.name] = alias.flagValue;
                continue;
            }
            const std::optional<QJsonValue> value = optionValue(spec, parser.value(alias.option), alias.scale, alias.option, error);
            if (!value) return std::nullopt;
            params[spec.name] = *value;
        }
        if (hasNegatedOption(spec) && parser.isSet(negatedOption(spec))) params[spec.name] = false;
        const QString option = optionName(spec.name);
        if (!parser.isSet(option)) continue;
        if (spec.type == Type::Boolean) {
            params[spec.name] = true;
            continue;
        }
        const std::optional<QJsonValue> value = optionValue(spec, parser.value(option), 1.0, option, error);
        if (!value) return std::nullopt;
        params[spec.name] = *value;
    }
    QString validationError;
    const std::optional<QJsonObject> validated = ParamSpecs::validate(command, params, &validationError);
    if (!validated && error) {
        *error = validationError;
        // オプションで指定したときは、引数名をオプション名で示す（"max_positions" → --max-positions）
        if (!parser.isSet(paramsJsonOption())) {
            for (const ParamSpec& spec : command.params)
                error->replace(QLatin1Char('"') + spec.name + QLatin1Char('"'), QStringLiteral("--") + optionName(spec.name));
        }
    }
    return validated;
}

QString CliCommandSpecs::usage()
{
    QString text = QStringLiteral(
        "Usage: shogiboardq-cli <command> [options]\n"
        "\n"
        "Commands (output is JSON on stdout; long-running commands emit JSON Lines):\n");
    for (const OperationSpec& command : all()) {
        text += QStringLiteral("  %1%2\n").arg(command.name.leftJustified(16), command.summary);
        if (command.params.isEmpty()) continue;
        QStringList options;
        for (const ParamSpec& spec : command.params) options << optionUsage(spec);
        text += QStringLiteral("    ") + options.join(QLatin1Char(' ')) + QLatin1Char('\n');
    }
    text += QStringLiteral(
        "\n"
        "Every command also accepts --params-json '<object>' with the parameters under their JSON names\n"
        "(options given on the command line take precedence).\n"
        "Long-running commands accept --stdin-control: a line 'stop' on stdin (or EOF) stops them.\n"
        "Engines are referenced by the name registered in ShogiBoardQ; arbitrary paths are not accepted.\n"
        "Run 'shogiboardq-cli describe' for the ranges and defaults of every option as JSON Schema.\n");
    return text;
}
