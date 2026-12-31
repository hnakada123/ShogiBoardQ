/// @file cliargs.cpp
/// @brief shogiboardq-cli のコマンド共通の引数解釈の実装

#include "cliargs.h"

#include "clioutput.h"
#include "enginecatalog.h"
#include "enginemovevalidator.h"
#include "inputpath.h"
#include "sfenvalidator.h"

#include <QFileInfo>
#include <QJsonArray>

std::optional<UsiPosition> CliArgs::resolvePosition(const QJsonObject& params, QString* error)
{
    const QString sfenArg = params.value(QStringLiteral("sfen")).toString().trimmed();
    const SfenValidation validation = SfenValidator::validate(sfenArg.isEmpty() ? QStringLiteral("startpos") : sfenArg);
    if (!validation.valid || !validation.position) {
        if (error) *error = QStringLiteral("Invalid SFEN: %1").arg(validation.errors.join(QStringLiteral("; ")));
        return std::nullopt;
    }

    // 合法手だけを1手ずつ指す（盤の局面は1回だけ進める）
    UsiPosition usi(*validation.position);
    const QJsonArray moveArray = params.value(QStringLiteral("moves")).toArray();
    for (const QJsonValue& value : moveArray) {
        const QString text = value.toString();
        const std::optional<UsiMove> move = UsiMove::parse(text);
        std::optional<UsiPosition> next;
        if (move && EngineMoveValidator::isLegal(EngineMoveValidator::load(usi.position()), *move))
            next = usi.withMove(*move);
        if (!next) {
            if (error) *error = QStringLiteral("Illegal or malformed USI move: %1").arg(text);
            return std::nullopt;
        }
        usi = *next;
    }
    return usi;
}

std::optional<EngineEntry> CliArgs::resolveEngine(const QJsonObject& params, QString* error)
{
    const QString name = params.value(QStringLiteral("engine")).toString().trimmed();
    if (name.isEmpty()) {
        if (error) *error = QStringLiteral("--engine is required");
        return std::nullopt;
    }
    auto entry = EngineCatalog::findByName(name, error);
    if (!entry) return std::nullopt;
    if (!QFileInfo::exists(entry->path)) {
        if (error) *error = QStringLiteral("Engine executable not found: %1").arg(entry->name);
        return std::nullopt;
    }
    return entry;
}

std::optional<EngineEntry> CliArgs::resolveTsumeEngine(const QJsonObject& params, QString* error)
{
    const QString name = params.value(QStringLiteral("engine")).toString().trimmed();
    if (name.isEmpty() || name.compare(QStringLiteral("builtin"), Qt::CaseInsensitive) == 0) {
        EngineEntry builtin;
        builtin.name = QStringLiteral("builtin");
        builtin.author = QStringLiteral("Shidare");
        builtin.builtin = true;
        return builtin;
    }
    return resolveEngine(params, error);
}

std::optional<int> CliArgs::readTsumeInput(const QJsonObject& params, const QString& seedParam,
                                           TsumeGenerationInput::SeedRule seedRule, TsumeGenerationInput::Lines& lines)
{
    const QString donorParam = QStringLiteral("donor_file");
    const QString excludeParam = QStringLiteral("exclude_file");
    const TsumeGenerationInput::Paths paths{params.value(seedParam).toString(), params.value(donorParam).toString(),
                                            params.value(excludeParam).toString()};
    for (const QString& path : {paths.seed, paths.donor, paths.exclude}) {
        if (path.isEmpty()) continue;
        if (const auto failure = InputPath::check(path)) return CliOutput::failEvent(*failure);
    }
    const auto problem = TsumeGenerationInput::read(paths, seedRule, lines);
    if (!problem) return std::nullopt;
    const QString param = problem->file == TsumeGenerationInput::File::Seed    ? seedParam
                          : problem->file == TsumeGenerationInput::File::Donor ? donorParam
                                                                               : excludeParam;
    return CliOutput::failEvent(
        ErrorKind::InvalidContent,
        problem->kind == TsumeGenerationInput::Problem::Kind::Unreadable
            ? QStringLiteral("Cannot open %1: %2").arg(param, problem->detail)
            : QStringLiteral("%1 has no problem with a solution ('<SFEN> moves <PV>', odd number of moves)").arg(param));
}

