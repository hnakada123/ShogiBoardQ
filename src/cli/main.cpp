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

#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>

namespace {
void printUsage()
{
    std::fputs(CliCommandSpecs::usage().toUtf8().constData(), stdout);
    std::fflush(stdout);
}

/// 出力の種類（失敗も同じ種類で書く）
enum class Output {
    Json,     ///< 結果を JSON 1つで書く
    Events,   ///< 進み具合と結果を JSON Lines のイベントで書く（長い処理。--stdin-control で止められる）
};

/// コマンド1つ（名前・実装・出力の種類）。引数の表は同じ名前の CliCommandSpecs
struct Command {
    const char* name;
    int (*run)(const QJsonObject& params);
    Output output;
};

const Command kCommands[] = {
    {"version", &CliCommands::version, Output::Json},
    {"describe", &CliCommands::describe, Output::Json},
    {"environment", &CliCommands::environment, Output::Json},
    {"list-engines", &CliCommands::listEngines, Output::Json},
    {"validate-sfen", &CliCommands::validateSfen, Output::Json},
    {"validate-pieces", &CliCommands::validatePieces, Output::Json},
    {"convert-kifu", &CliCommands::convertKifu, Output::Json},
    {"render-board", &CliCommands::renderBoard, Output::Json},
    {"analyze", &CliCommands::analyze, Output::Events},
    {"analyze-kifu", &CliCommands::analyzeKifu, Output::Events},
    {"mate", &CliCommands::mate, Output::Events},
    {"generate-tsume", &CliCommands::generateTsume, Output::Events},
    {"grow-tsume", &CliCommands::growTsume, Output::Events},
    {"splice-tsume", &CliCommands::spliceTsume, Output::Events},
    {"verify-tsume", &CliCommands::verifyTsume, Output::Json},
    {"verify-match", &CliCommands::verifyMatch, Output::Json},
};
} // namespace

int CliCommands::run(const QStringList& arguments)
{
    if (arguments.size() < 2 || arguments.at(1) == QLatin1String("--help") || arguments.at(1) == QLatin1String("-h")
        || arguments.at(1) == QLatin1String("help")) {
        printUsage();
        return arguments.size() < 2 ? 2 : 0;
    }
    const QString& name = arguments.at(1);
    const Command* command = nullptr;
    for (const Command& candidate : kCommands)
        if (name == QLatin1String(candidate.name)) command = &candidate;
    // 表どうしがずれていても（実装か引数の表の片方だけにある）、知らないコマンドとして扱う
    const OperationSpec* spec = CliCommandSpecs::find(name);
    if (!command || !spec) {
        return CliOutput::fail(ErrorKind::UnknownOperation,
                               QStringLiteral("Unknown command \"%1\". Run without arguments for usage.").arg(name));
    }
    // 引数は表で検査して既定値を補う。使い方の誤りもコマンドの出力の種類で書く
    QString error;
    const std::optional<QJsonObject> params = CliCommandSpecs::parse(*spec, arguments.mid(2), &error);
    if (!params) {
        return command->output == Output::Events ? CliOutput::failEvent(ErrorKind::InvalidArgument, error)
                                                 : CliOutput::fail(ErrorKind::InvalidArgument, error);
    }
    return command->run(*params);
}

int main(int argc, char* argv[])
{
    // 盤面画像（render-board）と駒検証（validate-pieces）は QApplication と offscreen 描画を使う。
    // それ以外の純 CLI コマンドは QCoreApplication のみで起動する
    const bool needsGui = (argc >= 2
                           && (std::strcmp(argv[1], "render-board") == 0
                               || std::strcmp(argv[1], "validate-pieces") == 0));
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
