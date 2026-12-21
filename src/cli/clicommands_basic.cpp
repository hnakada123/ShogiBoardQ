/// @file clicommands_basic.cpp
/// @brief shogiboardq-cli の即時応答コマンド（version / describe / environment / list-engines / validate-sfen / convert-kifu / render-board）

#include "clicommands.h"

#include "recordjson.h"
#include "applicationfonts.h"
#include "applicationtranslations.h"
#include "appsettings.h"
#include "automationmethodspecs.h"
#include "automationendpoint.h"
#include "settingscommon.h"
#include "clicommandspecs.h"
#include "boardimagerenderer.h"
#include "clioutput.h"
#include "custompiecepack.h"
#include "enginecatalog.h"
#include "handicaps.h"
#include "josekicourseparser.h"
#include "kifuconversionservice.h"
#include "kifusavefile.h"
#include "outputpath.h"
#include "sfenvalidationjson.h"
#include "sfenvalidator.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>

namespace {


QJsonArray gameInfoToJson(const QList<KifGameInfoItem>& items)
{
    QJsonArray array;
    for (const auto& item : items) {
        QJsonObject obj;
        obj[QStringLiteral("key")] = item.key;
        obj[QStringLiteral("value")] = item.value;
        array.append(obj);
    }
    return array;
}

} // namespace

int CliCommands::version(const QJsonObject& /*params*/)
{
    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("version")] = QCoreApplication::applicationVersion();
    obj[QStringLiteral("qt")] = QString::fromLatin1(qVersion());
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::describe(const QJsonObject& /*params*/)
{
    QJsonArray commands;
    for (const OperationSpec& command : CliCommandSpecs::all()) commands.append(ParamSpecs::toJson(command));
    QJsonArray methods;
    for (const OperationSpec& method : AutomationMethodSpecs::all()) methods.append(ParamSpecs::toJson(method));
    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("commands")] = commands;
    obj[QStringLiteral("methods")] = methods;
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::environment(const QJsonObject& /*params*/)
{
    // MCP サーバーが ShogiBoardQ の値を写さずに済むよう、アプリと同じ計算で場所と上限を出す
    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("version")] = QCoreApplication::applicationVersion();
    obj[QStringLiteral("socket_path")] = AutomationEndpoint::defaultSocketPath();
    obj[QStringLiteral("endpoint_file")] = AutomationEndpoint::endpointFilePath();
    obj[QStringLiteral("settings_file")] = SettingsCommon::settingsFilePath();
    obj[QStringLiteral("max_message_bytes")] = static_cast<double>(AutomationEndpoint::kMaxMessageBytes);
    // ソケットのパスの上限（UTF-8 のバイト数。Windows の名前付きパイプは 0 で、確かめない）
    obj[QStringLiteral("max_socket_path_bytes")] = AutomationEndpoint::kMaxSocketPathBytes;
    obj[QStringLiteral("error_kinds")] = ErrorKinds::toJson();
    // MCP サーバーが読み書きを許すファイルの拡張子
    obj[QStringLiteral("kifu_read_suffixes")] = QJsonArray::fromStringList(KifuFormats::readableSuffixes());
    obj[QStringLiteral("kifu_write_suffixes")] = QJsonArray::fromStringList(KifuFormats::writableSuffixes());
    // アプリの kifu.save が保存する拡張子（保存ダイアログと同じ表。局面だけの .sfen は含まない）
    QStringList saveSuffixes;
    for (const KifuFormats::SaveTarget& target : KifuFormats::saveTargets()) saveSuffixes.append(target.suffix);
    obj[QStringLiteral("kifu_save_suffixes")] = QJsonArray::fromStringList(saveSuffixes);
    obj[QStringLiteral("image_write_suffixes")] = QJsonArray::fromStringList(BoardImageRenderer::fileSuffixes());
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::listEngines(const QJsonObject& /*params*/)
{
    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("engines")] = EngineCatalog::toJson();
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::validateSfen(const QJsonObject& params)
{
    const QString sfen = params.value(QStringLiteral("sfen")).toString();
    QJsonObject obj = SfenValidationJson::toJson(SfenValidator::validate(sfen));
    obj[QStringLiteral("sfen")] = sfen;
    obj[QStringLiteral("ok")] = true;
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::validatePieces(const QJsonObject& params)
{
    const QString directory = params.value(QStringLiteral("directory")).toString();
    const CustomPiecePack::ValidationResult result = CustomPiecePack::validateDirectory(directory, true);
    CliOutput::printJson(CustomPiecePack::validationToJson(result));
    return 0;
}

int CliCommands::validateCourses(const QJsonObject& params)
{
    const QString directory = params.value(QStringLiteral("directory")).toString();
    const bool requireAllLanguages = params.value(QStringLiteral("require_all_languages")).toBool(false);
    const JosekiCourseParser::BatchValidationResult result =
        JosekiCourseParser::validateDirectoryOrCollection(directory, requireAllLanguages);
    CliOutput::printJson(JosekiCourseParser::validationToJson(result));
    return 0;
}

int CliCommands::convertKifu(const QJsonObject& params)
{

    // 形式の名前は表の選択肢で検査済み
    KifuConversionService::Request request;
    request.inputPath = params.value(QStringLiteral("input_path")).toString();
    request.text = params.value(QStringLiteral("text")).toString();
    const QString inputName = params.value(QStringLiteral("input_format")).toString();
    if (inputName != QLatin1String("auto")) request.inputFormat = KifuFormats::fromName(inputName);
    request.outputFormat = *KifuFormats::fromName(params.value(QStringLiteral("output_format")).toString());

    const QString outputPath = params.value(QStringLiteral("output_path")).toString();
    // ファイルに書くときは保存先の拡張子の文字コード（.kif・.ki2 は Shift_JIS）で作る
    if (!outputPath.isEmpty()) request.outputEncoding = KifuSaveFile::encodingForPath(outputPath);
    if (const std::optional<Failure> problem = outputPath.isEmpty() ? std::nullopt
            : OutputPath::check(outputPath, params.value(QStringLiteral("overwrite")).toBool(), QStringLiteral("--overwrite"))) {
        return CliOutput::fail(*problem);
    }
    // 書き出し先には既知の棋譜拡張子かつ output_format と一致する拡張子のみ許可する（M18）
    if (!outputPath.isEmpty()) {
        const QString suffix = QFileInfo(outputPath).suffix().toLower();
        if (!KifuFormats::writableSuffixes().contains(suffix)) {
            return CliOutput::fail(ErrorKind::InvalidArgument,
                                   QStringLiteral("Not a writable record file name: %1").arg(outputPath));
        }
        if (suffix == QLatin1String("sfen")) {
            if (request.outputFormat != KifuFormat::Sfen) {
                return CliOutput::fail(ErrorKind::InvalidArgument,
                                       QStringLiteral("The extension of %1 means sfen, but the output format is %2")
                                           .arg(outputPath, KifuFormats::name(request.outputFormat)));
            }
        } else if (KifuSaveFile::saveFormatForPath(outputPath) != request.outputFormat) {
            return CliOutput::fail(ErrorKind::InvalidArgument,
                                   QStringLiteral("The extension of %1 means %2, but the output format is %3")
                                       .arg(outputPath, KifuFormats::name(KifuSaveFile::saveFormatForPath(outputPath)),
                                            KifuFormats::name(request.outputFormat)));
        }
    }

    const KifuConversionService::Result result = KifuConversionService::convert(request);
    if (!result.ok) return CliOutput::fail(result.failure);

    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("input_format")] = KifuFormats::name(result.inputFormat);
    obj[QStringLiteral("output_format")] = KifuFormats::name(request.outputFormat);
    obj[QStringLiteral("initial_sfen")] = result.initialSfen;
    obj[QStringLiteral("is_hirate")] = Handicaps::isHirate(result.initialSfen);
    obj[QStringLiteral("ply_count")] = static_cast<int>(result.usiMoves.size());
    obj[QStringLiteral("usi_moves")] = QJsonArray::fromStringList(result.usiMoves);
    obj[QStringLiteral("sfens")] = QJsonArray::fromStringList(result.sfens);
    obj[QStringLiteral("moves")] = RecordJson::moves(result.mainline);
    RecordJson::addOpening(obj, result.mainline.openingComment, result.mainline.openingBookmark);
    obj[QStringLiteral("game_info")] = gameInfoToJson(result.gameInfo);
    obj[QStringLiteral("has_branches")] = result.hasBranches;
    obj[QStringLiteral("variations_dropped")] = result.loss.variations;
    obj[QStringLiteral("lost")] = RecordJson::lost(result.loss);
    obj[QStringLiteral("warnings")] = QJsonArray::fromStringList(result.warnings);
    obj[QStringLiteral("line_count")] = static_cast<int>(result.lines.size());

    if (outputPath.isEmpty()) {
        obj[QStringLiteral("text")] = result.lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
    } else {
        QString error;
        if (!KifuSaveFile::writeLines(outputPath, result.lines, request.outputFormat, request.outputEncoding, &error)) {
            return CliOutput::fail(ErrorKind::FileError, error);
        }
        obj[QStringLiteral("output_path")] = outputPath;
    }
    CliOutput::printJson(obj);
    return 0;
}

int CliCommands::renderBoard(const QJsonObject& params)
{

    const QString outputPath = params.value(QStringLiteral("output_path")).toString();
    if (const std::optional<Failure> problem =
            OutputPath::check(outputPath, params.value(QStringLiteral("overwrite")).toBool(), QStringLiteral("--overwrite"))) {
        return CliOutput::fail(*problem);
    }
    const QString suffix = QFileInfo(outputPath).suffix().toLower();
    if (!BoardImageRenderer::fileSuffixes().contains(suffix)) {
        return CliOutput::fail(ErrorKind::InvalidArgument,
                               QStringLiteral("Unsupported image extension for %1 (supported: %2)")
                                   .arg(outputPath, BoardImageRenderer::fileSuffixes().join(QStringLiteral(", "))));
    }

    BoardImageRenderer::Options options;
    options.squareSize = params.value(QStringLiteral("square_size")).toInt();
    options.flip = params.value(QStringLiteral("flip")).toBool();
    options.lastMoveUsi = params.value(QStringLiteral("last_move")).toString();
    options.blackName = params.value(QStringLiteral("black_name")).toString();
    options.whiteName = params.value(QStringLiteral("white_name")).toString();

    // 「手番」などの表示・段の表記（一〜九／a〜i）・書体を、GUI と同じ表示言語と棋譜表記の設定に合わせる。
    // ほかのコマンドの出力（JSON・棋譜の形式）は言語に依存させないため、盤面描画のときだけ適用する。
    const ApplicationTranslations translations;
    ApplicationFonts::initialize(AppSettings::uiFontFamily(), translations.language());

    QSize size;
    Failure failure;
    if (!BoardImageRenderer::renderToFile(params.value(QStringLiteral("sfen")).toString(), outputPath, options, &failure, &size)) {
        return CliOutput::fail(failure);
    }
    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("output_path")] = outputPath;
    obj[QStringLiteral("width")] = size.width();
    obj[QStringLiteral("height")] = size.height();
    CliOutput::printJson(obj);
    return 0;
}
