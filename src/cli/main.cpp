/// @file main.cpp
/// @brief shogiboardq-cli のエントリーポイント
///
/// GUI を起動せずに棋譜変換・SFEN 検証・エンジン解析・詰将棋生成などを実行する。
/// MCP サーバー（mcp/shogiboardq_mcp）から呼ばれることを想定し、標準出力は JSON 専用とする。

#include "appearancesettings.h"
#include "appidentity.h"
#include "applicationfonts.h"
#include "clicommands.h"
#include "clicommandspecs.h"
#include "clioutput.h"
#include "engineprocessmanager.h"
#include "settingsmigrator.h"
#include "tsumeshogisettings.h"

#include <QApplication>
#include <QCoreApplication>
#include <QStringList>

#include <array>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <optional>
#include <type_traits>

namespace {
void printUsage()
{
    std::fputs(CliCommandSpecs::usage().toUtf8().constData(), stdout);
    std::fflush(stdout);
}

/// CliCommandId 順のハンドラ表（順序・網羅性はコンパイル時 static_assert で強制）
struct HandlerEntry {
    /// 実装のない行（nullptr）と、行の足りない表はコンパイルできない（既定のコンストラクタがない）。
    /// 関数の番地と nullptr の比較は、UBSan を付けた GCC が定数式と認めないので、型で確かめる
    template<typename Function>
    constexpr HandlerEntry(CliCommandId commandId, Function function)
        : id(commandId)
        , run(function)
    {
        static_assert(std::is_function_v<std::remove_pointer_t<Function>>, "The command has no handler");
    }

    CliCommandId id;
    int (*run)(const QJsonObject& params);
};

constexpr std::array<HandlerEntry, CliCommandSpecs::kCommandCount> kHandlers = {{
    {CliCommandId::Version, &CliCommands::version},
    {CliCommandId::Describe, &CliCommands::describe},
    {CliCommandId::Environment, &CliCommands::environment},
    {CliCommandId::ListEngines, &CliCommands::listEngines},
    {CliCommandId::ValidateSfen, &CliCommands::validateSfen},
    {CliCommandId::ConvertKifu, &CliCommands::convertKifu},
    {CliCommandId::RenderBoard, &CliCommands::renderBoard},
    {CliCommandId::Analyze, &CliCommands::analyze},
    {CliCommandId::AnalyzeKifu, &CliCommands::analyzeKifu},
    {CliCommandId::Mate, &CliCommands::mate},
    {CliCommandId::GenerateTsume, &CliCommands::generateTsume},
    {CliCommandId::GrowTsume, &CliCommands::growTsume},
    {CliCommandId::SpliceTsume, &CliCommands::spliceTsume},
    {CliCommandId::VerifyTsume, &CliCommands::verifyTsume},
    {CliCommandId::VerifyMatch, &CliCommands::verifyMatch},
    {CliCommandId::ValidatePieces, &CliCommands::validatePieces},
    {CliCommandId::ValidateCourses, &CliCommands::validateCourses},
    {CliCommandId::MoveEffects, &CliCommands::moveEffects},
    {CliCommandId::InspectPosition, &CliCommands::inspectPosition},
    {CliCommandId::ExplainMove, &CliCommands::explainMove},
    {CliCommandId::CompareMoves, &CliCommands::compareMoves},
    {CliCommandId::CoachingHint, &CliCommands::coachingHint},
}};

constexpr bool handlersMatchCommandIds()
{
    for (std::size_t i = 0; i < kHandlers.size(); ++i) {
        if (static_cast<std::size_t>(kHandlers[i].id) != i) return false;
    }
    return true;
}
static_assert(handlersMatchCommandIds(), "kHandlers must cover every CliCommandId in order");
} // namespace

int CliCommands::run(const QStringList& arguments)
{
    if (arguments.size() < 2 || arguments.at(1) == QLatin1String("--help") || arguments.at(1) == QLatin1String("-h")
        || arguments.at(1) == QLatin1String("help")) {
        printUsage();
        return arguments.size() < 2 ? 2 : 0;
    }
    const QString& name = arguments.at(1);
    const CliCommandMeta* meta = CliCommandSpecs::findMeta(name);
    const OperationSpec* spec = meta ? &CliCommandSpecs::all().at(static_cast<qsizetype>(meta->id)) : nullptr;
    if (!meta || !spec) {
        return CliOutput::fail(ErrorKind::UnknownOperation,
                               QStringLiteral("Unknown command \"%1\". Run without arguments for usage.").arg(name));
    }
    // 引数は表で検査して既定値を補う。使い方の誤りもコマンドの出力の種類で書く
    QString error;
    const std::optional<QJsonObject> params = CliCommandSpecs::parse(*spec, arguments.mid(2), &error);
    if (!params) {
        return meta->output == CliOutputMode::Events ? CliOutput::failEvent(ErrorKind::InvalidArgument, error)
                                                     : CliOutput::fail(ErrorKind::InvalidArgument, error);
    }
    return kHandlers[static_cast<std::size_t>(meta->id)].run(*params);
}

int main(int argc, char* argv[])
{
    // 盤面画像（render-board）と駒検証（validate-pieces）は QApplication と offscreen 描画を使う。
    // それ以外の純 CLI コマンドは QCoreApplication のみで起動する（単一メタデータ表から判定）
    const CliCommandMeta* meta = argc >= 2 ? CliCommandSpecs::findMeta(argv[1]) : nullptr;
    const bool needsGui = meta && meta->needsGui;
    std::unique_ptr<QCoreApplication> app;
    if (needsGui) {
        // 画面が無い環境でも盤面描画（QWidget::grab）ができるように offscreen を既定にする
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
            qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
        }
        // Windows の offscreen でも、盤面画像の文字（筋・段・対局者名）を OS の書体で描く
        ApplicationFonts::prepareOffscreenFonts();
        app = std::make_unique<QApplication>(argc, argv);
        ApplicationFonts::useOffscreenSystemFont();
    } else {
        app = std::make_unique<QCoreApplication>(argc, argv);
    }
    // 設定ファイル（登録エンジン・盤面配色・駒画像）の場所を GUI と揃える
    app->setApplicationName(QString::fromLatin1(AppIdentity::kApplicationName));
    app->setApplicationVersion(QStringLiteral(APP_VERSION));
    // 以前の版の設定形式を起動時にスキーマ版で管理しつつ移行する（GUI と同じ）
    SettingsMigrator::migrateIfNeeded();
    TsumeshogiSettings::migrateLegacy();
    if (needsGui) AppearanceSettings::migrateLegacy();

    const int exitCode = CliCommands::run(app->arguments());
    // 手放したエンジンが quit を受け取って終わるのを少し待つ（イベントループを回さずに終わるので、待たないと
    // quit を書き出す前にエンジンを強制終了する。終了のときに状態を保存するエンジンがある）
    EngineProcessManager::waitForRetiredProcesses(2000);
    return exitCode;
}
