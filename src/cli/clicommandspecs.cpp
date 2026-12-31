/// @file clicommandspecs.cpp
/// @brief shogiboardq-cli のコマンドごとの引数の表と変換の実装

#include "clicommandspecs.h"
#include "analysissettings.h"
#include "boardsquaresize.h"
#include "fieldspec.h"
#include "kifuformat.h"
#include "matchverificationservice.h"
#include "tsumeclifields.h"
#include "tsumegeneratorlimits.h"

#include <QJsonArray>

#include <cstring>

using namespace ParamSpecs;

namespace {

QJsonObject verifyMatchOutputSchema()
{
    return outObject(
        {{QStringLiteral("valid"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("category"), outEnum(MatchVerificationService::categories())},
         {QStringLiteral("game_id"), outField(QStringLiteral("string"))},
         {QStringLiteral("network_id"), outField(QStringLiteral("string"))},
         {QStringLiteral("network"), outField(QStringLiteral("string"))},
         {QStringLiteral("black_player_id"), outField(QStringLiteral("string"))},
         {QStringLiteral("white_player_id"), outField(QStringLiteral("string"))},
         {QStringLiteral("black_player_kind"), outEnum({QStringLiteral("human"), QStringLiteral("engine")})},
         {QStringLiteral("white_player_kind"), outEnum({QStringLiteral("human"), QStringLiteral("engine")})},
         {QStringLiteral("main_time_ms"), outField(QStringLiteral("integer"))},
         {QStringLiteral("byoyomi_ms"), outField(QStringLiteral("integer"))},
         {QStringLiteral("states"), outField(QStringLiteral("integer"))},
         {QStringLiteral("last_confirmed_ply"), outField(QStringLiteral("integer"))},
         {QStringLiteral("checks"), outField(QStringLiteral("object"))},
         {QStringLiteral("record_result"), outField(QStringLiteral("object"))},
         {QStringLiteral("result"), outField(QStringLiteral("object"))},
         {QStringLiteral("problem"), outField(QStringLiteral("string"))},
         {QStringLiteral("not_verifiable"), outArray(QStringLiteral("string"))}},
        {QStringLiteral("valid"), QStringLiteral("category")});
}

QJsonObject validatePiecesOutputSchema()
{
    return outObject(
        {{QStringLiteral("valid"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("directory"), outField(QStringLiteral("string"))},
         {QStringLiteral("name"), outField(QStringLiteral("string"))},
         {QStringLiteral("author"), outField(QStringLiteral("string"))},
         {QStringLiteral("license"), outField(QStringLiteral("string"))},
         {QStringLiteral("description"), outField(QStringLiteral("string"))},
         {QStringLiteral("has_generator_recipe"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("file_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("total_bytes"), outField(QStringLiteral("integer"))},
         {QStringLiteral("auto_rotated_gote"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("gyoku_falls_back_to_ou"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("errors"), outArray(QStringLiteral("object"))},
         {QStringLiteral("warnings"), outArray(QStringLiteral("object"))}},
        {QStringLiteral("valid"), QStringLiteral("directory"), QStringLiteral("errors"), QStringLiteral("warnings")});
}

QJsonObject validateCoursesOutputSchema()
{
    return outObject(
        {{QStringLiteral("valid"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("directory"), outField(QStringLiteral("string"))},
         {QStringLiteral("course_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("valid_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("invalid_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("courses"), outArray(QStringLiteral("object"))},
         {QStringLiteral("errors"), outArray(QStringLiteral("object"))}},
        {QStringLiteral("valid"), QStringLiteral("directory"), QStringLiteral("course_count"),
         QStringLiteral("valid_count"), QStringLiteral("invalid_count"), QStringLiteral("courses"),
         QStringLiteral("errors")});
}

ParamSpec engine()
{
    return string(QStringLiteral("engine"),
                  QStringLiteral("Name of a USI engine registered in ShogiBoardQ, exactly as listed by list-engines."))
        .length(1, 256).require().value(QStringLiteral("name"));
}
ParamSpec tsumeEngine()
{
    return string(QStringLiteral("engine"),
                  QStringLiteral("Optional USI engine name as listed by list-engines. Omit or pass 'builtin' to use "
                                 "the built-in Shidare mate solver (no external engine required)."))
        .length(1, 256).value(QStringLiteral("name"));
}
ParamSpec coachingEngine()
{
    return string(QStringLiteral("engine"),
                  QStringLiteral("Optional USI engine name as listed by list-engines. Omit or pass 'builtin' to use "
                                 "the built-in Shidare engine."))
        .length(1, 256).value(QStringLiteral("name"));
}
ParamSpec coachingThinkMs()
{
    // JosekiDeviationAnalyzer::kDefaultThinkMs と同値（clicommandspecs.cpp は sbq_analysis 非依存を保つ）
    constexpr qint64 kDefaultCoachingThinkMs = 450;
    return integer(QStringLiteral("think_ms"),
                   QStringLiteral("Thinking time per position in milliseconds."),
                   100, 5000)
        .withDefault(kDefaultCoachingThinkMs)
        .value(QStringLiteral("ms"));
}
ParamSpec requiredMove(const QString& name, const QString& description)
{
    return string(name, description).require().value(QStringLiteral("move")).matching(usiMovePattern());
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
/// 最終手の別の詰め方を許すか（旧名 --no-final-alternatives は false）
ParamSpec allowFinalAlternatives(const QString& description)
{
    return boolean(QStringLiteral("allow_final_move_alternatives"), description, true)
        .aliasFlag(QStringLiteral("no-final-alternatives"), false);
}

OperationSpec makeGenerateTsumeSpec()
{
    QList<ParamSpec> params{tsumeEngine(), stdinControl()};
    FieldSpecs::appendParamSpecs(TsumeCliFields::generateFields(), params);
    return {QStringLiteral("generate-tsume"), QStringLiteral("Generate tsume problems (JSON Lines)"), params, {}, {}};
}

OperationSpec makeGrowTsumeSpec()
{
    QList<ParamSpec> params{tsumeEngine(), stdinControl()};
    FieldSpecs::appendParamSpecs(TsumeCliFields::growFields(), params);
    params.append({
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
                QStringLiteral("Resume search and verification from an existing checkpoint_path. The search continues from the "
                               "checkpoint; seed lines with moves are only used again as exon donors.")),
        path(QStringLiteral("output_path"),
             QStringLiteral("Append certified positions as '<SFEN> moves <PV>' to this file (absolute path)."))
            .alias(QStringLiteral("output")),
    });
    return {QStringLiteral("grow-tsume"),
            QStringLiteral("Grow long tsume problems from mate positions via retrograde search, mutation and strict verification (JSON Lines)"),
            params, {}, {}};
}

OperationSpec makeSpliceTsumeSpec()
{
    QList<ParamSpec> params{
        stdinControl(),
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
    };
    FieldSpecs::appendParamSpecs(TsumeCliFields::spliceFields(), params);
    return {QStringLiteral("splice-tsume"),
            QStringLiteral("Synthesize long tsume candidates or strictly certified problems via De Bruijn exon splicing and DMRG left-sweep (JSON Lines)"),
            params, {}, {}};
}

QJsonObject convertKifuOutputSchema()
{
    return outObject(
        {{QStringLiteral("input_format"), outField(QStringLiteral("string"))},
         {QStringLiteral("output_format"), outField(QStringLiteral("string"))},
         {QStringLiteral("initial_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("is_hirate"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("ply_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("usi_moves"), outArray(QStringLiteral("string"))},
         {QStringLiteral("sfens"), outArray(QStringLiteral("string"))},
         {QStringLiteral("moves"), outArray(QStringLiteral("object"))},
         {QStringLiteral("opening_comment"), outField(QStringLiteral("string"))},
         {QStringLiteral("opening_bookmark"), outField(QStringLiteral("string"))},
         {QStringLiteral("game_info"), outArray(QStringLiteral("object"))},
         {QStringLiteral("has_branches"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("variations_dropped"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("lost"), outArray(QStringLiteral("string"))},
         {QStringLiteral("warnings"), outArray(QStringLiteral("string"))},
         {QStringLiteral("line_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("text"), outField(QStringLiteral("string"))},
         {QStringLiteral("output_path"), outField(QStringLiteral("string"))}},
        {QStringLiteral("input_format"), QStringLiteral("output_format"), QStringLiteral("initial_sfen"),
         QStringLiteral("ply_count"), QStringLiteral("usi_moves")});
}

QJsonObject validateSfenOutputSchema()
{
    return outObject(
        {{QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("valid"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("errors"), outArray(QStringLiteral("string"))},
         {QStringLiteral("normalized_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("move_number"), outField(QStringLiteral("integer"))},
         {QStringLiteral("kings"), outField(QStringLiteral("object"))},
         {QStringLiteral("in_check"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("opponent_in_check"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("legal_move_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("hands"), outField(QStringLiteral("object"))}},
        {QStringLiteral("sfen"), QStringLiteral("valid"), QStringLiteral("errors")});
}

QJsonObject verifyTsumeOutputSchema()
{
    return outObject(
        {{QStringLiteral("status"),
          outEnum({QStringLiteral("unique"), QStringLiteral("multiple"), QStringLiteral("nomate"),
                   QStringLiteral("wrong_length"), QStringLiteral("surplus"), QStringLiteral("unknown"),
                   QStringLiteral("invalid")})},
         {QStringLiteral("pv"), outArray(QStringLiteral("string"))},
         {QStringLiteral("queries"), outField(QStringLiteral("integer"))},
         {QStringLiteral("elapsed_ms"), outField(QStringLiteral("number"))},
         {QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("target_moves"), outField(QStringLiteral("integer"))}},
        {QStringLiteral("status"), QStringLiteral("pv"), QStringLiteral("sfen"), QStringLiteral("target_moves")});
}

/// 棋譜の形式の名前（保存できる形式。形式の表 KifuFormats から作る）
QStringList kifuFormats()
{
    return KifuFormats::savableNames();
}

QList<OperationSpec> buildBasicSpecs()
{
    return {
        {QStringLiteral("version"), QStringLiteral("Print the application version"), {}, {}, {}},
        {QStringLiteral("describe"), QStringLiteral("Print the parameters of every command and automation method as JSON Schema"), {}, {}, {}},
        {QStringLiteral("environment"),
         QStringLiteral("Print the version, automation socket, endpoint file, settings file, message limit, error kinds "
                        "and readable/writable file suffixes as JSON"), {}, {}, {}},
        {QStringLiteral("list-engines"), QStringLiteral("List USI engines registered in ShogiBoardQ"), {},
         outObject({{QStringLiteral("engines"), outArray(QStringLiteral("object"))}}, {QStringLiteral("engines")}),
         OperationMeta{true, std::nullopt, std::nullopt}},
        {QStringLiteral("validate-sfen"), QStringLiteral("Validate a SFEN and report turn/hands/check/legal moves"),
         {sfen(true)}, validateSfenOutputSchema(), OperationMeta{true, std::nullopt, std::nullopt}},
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
          overwrite()},
         convertKifuOutputSchema(), {}},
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
          overwrite()},
         outObject({{QStringLiteral("output_path"), outField(QStringLiteral("string"))},
                    {QStringLiteral("width"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("height"), outField(QStringLiteral("integer"))}},
                   {QStringLiteral("output_path"), QStringLiteral("width"), QStringLiteral("height")}),
         {}},
    };
}

QList<OperationSpec> buildEngineAndTsumeSpecs()
{
    return {
        {QStringLiteral("analyze"), QStringLiteral("Analyse a position with a registered engine (JSON Lines)"),
         {engine(), sfen(false), moves(), stdinControl(), seconds(QStringLiteral("Thinking time in seconds."), 10),
          integer(QStringLiteral("multipv"), QStringLiteral("Number of candidate lines."),
                  1, ConsiderationSettings::kMaxMultiPV).withDefault(1)},
         {}, {}},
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
          integer(QStringLiteral("multipv"), QStringLiteral("Number of candidate lines."),
                  1, ConsiderationSettings::kMaxMultiPV).withDefault(1),
          stdinControl()},
         {}, {}},
        {QStringLiteral("mate"),
         QStringLiteral("Search for a mate with the built-in Shidare solver (default / 'builtin') or a registered USI "
                        "engine that supports go mate (JSON Lines). Like the GUI, a position without moves where only "
                        "one side has a king is searched with the other side (the attacker) to move"),
         {tsumeEngine(), sfen(true), moves(), stdinControl(), seconds(QStringLiteral("Search time in seconds."), 10)},
         {}, {}},
        makeGenerateTsumeSpec(),
        makeGrowTsumeSpec(),
        makeSpliceTsumeSpec(),
        {QStringLiteral("verify-tsume"), QStringLiteral("Check a tsume problem for a unique solution"),
         {tsumeEngine(), sfen(true),
          integer(QStringLiteral("target_moves"), QStringLiteral("Expected mate length in plies (odd)."),
                  TsumeGeneratorLimits::kMinTargetMoves, TsumeGeneratorLimits::kMaxTargetMoves)
              .require(),
          integer(QStringLiteral("timeout_seconds"), QStringLiteral("Total engine time budget in seconds."),
                  TsumeGeneratorLimits::kMinVerifyTimeoutSec, TsumeGeneratorLimits::kMaxVerifyTimeoutSec)
              .withDefault(TsumeGeneratorLimits::kDefaultVerifyTimeoutSec)
              .value(QStringLiteral("seconds")).alias(QStringLiteral("timeout-ms"), 0.001),
          allowFinalAlternatives(QStringLiteral("Accept alternatives on the final mating move (otherwise they are a cook).")),
          boolean(QStringLiteral("require_no_surplus"),
                  QStringLiteral("Reject positions where the attacker has unused pieces in hand at mate."), false)},
         verifyTsumeOutputSchema(), OperationMeta{true, std::nullopt, std::nullopt}},
        {QStringLiteral("verify-match"),
         QStringLiteral("Verify a ShogiBoardQ match evidence file (.sbqmatch) offline: signatures, legality, clock "
                        "arithmetic and whether the result is mutually signed or determined by the record"),
         {path(QStringLiteral("input_path"), QStringLiteral("Evidence file (absolute path).")).require()},
         verifyMatchOutputSchema(), OperationMeta{true, std::nullopt, std::nullopt}},
        {QStringLiteral("validate-pieces"),
         QStringLiteral("Validate a custom piece pack directory against ShogiBoardQ piece pack specification (v1)"),
         {path(QStringLiteral("directory"), QStringLiteral("Custom piece pack directory path.")).require()},
         validatePiecesOutputSchema(), OperationMeta{true, std::nullopt, std::nullopt}},
        {QStringLiteral("validate-courses"),
         QStringLiteral("Validate a joseki course pack directory (or a parent directory of courses) against ShogiBoardQ "
                        "joseki course pack specification (v1)"),
         {path(QStringLiteral("directory"), QStringLiteral("Joseki course directory or parent courses directory path."))
              .require(),
          boolean(QStringLiteral("require_all_languages"),
                  QStringLiteral("Require all four bundled languages (ja, en, zh-CN, zh-TW) and folder/id match."),
                  false)},
         validateCoursesOutputSchema(), OperationMeta{true, std::nullopt, std::nullopt}},
    };
}

QJsonObject moveEffectsOutputSchema()
{
    return outObject(
        {{QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("after_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("effects"), outField(QStringLiteral("object"))}},
        {QStringLiteral("sfen"), QStringLiteral("after_sfen"), QStringLiteral("turn"), QStringLiteral("effects")});
}

QJsonObject inspectPositionOutputSchema()
{
    return outObject(
        {{QStringLiteral("start_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("move_number"), outField(QStringLiteral("integer"))},
         {QStringLiteral("in_check"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("hands"), outField(QStringLiteral("object"))},
         {QStringLiteral("pieces"), outArray(QStringLiteral("object"))},
         {QStringLiteral("board_rows"), outArray(QStringLiteral("string"))},
         {QStringLiteral("legal_move_count"), outField(QStringLiteral("integer"))},
         {QStringLiteral("legal_moves"), outArray(QStringLiteral("string"))},
         {QStringLiteral("applied_moves"), outArray(QStringLiteral("object"))}},
        {QStringLiteral("start_sfen"), QStringLiteral("sfen"), QStringLiteral("turn"), QStringLiteral("move_number"),
         QStringLiteral("in_check"), QStringLiteral("hands"), QStringLiteral("pieces"), QStringLiteral("board_rows"),
         QStringLiteral("legal_move_count"), QStringLiteral("applied_moves")});
}

QJsonObject explainMoveOutputSchema()
{
    return outObject(
        {{QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("after_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("move"), outField(QStringLiteral("string"))},
         {QStringLiteral("moves"), outArray(QStringLiteral("string"))},
         {QStringLiteral("sfens"), outArray(QStringLiteral("string"))},
         {QStringLiteral("effects"), outField(QStringLiteral("object"))},
         {QStringLiteral("focus"), outArray(QStringLiteral("string"))},
         {QStringLiteral("captures"), outField(QStringLiteral("object"))},
         {QStringLiteral("title"), outField(QStringLiteral("string"))},
         {QStringLiteral("reasons"), outArray(QStringLiteral("string"))},
         {QStringLiteral("reply"), outField(QStringLiteral("string"))},
         {QStringLiteral("line"), outField(QStringLiteral("string"))},
         {QStringLiteral("engine"), outField(QStringLiteral("string"))},
         {QStringLiteral("score_after"), outField(QStringLiteral("object"))}},
        {QStringLiteral("sfen"), QStringLiteral("turn"), QStringLiteral("move"), QStringLiteral("moves"),
         QStringLiteral("sfens"), QStringLiteral("effects"), QStringLiteral("focus"), QStringLiteral("title"),
         QStringLiteral("reasons"), QStringLiteral("line")});
}

QJsonObject compareMovesOutputSchema()
{
    return outObject(
        {{QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("engine"), outField(QStringLiteral("string"))},
         {QStringLiteral("trial_move"), outField(QStringLiteral("string"))},
         {QStringLiteral("best_move"), outField(QStringLiteral("string"))},
         {QStringLiteral("matches_candidate"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("score_before"), outField(QStringLiteral("object"))},
         {QStringLiteral("score_after"), outField(QStringLiteral("object"))},
         {QStringLiteral("score_diff_cp"), outField(QStringLiteral("integer"))},
         {QStringLiteral("candidate"), outField(QStringLiteral("object"))},
         {QStringLiteral("trial"), outField(QStringLiteral("object"))},
         {QStringLiteral("defense_comparison"), outField(QStringLiteral("string"))}},
        {QStringLiteral("sfen"), QStringLiteral("turn"), QStringLiteral("engine"), QStringLiteral("trial_move"),
         QStringLiteral("best_move"), QStringLiteral("matches_candidate"), QStringLiteral("candidate")});
}

QJsonObject coachingHintOutputSchema()
{
    return outObject(
        {{QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("level"), outField(QStringLiteral("integer"))},
         {QStringLiteral("engine"), outField(QStringLiteral("string"))},
         {QStringLiteral("focus"), outArray(QStringLiteral("string"))},
         {QStringLiteral("hint"), outField(QStringLiteral("string"))},
         {QStringLiteral("themes"), outField(QStringLiteral("object"))},
         {QStringLiteral("piece_hint"), outField(QStringLiteral("string"))},
         {QStringLiteral("is_drop"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("piece"), outField(QStringLiteral("string"))},
         {QStringLiteral("from_square"), outField(QStringLiteral("string"))},
         {QStringLiteral("to_square"), outField(QStringLiteral("string"))},
         {QStringLiteral("move"), outField(QStringLiteral("string"))}},
        {QStringLiteral("sfen"), QStringLiteral("turn"), QStringLiteral("level"), QStringLiteral("engine"),
         QStringLiteral("focus"), QStringLiteral("hint"), QStringLiteral("themes")});
}

QList<OperationSpec> buildCoachingSpecs()
{
    constexpr OperationMeta kReadOnly{true, std::nullopt, std::nullopt};
    return {
        {QStringLiteral("move-effects"),
         QStringLiteral("Compute verified tactical and control effects of a legal USI move without running an engine"),
         {sfen(false), moves(),
          requiredMove(QStringLiteral("move"), QStringLiteral("USI move to inspect (e.g. '2b3c', 'P*5e')."))},
         moveEffectsOutputSchema(), kReadOnly},
        {QStringLiteral("inspect-position"),
         QStringLiteral("Validate and play optional USI moves from a SFEN, returning board pieces, hands, board diagram, and legal moves"),
         {sfen(false), moves(),
          boolean(QStringLiteral("include_legal_moves"),
                  QStringLiteral("Include the sorted list of legal USI moves in the resulting position."), true)},
         inspectPositionOutputSchema(), kReadOnly},
        {QStringLiteral("explain-move"),
         QStringLiteral("Explain a legal USI move with verified board effects, focus squares, captures, and an optional PV or engine reply"),
         {sfen(false), moves(),
          requiredMove(QStringLiteral("move"), QStringLiteral("USI move to explain (e.g. '2b3c', 'P*5e').")),
          stringArray(QStringLiteral("pv"),
                      QStringLiteral("Optional follow-up USI moves after 'move' (verified up to the first illegal move)."))
              .atMost(32).withDefault(QJsonArray()).value(QStringLiteral("moves")).matching(usiMovePattern()),
          boolean(QStringLiteral("include_engine_reply"),
                  QStringLiteral("When 'pv' is empty, ask Shidare (or 'engine') for a short opponent reply line."), false),
          coachingEngine(), coachingThinkMs()},
         explainMoveOutputSchema(), kReadOnly},
        {QStringLiteral("compare-moves"),
         QStringLiteral("Compare a trial USI move against a short engine candidate move with evaluations, refutation line, and defense differences"),
         {sfen(false), moves(),
          requiredMove(QStringLiteral("trial_move"), QStringLiteral("Player's trial USI move to compare against the engine candidate.")),
          coachingEngine(), coachingThinkMs()},
         compareMovesOutputSchema(), kReadOnly},
        {QStringLiteral("coaching-hint"),
         QStringLiteral("Return a progressive coaching hint (level 1: focus, level 2: piece, level 3: destination) without leaking unrevealed details"),
         {sfen(false), moves(),
          integer(QStringLiteral("level"),
                  QStringLiteral("Hint level: 1 = focus and themes only, 2 = adds moving piece/origin, 3 = adds destination and move."),
                  1, 3)
              .withDefault(1),
          coachingEngine(), coachingThinkMs()},
         coachingHintOutputSchema(), kReadOnly},
    };
}

constexpr std::array<CliCommandMeta, CliCommandSpecs::kCommandCount> kCommandMeta = {{
    {CliCommandId::Version, "version", CliOutputMode::Json, false},
    {CliCommandId::Describe, "describe", CliOutputMode::Json, false},
    {CliCommandId::Environment, "environment", CliOutputMode::Json, false},
    {CliCommandId::ListEngines, "list-engines", CliOutputMode::Json, false},
    {CliCommandId::ValidateSfen, "validate-sfen", CliOutputMode::Json, false},
    {CliCommandId::ConvertKifu, "convert-kifu", CliOutputMode::Json, false},
    {CliCommandId::RenderBoard, "render-board", CliOutputMode::Json, true},
    {CliCommandId::Analyze, "analyze", CliOutputMode::Events, false},
    {CliCommandId::AnalyzeKifu, "analyze-kifu", CliOutputMode::Events, false},
    {CliCommandId::Mate, "mate", CliOutputMode::Events, false},
    {CliCommandId::GenerateTsume, "generate-tsume", CliOutputMode::Events, false},
    {CliCommandId::GrowTsume, "grow-tsume", CliOutputMode::Events, false},
    {CliCommandId::SpliceTsume, "splice-tsume", CliOutputMode::Events, false},
    {CliCommandId::VerifyTsume, "verify-tsume", CliOutputMode::Json, false},
    {CliCommandId::VerifyMatch, "verify-match", CliOutputMode::Json, false},
    {CliCommandId::ValidatePieces, "validate-pieces", CliOutputMode::Json, true},
    {CliCommandId::ValidateCourses, "validate-courses", CliOutputMode::Json, false},
    {CliCommandId::MoveEffects, "move-effects", CliOutputMode::Json, false},
    {CliCommandId::InspectPosition, "inspect-position", CliOutputMode::Json, false},
    {CliCommandId::ExplainMove, "explain-move", CliOutputMode::Json, false},
    {CliCommandId::CompareMoves, "compare-moves", CliOutputMode::Json, false},
    {CliCommandId::CoachingHint, "coaching-hint", CliOutputMode::Json, false},
}};

constexpr bool commandMetaOrderIsValid()
{
    for (std::size_t i = 0; i < kCommandMeta.size(); ++i) {
        if (static_cast<std::size_t>(kCommandMeta[i].id) != i) return false;
    }
    return true;
}
static_assert(commandMetaOrderIsValid(), "kCommandMeta must match CliCommandId order");
} // namespace

const std::array<CliCommandMeta, CliCommandSpecs::kCommandCount>& CliCommandSpecs::meta()
{
    return kCommandMeta;
}

const CliCommandMeta* CliCommandSpecs::findMeta(const char* name)
{
    if (!name) return nullptr;
    for (const CliCommandMeta& entry : kCommandMeta) {
        if (std::strcmp(entry.name, name) == 0) return &entry;
    }
    return nullptr;
}

const CliCommandMeta* CliCommandSpecs::findMeta(const QString& name)
{
    for (const CliCommandMeta& entry : kCommandMeta) {
        if (name == QLatin1String(entry.name)) return &entry;
    }
    return nullptr;
}

const QList<OperationSpec>& CliCommandSpecs::all()
{
    static const QList<OperationSpec> table = []() {
        QList<OperationSpec> list = buildBasicSpecs();
        list.append(buildEngineAndTsumeSpecs());
        list.append(buildCoachingSpecs());
        Q_ASSERT(static_cast<std::size_t>(list.size()) == kCommandMeta.size());
        for (std::size_t i = 0; i < kCommandMeta.size(); ++i) {
            Q_ASSERT(list.at(static_cast<qsizetype>(i)).name == QLatin1String(kCommandMeta[i].name));
        }
        return list;
    }();
    return table;
}

const OperationSpec* CliCommandSpecs::find(const QString& name)
{
    for (const OperationSpec& spec : all())
        if (spec.name == name) return &spec;
    return nullptr;
}
