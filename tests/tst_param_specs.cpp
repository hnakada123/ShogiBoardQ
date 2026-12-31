/// @file tst_param_specs.cpp
/// @brief 引数の表（ParamSpec）の検査・CLI の変換・自動化 API のメソッドとの対応

#include <QtTest>
#include <QJsonArray>
#include <QSet>

#include "automationcommands.h"
#include "automationcontext.h"
#include "automationdispatcher.h"
#include "automationmethodspecs.h"
#include "clicommandspecs.h"
#include "errorkinds.h"
#include "inputpath.h"
#include "outputpath.h"
#include "paramspec.h"
#include "tsumeshogigenerator.h"
#include "tsumeshogisettings.h"

#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <limits>

#ifdef Q_OS_WIN
#include <filesystem>
#include <system_error>
#endif

using namespace ParamSpecs;

namespace {
/// シンボリックリンク link を作る（target は無くてもよい）。作れなければ false
/// （Windows の QFile::link はショートカット（.lnk の中身を持つ通常のファイル）を作るので使わない。
/// Windows のシンボリックリンクは開発者モードか管理者の権限が要り、無ければ作れない）
bool makeSymbolicLink(const QString& target, const QString& link)
{
#ifdef Q_OS_WIN
    std::error_code error;
    std::filesystem::create_symlink(std::filesystem::path(target.toStdWString()), std::filesystem::path(link.toStdWString()), error);
    return !error;
#else
    return QFile::link(target, link);
#endif
}
} // namespace

class TestParamSpecs : public QObject
{
    Q_OBJECT

private:
    static OperationSpec sample()
    {
        return {QStringLiteral("sample"), QString(),
                {integer(QStringLiteral("count"), QString(), 1, 10).withDefault(3),
                 choice(QStringLiteral("mode"), QString(), {QStringLiteral("a"), QStringLiteral("b")}).require(),
                 boolean(QStringLiteral("flag"), QString()),
                 stringArray(QStringLiteral("names"), QString()).atMost(2),
                 object(QStringLiteral("rect"), QString(), {integer(QStringLiteral("w"), QString(), 1, 5).require()})},
                {}, {}};
    }

private slots:
    void validateFillsDefaultsAndRejectsMistakes()
    {
        const OperationSpec spec = sample();
        QString error;
        const auto ok = validate(spec, {{QStringLiteral("mode"), QStringLiteral("a")}}, &error);
        QVERIFY2(ok, qPrintable(error));
        QCOMPARE(ok->value(QStringLiteral("count")).toInt(), 3);
        QCOMPARE(ok->value(QStringLiteral("flag")).toBool(), false);
        QVERIFY(!ok->contains(QStringLiteral("names")));

        const QList<QPair<QJsonObject, QString>> bad = {
            {{}, QStringLiteral("\"mode\" is required")},
            {{{QStringLiteral("mode"), QStringLiteral("c")}}, QStringLiteral("must be one of a, b")},
            {{{QStringLiteral("mode"), QStringLiteral("a")}, {QStringLiteral("count"), 11}}, QStringLiteral("between 1 and 10")},
            {{{QStringLiteral("mode"), QStringLiteral("a")}, {QStringLiteral("count"), 1.5}}, QStringLiteral("must be an integer")},
            {{{QStringLiteral("mode"), QStringLiteral("a")}, {QStringLiteral("extra"), 1}}, QStringLiteral("Unknown parameter \"extra\"")},
            {{{QStringLiteral("mode"), QStringLiteral("a")}, {QStringLiteral("names"), QJsonArray{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")}}},
             QStringLiteral("number of items")},
            {{{QStringLiteral("mode"), QStringLiteral("a")}, {QStringLiteral("rect"), QJsonObject{{QStringLiteral("w"), 9}}}},
             QStringLiteral("\"rect\" is invalid")},
        };
        for (const auto& [params, message] : bad) {
            error.clear();
            QVERIFY(!validate(spec, params, &error));
            QVERIFY2(error.contains(message), qPrintable(error));
        }
    }

    void schemaDescribesTheTable()
    {
        const QJsonObject schema = inputSchema(sample());
        QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(true), false);
        QCOMPARE(schema.value(QStringLiteral("required")).toArray(), QJsonArray{QStringLiteral("mode")});
        const QJsonObject count = schema.value(QStringLiteral("properties")).toObject().value(QStringLiteral("count")).toObject();
        QCOMPARE(count.value(QStringLiteral("type")).toString(), QStringLiteral("integer"));
        QCOMPARE(count.value(QStringLiteral("minimum")).toInt(), 1);
        QCOMPARE(count.value(QStringLiteral("maximum")).toInt(), 10);
        QCOMPARE(count.value(QStringLiteral("default")).toInt(), 3);
    }

    /// verify-match の出力のスキーマの区分は、実際に出す語（公開ガイドにも書いてある）と同じ
    void verifyMatchSchemaListsTheActualCategories()
    {
        const OperationSpec* verify = CliCommandSpecs::find(QStringLiteral("verify-match"));
        QVERIFY(verify);
        const QJsonArray names = verify->outputSchema.value(QStringLiteral("properties")).toObject()
                                     .value(QStringLiteral("category")).toObject()
                                     .value(QStringLiteral("enum")).toArray();
        QCOMPARE(names, (QJsonArray{QStringLiteral("mutually_signed"), QStringLiteral("determined_by_record"),
                                    QStringLiteral("unconfirmed")}));
    }

    /// CLI のオプションは表から読み、範囲と既定値も表で決まる
    void cliOptionsFollowTheTable()
    {
        const OperationSpec* analyze = CliCommandSpecs::find(QStringLiteral("analyze"));
        QVERIFY(analyze);
        QString error;
        const auto params = CliCommandSpecs::parse(*analyze, {QStringLiteral("--engine"), QStringLiteral("E"),
                                                              QStringLiteral("--moves"), QStringLiteral("7g7f  3c3d"),
                                                              QStringLiteral("--stdin-control")}, &error);
        QVERIFY2(params, qPrintable(error));
        QCOMPARE(params->value(QStringLiteral("moves")).toArray(), (QJsonArray{QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        QCOMPARE(params->value(QStringLiteral("stdin_control")).toBool(), true);
        QCOMPARE(params->value(QStringLiteral("seconds")).toInt(), analyze->param(QStringLiteral("seconds"))->defaultValue.toInt());
        QCOMPARE(params->value(QStringLiteral("sfen")).toString(), QStringLiteral("startpos"));

        QVERIFY(!CliCommandSpecs::parse(*analyze, {QStringLiteral("--engine"), QStringLiteral("E"),
                                                   QStringLiteral("--multipv"), QStringLiteral("11")}, &error));
        QCOMPARE(error, QStringLiteral("--multipv must be an integer between 1 and 10"));
        QVERIFY(!CliCommandSpecs::parse(*analyze, {QStringLiteral("--seconds"), QStringLiteral("3")}, &error));
        QCOMPARE(error, QStringLiteral("--engine is required"));
        QVERIFY(!CliCommandSpecs::parse(*analyze, {QStringLiteral("--engine"), QStringLiteral("E"), QStringLiteral("extra")}, &error));
        QVERIFY(CliCommandSpecs::usage().contains(QStringLiteral("--max-positions n")));
    }

    /// 引数の名前は MCP と同じ。旧名・--no-<名前>・--params-json でも渡せ、コマンドラインのオプションが優先する
    void cliAcceptsAliasesNegationAndJson()
    {
        const OperationSpec* generate = CliCommandSpecs::find(QStringLiteral("generate-tsume"));
        const OperationSpec* verify = CliCommandSpecs::find(QStringLiteral("verify-tsume"));
        const OperationSpec* convert = CliCommandSpecs::find(QStringLiteral("convert-kifu"));
        const OperationSpec* analyze = CliCommandSpecs::find(QStringLiteral("analyze"));
        QVERIFY(generate && verify && convert && analyze);
        QString error;
        auto params = CliCommandSpecs::parse(*generate, {QStringLiteral("--engine"), QStringLiteral("E"),
                                                         QStringLiteral("--max-attack"), QStringLiteral("3"),
                                                         QStringLiteral("--no-remaining-to-hand"),
                                                         QStringLiteral("--no-final-alternatives")}, &error);
        QVERIFY2(params, qPrintable(error));
        QCOMPARE(params->value(QStringLiteral("max_attack_pieces")).toInt(), 3);
        QCOMPARE(params->value(QStringLiteral("add_remaining_to_defender_hand")).toBool(true), false);
        QCOMPARE(params->value(QStringLiteral("allow_final_move_alternatives")).toBool(true), false);
        params = CliCommandSpecs::parse(*generate, {QStringLiteral("--engine"), QStringLiteral("E"),
                                                    QStringLiteral("--no-add-remaining-to-defender-hand")}, &error);
        QVERIFY2(params, qPrintable(error));
        QCOMPARE(params->value(QStringLiteral("add_remaining_to_defender_hand")).toBool(true), false);
        QCOMPARE(params->value(QStringLiteral("allow_final_move_alternatives")).toBool(false), true);

        // ミリ秒の旧名は秒に切り上げる
        params = CliCommandSpecs::parse(*verify, {QStringLiteral("--engine"), QStringLiteral("E"), QStringLiteral("--sfen"),
                                                  QStringLiteral("startpos"), QStringLiteral("--target-moves"), QStringLiteral("3"),
                                                  QStringLiteral("--timeout-ms"), QStringLiteral("1500")}, &error);
        QVERIFY2(params, qPrintable(error));
        QCOMPARE(params->value(QStringLiteral("timeout_seconds")).toInt(), 2);

        params = CliCommandSpecs::parse(*convert, {QStringLiteral("--input"), QStringLiteral("/in.kif"), QStringLiteral("--output"),
                                                   QStringLiteral("/out.csa"), QStringLiteral("--output-format"), QStringLiteral("csa")},
                                        &error);
        QVERIFY2(params, qPrintable(error));
        QCOMPARE(params->value(QStringLiteral("input_path")).toString(), QStringLiteral("/in.kif"));
        QCOMPARE(params->value(QStringLiteral("output_path")).toString(), QStringLiteral("/out.csa"));

        params = CliCommandSpecs::parse(*analyze, {QStringLiteral("--params-json"),
                                                   QStringLiteral(R"({"engine":"E","moves":["7g7f","P*5e"],"multipv":2})"),
                                                   QStringLiteral("--multipv"), QStringLiteral("3")}, &error);
        QVERIFY2(params, qPrintable(error));
        QCOMPARE(params->value(QStringLiteral("multipv")).toInt(), 3);
        QCOMPARE(params->value(QStringLiteral("moves")).toArray(), (QJsonArray{QStringLiteral("7g7f"), QStringLiteral("P*5e")}));
        QVERIFY(!CliCommandSpecs::parse(*analyze, {QStringLiteral("--params-json"), QStringLiteral("[1]")}, &error));
        QVERIFY2(error.contains(QStringLiteral("JSON object")), qPrintable(error));
        QVERIFY(!CliCommandSpecs::parse(*analyze, {QStringLiteral("--params-json"), QStringLiteral(R"({"engine":"E","multipv":0})")},
                                        &error));
        QVERIFY2(error.contains(QStringLiteral("\"multipv\"")), qPrintable(error));
        // 指し手は USI の形だけ（JSON Schema の pattern と同じ規則）
        QVERIFY(!CliCommandSpecs::parse(*analyze, {QStringLiteral("--engine"), QStringLiteral("E"), QStringLiteral("--moves"),
                                                   QStringLiteral("7g7f 76fu")}, &error));
        QVERIFY2(error.contains(QStringLiteral("matching")), qPrintable(error));
    }

    /// 自動化 API に登録したメソッドと表のメソッドは同じ
    void everyRegisteredMethodHasASpec()
    {
        AutomationDispatcher dispatcher;
        AutomationCommands::registerAll(dispatcher, AutomationContext{});
        QStringList specified;
        for (const OperationSpec& spec : AutomationMethodSpecs::all()) specified << spec.name;
        specified.sort();
        QCOMPARE(dispatcher.methodNames(), specified);
    }

    /// CLI の単一メタデータ表（CliCommandSpecs::meta）と CliCommandSpecs::all() が 1 対 1 で一致する
    void everyCliCommandHasASpec()
    {
        const auto& meta = CliCommandSpecs::meta();
        const auto& specs = CliCommandSpecs::all();
        QCOMPARE(static_cast<std::size_t>(specs.size()), meta.size());

        QSet<QString> seenNames;
        QStringList guiCommands;
        for (std::size_t i = 0; i < meta.size(); ++i) {
            const QString metaName = QString::fromLatin1(meta[i].name);
            QCOMPARE(specs.at(static_cast<qsizetype>(i)).name, metaName);
            QVERIFY(!seenNames.contains(metaName));
            seenNames.insert(metaName);
            QCOMPARE(CliCommandSpecs::findMeta(meta[i].name), &meta[i]);
            QCOMPARE(CliCommandSpecs::findMeta(metaName), &meta[i]);
            if (meta[i].needsGui) guiCommands.append(metaName);
        }
        QCOMPARE(guiCommands, (QStringList{QStringLiteral("render-board"), QStringLiteral("validate-pieces")}));
    }

    /// 整数パラメータ検査は非有限値（NaN/Inf）や int64 範囲外の浮動小数点数を安全に拒否する
    void validateRejectsNonFiniteAndOutOfRangeIntegers()
    {
        const OperationSpec spec = sample();
        const double badValues[] = {
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),
            1e30,
            -1e30,
            static_cast<double>(std::numeric_limits<qint64>::max()),
        };
        for (const double bad : badValues) {
            QString error;
            const auto validated = validate(
                spec, {{QStringLiteral("mode"), QStringLiteral("a")}, {QStringLiteral("count"), bad}}, &error);
            QVERIFY(!validated.has_value());
            QVERIFY(error.contains(QStringLiteral("must be an integer")));
        }
    }

    /// エラーの分類は、語が重ならず、表の並びが ErrorKind と同じ
    void errorKindsHaveUniqueWords()
    {
        const QJsonArray kinds = ErrorKinds::toJson();
        QCOMPARE(kinds.size(), static_cast<qsizetype>(ErrorKind::RenderError) + 1);
        QSet<QString> slugs;
        for (int i = 0; i < kinds.size(); ++i) {
            const auto kind = static_cast<ErrorKind>(i);
            const QJsonObject entry = kinds.at(i).toObject();
            QCOMPARE(entry.value(QStringLiteral("slug")).toString(), ErrorKinds::slug(kind));
            QCOMPARE(entry.value(QStringLiteral("rpc_code")).toInt(), ErrorKinds::rpcCode(kind));
            QVERIFY(!slugs.contains(ErrorKinds::slug(kind)));
            slugs.insert(ErrorKinds::slug(kind));
        }
        QCOMPARE(ErrorKinds::slug(ErrorKind::FileExists), QStringLiteral("file_exists"));
        QCOMPARE(AutomationError(ErrorKind::InvalidContent, QString()).code(), AutomationErrorCode::InvalidContent);
    }

    /// 書き出し先の検査は CLI と kifu.save で同じ分類（MCP の paths.py とも同じ）
    void outputPathCheckClassifiesProblems()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString existing = dir.filePath(QStringLiteral("game.kif"));
        QFile file(existing);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QCOMPARE(OutputPath::check(QStringLiteral("relative.kif"), false, QStringLiteral("--overwrite"))->kind,
                 ErrorKind::InvalidArgument);
        QCOMPARE(OutputPath::check(dir.path(), true, QStringLiteral("--overwrite"))->kind, ErrorKind::InvalidArgument);
        const std::optional<Failure> exists = OutputPath::check(existing, false, QStringLiteral("--overwrite"));
        QCOMPARE(exists->kind, ErrorKind::FileExists);
        QVERIFY(exists->hint.contains(QStringLiteral("--overwrite")));
        QVERIFY(!OutputPath::check(existing, true, QStringLiteral("--overwrite")));
        QCOMPARE(OutputPath::check(dir.filePath(QStringLiteral("missing/game.kif")), false, QStringLiteral("--overwrite"))->kind,
                 ErrorKind::NotFound);
        QVERIFY(!OutputPath::check(dir.filePath(QStringLiteral("new.kif")), false, QStringLiteral("--overwrite")));
        // シンボリックリンクには書かない。リンク先がまだ無くても、上書きを許しても（セキュリティ監査 S15）
        const QString dangling = dir.filePath(QStringLiteral("link.kif"));
        if (makeSymbolicLink(dir.filePath(QStringLiteral("other/created.kif")), dangling)) {
            QCOMPARE(OutputPath::check(dangling, false, QStringLiteral("--overwrite"))->kind, ErrorKind::InvalidArgument);
            QCOMPARE(OutputPath::check(dangling, true, QStringLiteral("--overwrite"))->kind, ErrorKind::InvalidArgument);
        }
        // 分類つきの失敗は自動化 API にそのまま写す
        const AutomationError error(*exists);
        QCOMPARE(error.kind(), ErrorKind::FileExists);
        QCOMPARE(error.hint(), exists->hint);
    }

    /// 詰将棋生成の条件の範囲と既定値は、GUI の生成ダイアログの設定と CLI の generate-tsume で同じ
    /// （生成上限の 0 = 無制限は GUI だけ。奇数の規則も1つ。監査 2026-11-01 F17）
    void tsumeGenerationLimitsAreShared()
    {
        const OperationSpec* generate = CliCommandSpecs::find(QStringLiteral("generate-tsume"));
        QVERIFY(generate);
        const auto compare = [&](const char* name, const BoundedSetting<int>& setting, int scale) {
            const ParamSpec* param = generate->param(QString::fromLatin1(name));
            QVERIFY2(param, name);
            QCOMPARE(param->maximum.value(), qint64(setting.maximum()) * scale);
            QCOMPARE(param->defaultValue.toInteger(), qint64(setting.defaultValue()) * scale);
            if (setting.minimum() > 0) QCOMPARE(param->minimum.value(), qint64(setting.minimum()) * scale);
            else QCOMPARE(param->minimum.value(), qint64(QLatin1String(name) == QLatin1String("max_positions") ? 1 : 0));
        };
        compare("target_moves", TsumeshogiSettings::tsumeshogiGeneratorTargetMoves, 1);
        compare("max_positions", TsumeshogiSettings::tsumeshogiGeneratorMaxPositions, 1);
        compare("timeout_ms", TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec, 1000);
        compare("max_attack_pieces", TsumeshogiSettings::tsumeshogiGeneratorMaxAttackPieces, 1);
        compare("max_defend_pieces", TsumeshogiSettings::tsumeshogiGeneratorMaxDefendPieces, 1);
        compare("attack_range", TsumeshogiSettings::tsumeshogiGeneratorAttackRange, 1);

        using Limits = TsumeshogiSettings::GeneratorLimits;
        QVERIFY(Limits::isTargetMoves(1) && Limits::isTargetMoves(101) && Limits::isTargetMoves(Limits::kMaxTargetMoves));
        QVERIFY(!Limits::isTargetMoves(0) && !Limits::isTargetMoves(2) && !Limits::isTargetMoves(Limits::kMaxTargetMoves + 2));
        QCOMPARE(Limits::oddTargetMoves(4), 3);
        QCOMPARE(Limits::oddTargetMoves(0), 1);
        QCOMPARE(Limits::oddTargetMoves(Limits::kMaxTargetMoves + 20), Limits::kMaxTargetMoves);

        // 生成器は渡された条件を同じ範囲に収める（GUI・CLI のどちらから来ても）
        TsumeshogiGenerator::Settings settings;
        settings.targetMoves = 6;
        settings.timeoutMs = 999999;
        settings.maxPositionsToFind = -1;
        settings.posGenSettings.maxDefendPieces = 50;
        settings.posGenSettings.attackRange = 0;
        const TsumeshogiGenerator::Settings normalized = settings.normalized();
        QCOMPARE(normalized.targetMoves, 5);
        QCOMPARE(normalized.timeoutMs, Limits::kMaxTimeoutSec * 1000);
        QCOMPARE(normalized.maxPositionsToFind, 0);
        QCOMPARE(normalized.posGenSettings.maxDefendPieces, Limits::kMaxDefendPieces);
        QCOMPARE(normalized.posGenSettings.attackRange, Limits::kMinAttackRange);
    }

    /// 読むファイルの検査は CLI の入力と kifu.load で同じ分類（MCP の paths.py とも同じ）
    void inputPathCheckClassifiesProblems()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString existing = dir.filePath(QStringLiteral("game.kif"));
        QFile file(existing);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(!InputPath::check(existing));
        QCOMPARE(InputPath::check(QString())->kind, ErrorKind::InvalidArgument);
        QCOMPARE(InputPath::check(QStringLiteral("game.kif"))->kind, ErrorKind::InvalidArgument);
        QCOMPARE(InputPath::check(dir.filePath(QStringLiteral("missing.kif")))->kind, ErrorKind::NotFound);
        QCOMPARE(InputPath::check(dir.path())->kind, ErrorKind::InvalidArgument);
        // リンクはたどって確かめる（ファイルへのリンクは読める。リンク先がなければ無いファイル）
        const QString link = dir.filePath(QStringLiteral("link.kif"));
        const QString dangling = dir.filePath(QStringLiteral("dangling.kif"));
        if (makeSymbolicLink(existing, link) && makeSymbolicLink(dir.filePath(QStringLiteral("gone.kif")), dangling)) {
            QVERIFY(!InputPath::check(link));
            const std::optional<Failure> gone = InputPath::check(dangling);
            QVERIFY(gone);
            QCOMPARE(gone->kind, ErrorKind::NotFound);
        }
        // リンクのリンクも、最後のリンク先で決まる
        const QString chained = dir.filePath(QStringLiteral("chained.kif"));
        const QString chainedDangling = dir.filePath(QStringLiteral("chained-dangling.kif"));
        if (makeSymbolicLink(link, chained) && makeSymbolicLink(dangling, chainedDangling)) {
            QVERIFY(!InputPath::check(chained));
            const std::optional<Failure> gone = InputPath::check(chainedDangling);
            QVERIFY(gone);
            QCOMPARE(gone->kind, ErrorKind::NotFound);
        }
    }

    /// 表にあるメソッドは、呼ぶ前に引数を検査し既定値を補う
    void dispatcherValidatesBeforeCalling()
    {
        AutomationDispatcher dispatcher;
        QJsonObject received;
        dispatcher.registerMethod(AutomationMethodSpecs::require(QStringLiteral("clipboard.get")),
                                  [&received](const QJsonObject& params) {
            received = params;
            return QJsonValue(true);
        });
        const auto call = [&dispatcher](const QJsonObject& params) {
            return dispatcher.handleRequest({{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), 1},
                                             {QStringLiteral("method"), QStringLiteral("clipboard.get")},
                                             {QStringLiteral("params"), params}});
        };
        QVERIFY(call({}).contains(QStringLiteral("result")));
        QCOMPARE(received.value(QStringLiteral("max_chars")).toInt(), 30000);
        const QJsonObject unknown = call({{QStringLiteral("max_char"), 5}});
        QCOMPARE(unknown.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toInt(),
                 AutomationErrorCode::InvalidParams);
        QVERIFY(unknown.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString()
                    .contains(QStringLiteral("max_char")));
    }

    /// NUL バイト・ADS/予約名・過大な dock 寸法を拒否する（監査 2026-12-06 A3 / A5 / M17）
    void nulBytesAdsAndDockLimitsAreEnforced()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString withNul = dir.filePath(QStringLiteral("a")) + QChar(u'\0') + QStringLiteral("b.kif");
        QCOMPARE(InputPath::check(withNul)->kind, ErrorKind::InvalidArgument);
        QCOMPARE(OutputPath::check(withNul, true, QStringLiteral("--overwrite"))->kind, ErrorKind::InvalidArgument);
        const QString withColon = dir.filePath(QStringLiteral("game.kif:stream"));
        QCOMPARE(InputPath::check(withColon)->kind, ErrorKind::InvalidArgument);
        QCOMPARE(OutputPath::check(withColon, true, QStringLiteral("--overwrite"))->kind, ErrorKind::InvalidArgument);

        const OperationSpec op{QStringLiteral("test.op"), QString(),
                               {ParamSpecs::string(QStringLiteral("sfen"), QString()).require()}, {}, {}};
        QString err;
        QVERIFY(!ParamSpecs::validate(
            op, {{QStringLiteral("sfen"), QStringLiteral("a") + QChar(u'\0') + QStringLiteral("b")}}, &err));
        QVERIFY(err.contains(QStringLiteral("NUL")));

        const auto* dockCfg = AutomationMethodSpecs::find(QStringLiteral("dock.configure"));
        QVERIFY(dockCfg != nullptr);
        QVERIFY(!ParamSpecs::validate(*dockCfg,
                                      {{QStringLiteral("name"), QStringLiteral("recordDock")},
                                       {QStringLiteral("width"), 99999}},
                                      &err));
    }

    /// CLI の generate-tsume / grow-tsume / verify-tsume は --engine 省略（内蔵 Shidare）を受け付ける
    void tsumeCommandsAllowOmittedEngineForBuiltin()
    {
        QString err;
        for (const QString& cmd : {QStringLiteral("generate-tsume"), QStringLiteral("grow-tsume")}) {
            const OperationSpec* spec = CliCommandSpecs::find(cmd);
            QVERIFY2(spec != nullptr, qPrintable(cmd));
            const ParamSpec* engineParam = spec->param(QStringLiteral("engine"));
            QVERIFY2(engineParam != nullptr && !engineParam->required, qPrintable(cmd));
            QVERIFY2(ParamSpecs::validate(*spec, QJsonObject{}, &err), qPrintable(err));
            QVERIFY2(ParamSpecs::validate(*spec, {{QStringLiteral("engine"), QStringLiteral("builtin")}}, &err),
                     qPrintable(err));
        }

        const OperationSpec* verifySpec = CliCommandSpecs::find(QStringLiteral("verify-tsume"));
        QVERIFY(verifySpec != nullptr);
        const ParamSpec* verifyEngine = verifySpec->param(QStringLiteral("engine"));
        QVERIFY(verifyEngine != nullptr && !verifyEngine->required);
        QVERIFY2(ParamSpecs::validate(*verifySpec,
                                      {{QStringLiteral("sfen"), QStringLiteral("8k/6G2/7G1/9/9/9/9/9/9 b R 1")},
                                       {QStringLiteral("target_moves"), 1}},
                                      &err),
                 qPrintable(err));
    }
};

QTEST_MAIN(TestParamSpecs)
#include "tst_param_specs.moc"
