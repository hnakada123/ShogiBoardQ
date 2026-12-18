/// @file clicommandspecs_parse.cpp
/// @brief shogiboardq-cli のコマンドライン引数パース・usage() 整形の実装

#include "clicommandspecs.h"

#include "boundedfile.h"
#include "inputpath.h"

#include <QCommandLineParser>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <cmath>

using Type = ParamSpec::Type;

namespace {

/// 全パラメータを JSON で渡すオプション（引数名は JSON の名前。コマンドラインのオプションが優先する）
QString paramsJsonOption()
{
    return QStringLiteral("params-json");
}

/// 全パラメータの JSON オブジェクトをファイルから読み込むオプション（大きな棋譜テキストの argv 制限回避用）
QString paramsFileOption()
{
    return QStringLiteral("params-file");
}

std::optional<QJsonObject> loadParamsFromParser(const QCommandLineParser& parser, QString* error)
{
    const bool hasJson = parser.isSet(paramsJsonOption());
    const bool hasFile = parser.isSet(paramsFileOption());
    if (hasJson && hasFile) {
        if (error) *error = QStringLiteral("Cannot specify both --%1 and --%2").arg(paramsJsonOption(), paramsFileOption());
        return std::nullopt;
    }
    if (hasJson) {
        const QJsonDocument document = QJsonDocument::fromJson(parser.value(paramsJsonOption()).toUtf8());
        if (!document.isObject()) {
            if (error) *error = QStringLiteral("--%1 must be a JSON object").arg(paramsJsonOption());
            return std::nullopt;
        }
        return document.object();
    }
    if (hasFile) {
        constexpr qint64 kMaxParamsFileBytes = 4LL * 1024 * 1024;
        const QString filePath = parser.value(paramsFileOption());
        if (const auto problem = InputPath::check(filePath)) {
            if (error) *error = problem->message;
            return std::nullopt;
        }
        QByteArray raw;
        const auto readRes = BoundedFile::read(filePath, kMaxParamsFileBytes, raw);
        if (readRes != BoundedFile::Result::Ok) {
            if (error) *error = QStringLiteral("Failed to read --%1").arg(paramsFileOption());
            return std::nullopt;
        }
        const QJsonDocument document = QJsonDocument::fromJson(raw);
        if (!document.isObject()) {
            if (error) *error = QStringLiteral("--%1 must contain a JSON object").arg(paramsFileOption());
            return std::nullopt;
        }
        return document.object();
    }
    return QJsonObject{};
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
    if (spec.type == Type::Integer && spec.minimum && spec.maximum) {
        notes << QStringLiteral("%1-%2").arg(*spec.minimum).arg(*spec.maximum);
    }
    if (spec.type != Type::Boolean && !spec.defaultValue.isUndefined()) {
        notes << QStringLiteral("default %1").arg(spec.defaultValue.toVariant().toString());
    }
    if (spec.required) notes << QStringLiteral("required");
    if (!notes.isEmpty()) text += QStringLiteral(" (") + notes.join(QStringLiteral(", ")) + QLatin1Char(')');
    return text;
}

void registerParserOptions(QCommandLineParser& parser, const OperationSpec& command)
{
    parser.addOption({paramsJsonOption(), QStringLiteral("All parameters as a JSON object."), QStringLiteral("json")});
    parser.addOption({paramsFileOption(), QStringLiteral("Path to a UTF-8 JSON object file with all parameters."),
                      QStringLiteral("path")});
    for (const ParamSpec& spec : command.params) {
        const QString option = CliCommandSpecs::optionName(spec.name);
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
}

bool applyParsedOptions(const QCommandLineParser& parser, const OperationSpec& command, QJsonObject& params,
                        QString* error)
{
    // --params-json / --params-file の値に、コマンドラインのオプション（旧名・--no-<名前>・本来の名前の順で後が優先）を重ねる
    for (const ParamSpec& spec : command.params) {
        for (const ParamSpec::Alias& alias : spec.aliases) {
            if (!parser.isSet(alias.option)) continue;
            if (!alias.flagValue.isUndefined()) {
                params[spec.name] = alias.flagValue;
                continue;
            }
            const std::optional<QJsonValue> value = optionValue(spec, parser.value(alias.option), alias.scale, alias.option, error);
            if (!value) return false;
            params[spec.name] = *value;
        }
        if (hasNegatedOption(spec) && parser.isSet(negatedOption(spec))) params[spec.name] = false;
        const QString option = CliCommandSpecs::optionName(spec.name);
        if (!parser.isSet(option)) continue;
        if (spec.type == Type::Boolean) {
            params[spec.name] = true;
            continue;
        }
        const std::optional<QJsonValue> value = optionValue(spec, parser.value(option), 1.0, option, error);
        if (!value) return false;
        params[spec.name] = *value;
    }
    return true;
}

} // namespace

QString CliCommandSpecs::optionName(const QString& paramName)
{
    return QString(paramName).replace(QLatin1Char('_'), QLatin1Char('-'));
}

std::optional<QJsonObject> CliCommandSpecs::parse(const OperationSpec& command, const QStringList& args, QString* error)
{
    QCommandLineParser parser;
    parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
    registerParserOptions(parser, command);
    if (!parser.parse(QStringList{QStringLiteral("shogiboardq-cli")} + args)) {
        if (error) *error = parser.errorText();
        return std::nullopt;
    }
    if (!parser.positionalArguments().isEmpty()) {
        if (error) *error = QStringLiteral("Unexpected argument: %1").arg(parser.positionalArguments().constFirst());
        return std::nullopt;
    }
    const std::optional<QJsonObject> baseParams = loadParamsFromParser(parser, error);
    if (!baseParams) return std::nullopt;
    QJsonObject params = *baseParams;
    if (!applyParsedOptions(parser, command, params, error)) return std::nullopt;

    QString validationError;
    const std::optional<QJsonObject> validated = ParamSpecs::validate(command, params, &validationError);
    if (!validated && error) {
        *error = validationError;
        // オプションで指定したときは、引数名をオプション名で示す（"max_positions" → --max-positions）
        if (!parser.isSet(paramsJsonOption()) && !parser.isSet(paramsFileOption())) {
            for (const ParamSpec& spec : command.params) {
                error->replace(QLatin1Char('"') + spec.name + QLatin1Char('"'), QStringLiteral("--") + optionName(spec.name));
            }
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
