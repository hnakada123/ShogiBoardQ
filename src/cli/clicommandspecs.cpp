/// @file clicommandspecs.cpp
/// @brief shogiboardq-cli のコマンドごとの引数の表と変換の実装

#include "clicommandspecs.h"
#include "analysissettings.h"
#include "boardsquaresize.h"
#include "fieldspec.h"
#include "kifuformat.h"
#include "tsumeclifields.h"
#include "tsumegeneratorlimits.h"

#include <QCommandLineParser>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <cmath>
#include <cstring>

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
ParamSpec tsumeEngine()
{
    return string(QStringLiteral("engine"),
                  QStringLiteral("Optional USI engine name as listed by list-engines. Omit or pass 'builtin' to use "
                                 "the built-in Shidare mate solver (no external engine required)."))
        .length(1, 256).value(QStringLiteral("name"));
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
                QStringLiteral("Resume search and verification from an existing checkpoint_path.")),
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
         QStringLiteral("Search for a mate with an engine that supports go mate (JSON Lines). Like the GUI, a position "
                        "without moves where only one side has a king is searched with the other side (the attacker) to move"),
         {engine(), sfen(true), moves(), stdinControl(), seconds(QStringLiteral("Search time in seconds."), 10)},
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
         {path(QStringLiteral("input_path"), QStringLiteral("Evidence file (absolute path).")).require()}, {}, {}},
        {QStringLiteral("validate-pieces"),
         QStringLiteral("Validate a custom piece pack directory against ShogiBoardQ piece pack specification (v1)"),
         {path(QStringLiteral("directory"), QStringLiteral("Custom piece pack directory path.")).require()}, {}, {}},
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
