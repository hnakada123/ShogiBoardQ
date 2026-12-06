#include "kifuloadparser.h"
#include "boundedfile.h"
#include "kifuformatregistry.h"
#include "kifutextdecoder.h"
#include "positionvalidator.h"
#include "sfenutils.h"
#include "shogiposition.h"

#include <QCoreApplication>
#include <QFileInfo>

namespace {
bool canceled(const CancelFlag& cancel) { return cancel && cancel->load(); }
}

QString KifuLoadParser::startPositionProblem(const QString& sfen)
{
    const std::optional<Position> position = Position::fromSfen(sfen);
    if (!position) return QCoreApplication::translate("KifuLoader", "局面を読めません");
    using Problem = PositionValidator::Problem;
    switch (PositionValidator::boardProblem(*position)) {
    case Problem::PieceCountOver:
        return QCoreApplication::translate("KifuLoader", "駒の数が上限を超えています（盤と持駒の合計）");
    case Problem::DuplicatedKing: return QCoreApplication::translate("KifuLoader", "同じ側の玉が2枚以上あります");
    case Problem::NoKing:
    case Problem::OpponentInCheck:
    case Problem::None: break;
    }
    return {};
}

KifuLoadResult KifuLoadParser::parseFile(const QString& path, std::optional<KifuFormat> requested, const CancelFlag& cancel)
{
    if (canceled(cancel)) {
        KifuLoadResult result;
        result.filePath = path;
        return result;
    }
    QString text;
    QString warning;
    // 文字コード（BOM・先頭の宣言・判別）は形式によらず KifuTextDecoder の1つの規則で決める
    if (!KifuTextDecoder::readAllTextAuto(path, text, nullptr, &warning)) {
        KifuLoadResult result;
        result.filePath = path;
        result.warning = warning;
        result.error = QCoreApplication::translate("KifuLoader", "棋譜ファイルの読み込みに失敗しました: %1%2")
                           .arg(QFileInfo(path).fileName(), QLatin1Char('\n') + warning);
        return result;
    }
    // 形式の判別も、読んだ内容で行う（ファイルを読むのは1回）
    const KifuFormat format = requested ? *requested : KifuFormats::detectFile(path, text);
    KifuLoadResult result = parseContent(text, format, cancel, QFileInfo(path).fileName());
    result.filePath = path;
    if (!warning.isEmpty()) result.warning.prepend(warning);
    return result;
}

KifuLoadResult KifuLoadParser::parseContent(const QString& content, KifuFormat format, const CancelFlag& cancel,
                                            const QString& sourceName)
{
    KifuLoadResult result;
    result.format = format;
    if (canceled(cancel)) return result;

    ParseContext context;
    context.cancel = cancel;
    ParseOptions options;
    options.context = &context;
    KifuParseOutcome outcome = KifuFormatRegistry::codecFor(format).parser(content, options);
    if (context.isCanceled()) return result;
    if (context.budgetExhausted) {
        result.error = QCoreApplication::translate("KifuLoader", "棋譜の手数が多すぎます（上限は%1手です）。")
                           .arg(ParseContext::kMaxMoves);
        return result;
    }
    result.success = outcome.success;
    result.startKind = outcome.startKind;
    result.positionOnly = outcome.positionOnly;
    result.warning = outcome.warning;
    result.gameInfo = outcome.gameInfo;
    result.record = std::move(outcome.record);
    if (!result.success) {
        const QString detail = result.warning.isEmpty() ? QString() : QLatin1Char('\n') + result.warning;
        if (format == KifuFormat::Bod) {
            result.error = QCoreApplication::translate("KifuLoader", "BOD形式の解析に失敗しました。%1").arg(result.warning);
        } else {
            result.error = sourceName.isEmpty()
                ? QCoreApplication::translate("KifuLoader", "棋譜の読み込みに失敗しました。%1").arg(detail)
                : QCoreApplication::translate("KifuLoader", "棋譜ファイルの読み込みに失敗しました: %1%2").arg(sourceName, detail);
        }
        return result;
    }
    if (canceled(cancel)) return result;
    // 開始局面を書いた棋譜は0手でも開く。指し手も終局も開始局面の指定もない入力（形式を判別できずに KIF として
    // 読んだ文など）は、空の棋譜にせず読めなかったことにする。JKF は initial を省けば平手と決まっている
    const RecordLine& mainline = result.record.mainline;
    const bool hasMoves = !mainline.usiMoves().isEmpty() || mainline.endsWithTerminal();
    if (!result.positionOnly && result.startKind == StartKind::Default && !hasMoves && format != KifuFormat::Jkf) {
        result.success = false;
        result.error = sourceName.isEmpty()
            ? QCoreApplication::translate("KifuLoader", "棋譜から指し手を取得できませんでした。")
            : QCoreApplication::translate("KifuLoader", "読み込み失敗 %1 から指し手を取得できませんでした。").arg(sourceName);
        return result;
    }
    if (result.record.mainline.startSfen.isEmpty()) result.record.mainline.startSfen = SfenUtils::hirateSfen();
    // 開始局面は盤と持駒として成り立つものだけを受け付ける（GUI・CLI・自動化 API で同じ規則。startPositionProblem）
    if (const QString reason = startPositionProblem(result.record.mainline.startSfen); !reason.isEmpty()) {
        result.success = false;
        result.error = sourceName.isEmpty()
            ? QCoreApplication::translate("KifuLoader", "棋譜の開始局面が不正です: %1").arg(reason)
            : QCoreApplication::translate("KifuLoader", "棋譜ファイルの開始局面が不正です: %1\n%2").arg(sourceName, reason);
    }
    return result;
}

KifuLoadResult KifuLoadParser::parseText(const QString& content, const CancelFlag& cancel)
{
    KifuLoadResult result;
    if (canceled(cancel)) return result;
    if (content.size() > BoundedFile::kMaxKifuBytes) {
        result.error = BoundedFile::describe(BoundedFile::Result::TooLarge, QStringLiteral("clipboard"),
                                             BoundedFile::kMaxKifuBytes);
        return result;
    }
    if (content.trimmed().isEmpty()) {
        result.error = QCoreApplication::translate("KifuLoader", "貼り付けるテキストが空です。");
        return result;
    }
    return parseContent(content, KifuFormats::detect(content), cancel);
}
