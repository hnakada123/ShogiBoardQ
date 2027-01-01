/// @file clicommands_coaching.cpp
/// @brief shogiboardq-cli の指導・解説コマンド（move-effects / inspect-position / explain-move / compare-moves / coaching-hint）

#include "clicommands.h"

#include "cliargs.h"
#include "cliasyncjobloop.h"
#include "clioutput.h"
#include "clistopwatcher.h"
#include "coachingjson.h"
#include "enginemovevalidator.h"
#include "josekideviationanalyzer.h"
#include "moveeffects.h"
#include "movelesson.h"
#include "sfenvalidator.h"

#include <QJsonArray>
#include <QJsonObject>
#include <optional>

namespace {

static_assert(JosekiDeviationAnalyzer::kDefaultThinkMs == 450,
              "Keep clicommandspecs.cpp coachingThinkMs default in sync with JosekiDeviationAnalyzer::kDefaultThinkMs");

/// JosekiDeviationAnalyzer の非同期結果を同期イベントループで受け取る中継役
class CoachAnalysisReporter : public QObject
{
    Q_OBJECT
public:
    CoachAnalysisReporter(JosekiDeviationAnalyzer* analyzer, CliAsyncJobLoop* job)
        : m_analyzer(analyzer)
        , m_job(job)
    {
    }

    const std::optional<JosekiDeviationAnalyzer::Result>& result() const { return m_result; }

public slots:
    void onReady(const JosekiDeviationAnalyzer::Result& value)
    {
        m_result = value;
        m_job->quit();
    }

    void onFailed(const QString& reason)
    {
        m_job->failJson(ErrorKind::EngineError, reason);
    }

    /// 取りやめた解析は結果も失敗も知らせないので、待っているループをここで終える
    void onStopRequested()
    {
        m_analyzer->cancel();
        m_job->failJson(ErrorKind::EngineError, QStringLiteral("Coaching analysis was stopped before it finished"));
    }

private:
    JosekiDeviationAnalyzer* m_analyzer = nullptr;
    CliAsyncJobLoop* m_job = nullptr;
    std::optional<JosekiDeviationAnalyzer::Result> m_result;
};

/// 登録済みまたは内蔵の指導用エンジンを解決する（未指定・"builtin" は内蔵 Shidare）
std::optional<EngineEntry> resolveCoachingEngine(const QJsonObject& params, QString* error)
{
    return CliArgs::resolveTsumeEngine(params, error);
}

/// JosekiDeviationAnalyzer を設定し、非同期探索の完了を待つ。失敗時はすでに JSON エラーを出力済み
std::optional<JosekiDeviationAnalyzer::Result> runAnalyzer(
    const EngineEntry& engine, int thinkMs, const QString& sfen, const QString& move, bool replyOnly)
{
    JosekiDeviationAnalyzer analyzer;
    analyzer.setThinkMs(thinkMs);
    if (!engine.builtin && !engine.path.isEmpty()) {
        analyzer.setEnginePathOverride(engine.path, engine.name);
    }

    CliAsyncJobLoop job(false);
    CoachAnalysisReporter reporter(&analyzer, &job);
    QObject::connect(&analyzer, &JosekiDeviationAnalyzer::analysisReady,
                     &reporter, &CoachAnalysisReporter::onReady);
    QObject::connect(&analyzer, &JosekiDeviationAnalyzer::analysisFailed,
                     &reporter, &CoachAnalysisReporter::onFailed);
    QObject::connect(&job.watcher(), &CliStopWatcher::stopRequested,
                     &reporter, &CoachAnalysisReporter::onStopRequested);

    const bool started = replyOnly ? analyzer.reply(sfen, move) : analyzer.coach(sfen, move);
    if (!started) {
        if (!job.failed()) {
            CliOutput::fail(ErrorKind::EngineError, QStringLiteral("Failed to start coaching analysis"));
        }
        return std::nullopt;
    }
    if (analyzer.isRunning()) {
        job.loop().exec();
    }
    if (job.failed() || !reporter.result()) {
        if (!job.failed()) {
            CliOutput::fail(ErrorKind::EngineError, QStringLiteral("Coaching analysis did not produce a result"));
        }
        return std::nullopt;
    }
    return reporter.result();
}

QStringList jsonStringArray(const QJsonArray& array)
{
    QStringList out;
    out.reserve(array.size());
    for (const QJsonValue& value : array) out.append(value.toString());
    return out;
}

} // namespace

int CliCommands::moveEffects(const QJsonObject& params)
{
    QString error;
    const auto resolved = CliArgs::resolvePosition(params, &error);
    if (!resolved) return CliOutput::fail(ErrorKind::InvalidArgument, error);

    const QString moveText = params.value(QStringLiteral("move")).toString().trimmed();
    const auto parsedMove = UsiMove::parse(moveText);
    if (!parsedMove) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Malformed USI move: %1").arg(moveText));
    }

    const Position& before = resolved->position();
    const auto analyzed = MoveEffects::analyze(before, *parsedMove);
    if (!analyzed) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Illegal move in this position: %1").arg(moveText));
    }

    Position after = before;
    after.apply(*parsedMove, Position::DropRule::RequireHand);

    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("sfen")] = before.toSfen();
    obj[QStringLiteral("after_sfen")] = after.toSfen();
    obj[QStringLiteral("turn")] = CoachingJson::turnText(before.sideToMove());
    obj[QStringLiteral("effects")] = CoachingJson::effects(*analyzed);
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::inspectPosition(const QJsonObject& params)
{
    const QString sfenArg = params.value(QStringLiteral("sfen")).toString().trimmed();
    const SfenValidation validation = SfenValidator::validate(sfenArg.isEmpty() ? QStringLiteral("startpos") : sfenArg);
    if (!validation.valid || !validation.position) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Invalid SFEN: %1").arg(validation.errors.join(QStringLiteral("; "))));
    }

    const QStringList appliedMoves = jsonStringArray(params.value(QStringLiteral("moves")).toArray());
    const bool includeLegalMoves = params.value(QStringLiteral("include_legal_moves")).toBool(true);

    QString error;
    QJsonObject obj = CoachingJson::inspectPosition(*validation.position, appliedMoves, includeLegalMoves, &error);
    if (obj.isEmpty()) {
        return CliOutput::fail(ErrorKind::InvalidArgument, error);
    }
    obj[QStringLiteral("ok")] = true;
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::explainMove(const QJsonObject& params)
{
    QString error;
    const auto resolved = CliArgs::resolvePosition(params, &error);
    if (!resolved) return CliOutput::fail(ErrorKind::InvalidArgument, error);

    const QString moveText = params.value(QStringLiteral("move")).toString().trimmed();
    const auto parsedMove = UsiMove::parse(moveText);
    if (!parsedMove
        || !EngineMoveValidator::isLegal(EngineMoveValidator::load(resolved->position()), *parsedMove)) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Illegal or malformed USI move: %1").arg(moveText));
    }

    const QString sfen = resolved->position().toSfen();
    QStringList line{parsedMove->toString()};
    const QStringList suppliedPv = jsonStringArray(params.value(QStringLiteral("pv")).toArray());
    line.append(suppliedPv);

    QString usedEngine;
    UsiScore afterScore;
    const bool includeReply = params.value(QStringLiteral("include_engine_reply")).toBool(false);
    if (suppliedPv.isEmpty() && includeReply) {
        const auto preEffects = MoveEffects::analyze(resolved->position(), *parsedMove);
        // 既に詰んでいる手では相手に応手が存在しないためエンジン探索を省く
        if (!preEffects || !preEffects->mate) {
            const auto engine = resolveCoachingEngine(params, &error);
            if (!engine) return CliOutput::fail(ErrorKind::EngineNotFound, error);
            const int thinkMs = params.value(QStringLiteral("think_ms")).toInt(JosekiDeviationAnalyzer::kDefaultThinkMs);
            const auto analyzed = runAnalyzer(*engine, thinkMs, sfen, parsedMove->toString(), /*replyOnly=*/true);
            if (!analyzed) return 1;
            line.append(analyzed->refutationPv);
            usedEngine = analyzed->engineDisplayName.isEmpty() ? engine->name : analyzed->engineDisplayName;
            afterScore = analyzed->afterScore;
        }
    }

    const auto lesson = MoveLesson::make(sfen, line);
    if (!lesson) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Could not build lesson for move: %1").arg(moveText));
    }

    QJsonObject obj = CoachingJson::lesson(*lesson);
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("turn")] = CoachingJson::turnText(resolved->position().sideToMove());
    if (!usedEngine.isEmpty()) obj[QStringLiteral("engine")] = usedEngine;
    if (const QJsonObject scoreObj = CoachingJson::score(afterScore); !scoreObj.isEmpty()) {
        obj[QStringLiteral("score_after")] = scoreObj;
    }
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::compareMoves(const QJsonObject& params)
{
    QString error;
    const auto resolved = CliArgs::resolvePosition(params, &error);
    if (!resolved) return CliOutput::fail(ErrorKind::InvalidArgument, error);

    const QString trialText = params.value(QStringLiteral("trial_move")).toString().trimmed();
    const auto parsedTrial = UsiMove::parse(trialText);
    if (!parsedTrial
        || !EngineMoveValidator::isLegal(EngineMoveValidator::load(resolved->position()), *parsedTrial)) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Illegal or malformed trial_move: %1").arg(trialText));
    }

    const auto engine = resolveCoachingEngine(params, &error);
    if (!engine) return CliOutput::fail(ErrorKind::EngineNotFound, error);

    const int thinkMs = params.value(QStringLiteral("think_ms")).toInt(JosekiDeviationAnalyzer::kDefaultThinkMs);
    const QString sfen = resolved->position().toSfen();
    const auto analyzed = runAnalyzer(*engine, thinkMs, sfen, parsedTrial->toString(), /*replyOnly=*/false);
    if (!analyzed) return 1;

    const auto candidate = MoveLesson::make(sfen, analyzed->bestPv);
    if (!candidate) {
        return CliOutput::fail(ErrorKind::EngineError,
                               QStringLiteral("Engine did not return a legal candidate move for this position"));
    }

    const QString trialUsi = parsedTrial->toString();
    const QString bestUsi = candidate->moves.first();
    const bool matches = (trialUsi == bestUsi);

    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("sfen")] = sfen;
    obj[QStringLiteral("turn")] = CoachingJson::turnText(resolved->position().sideToMove());
    obj[QStringLiteral("engine")] = analyzed->engineDisplayName.isEmpty() ? engine->name : analyzed->engineDisplayName;
    obj[QStringLiteral("trial_move")] = trialUsi;
    obj[QStringLiteral("best_move")] = bestUsi;
    obj[QStringLiteral("matches_candidate")] = matches;
    if (const QJsonObject beforeScore = CoachingJson::score(analyzed->beforeScore); !beforeScore.isEmpty()) {
        obj[QStringLiteral("score_before")] = beforeScore;
    }
    if (const QJsonObject afterScore = CoachingJson::score(analyzed->afterScore); !afterScore.isEmpty()) {
        obj[QStringLiteral("score_after")] = afterScore;
    }
    if (analyzed->scoreDiffCp) {
        obj[QStringLiteral("score_diff_cp")] = *analyzed->scoreDiffCp;
    }
    obj[QStringLiteral("candidate")] = CoachingJson::lesson(*candidate);

    if (!matches) {
        if (const auto trialLesson = MoveLesson::make(sfen, QStringList{trialUsi} + analyzed->refutationPv)) {
            obj[QStringLiteral("trial")] = CoachingJson::lesson(*trialLesson);
            QString diff = MoveLesson::compareDefense(*candidate, *trialLesson);
            if (diff.isEmpty()) diff = MoveLesson::compareDefense(*trialLesson, *candidate);
            if (!diff.isEmpty()) obj[QStringLiteral("defense_comparison")] = diff;
        }
    }

    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::coachingHint(const QJsonObject& params)
{
    QString error;
    const auto resolved = CliArgs::resolvePosition(params, &error);
    if (!resolved) return CliOutput::fail(ErrorKind::InvalidArgument, error);

    if (EngineMoveValidator::legalMoves(EngineMoveValidator::load(resolved->position())).isEmpty()) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("No legal moves are available in this position"));
    }

    const auto engine = resolveCoachingEngine(params, &error);
    if (!engine) return CliOutput::fail(ErrorKind::EngineNotFound, error);

    const int level = params.value(QStringLiteral("level")).toInt(1);
    const int thinkMs = params.value(QStringLiteral("think_ms")).toInt(JosekiDeviationAnalyzer::kDefaultThinkMs);
    const QString sfen = resolved->position().toSfen();
    const auto analyzed = runAnalyzer(*engine, thinkMs, sfen, {}, /*replyOnly=*/false);
    if (!analyzed) return 1;

    const auto candidate = MoveLesson::make(sfen, analyzed->bestPv);
    if (!candidate) {
        return CliOutput::fail(ErrorKind::EngineError,
                               QStringLiteral("Engine did not return a legal candidate move for this position"));
    }

    QJsonObject obj = CoachingJson::hint(*candidate, level);
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("sfen")] = sfen;
    obj[QStringLiteral("turn")] = CoachingJson::turnText(resolved->position().sideToMove());
    obj[QStringLiteral("level")] = level;
    obj[QStringLiteral("engine")] = analyzed->engineDisplayName.isEmpty() ? engine->name : analyzed->engineDisplayName;
    CliOutput::printJson(obj);
    return 0;
}

#include "clicommands_coaching.moc"
