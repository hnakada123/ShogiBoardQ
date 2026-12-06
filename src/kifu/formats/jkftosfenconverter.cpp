/// @file jkftosfenconverter.cpp
/// @brief JKF形式棋譜コンバータクラスの実装
///
/// 指し手変換・初期局面構築は JkfCodec に委譲。
/// 本ファイルは JSON の解析・パーサ状態管理・オーケストレーションを担当する（ファイルは KifuLoadParser が読んで渡す）。

#include "jkftosfenconverter.h"
#include "sfenutils.h"
#include "jkfcodec.h"
#include "kiflinebuilder.h"
#include "shoginotation.h"
#include "terminalcodes.h"
#include "shogiposition.h"

#include <array>

#include <QJsonDocument>

namespace {
/// 手の color（0 が先手、1 が後手）。書いていなければ nullopt、読めない値は警告して nullopt（手番と比べない）
std::optional<Turn> writtenSide(const QJsonObject& moveObject, int plyNumber, ParseReport& report)
{
    const QJsonValue colorValue = moveObject.value(QStringLiteral("color"));
    if (colorValue.isUndefined()) return std::nullopt;
    if (!colorValue.isDouble()) {
        report.warn(QStringLiteral("JKF: move %1 has invalid color type; it is ignored").arg(plyNumber));
        return std::nullopt;
    }
    const int color = colorValue.toInt(-1);
    if (color != 0 && color != 1) {
        report.warn(QStringLiteral("JKF: move %1 has out-of-range color %2; it is ignored").arg(plyNumber).arg(color));
        return std::nullopt;
    }
    return color == 0 ? Turn::Black : Turn::White;
}

/// 読んだ手順の途中にある分岐（forks）。分岐の手を指す前の両者の累計時間を引き継ぐ
struct JkfFork {
    int ply = 1;
    QJsonArray moves;
    std::array<qint64, 2> totals{0, 0};
};

/// 1本の手順を読む。途中の分岐は forks に集め、手順を読み終えてから足す。形式が壊れていれば false
bool readJkfLine(const QJsonArray& moves, bool isMainline, KifLineBuilder& builder, QList<JkfFork>& forks,
                 ParseReport& report)
{
    for (const auto& value : moves) {
        if (report.isCanceled()) return false;
        if (!value.isObject()) {
            report.fail(QStringLiteral("JKF: move entry must be an object"));
            return false;
        }
        const QJsonObject obj = value.toObject();
        if (obj.contains(QStringLiteral("forks")) && !obj[QStringLiteral("forks")].isArray()) {
            report.fail(QStringLiteral("JKF: forks must be an array"));
            return false;
        }
        const int ply = builder.nextPly();
        const QJsonArray forkArrays = obj[QStringLiteral("forks")].toArray();
        for (const auto& fork : forkArrays) {
            if (!fork.isArray()) {
                report.fail(QStringLiteral("JKF: fork must be an array of moves"));
                return false;
            }
            if (!report.takeVariation()) return false;
            forks.append(JkfFork{ply, fork.toArray(), builder.totals()});
        }

        const QString comment = JkfCodec::extractCommentsFromMoveObj(obj);
        const bool hasTime = obj.contains(QStringLiteral("time"));
        const JkfCodec::Time time = JkfCodec::timeOf(obj[QStringLiteral("time")].toObject());
        if (obj.contains(QStringLiteral("special"))) {
            const Turn side = builder.sideToMove();
            const QString special = obj[QStringLiteral("special")].toString();
            TerminalType terminal = TerminalCodes::fromCsaSpecial(special, side);
            if (terminal == TerminalType::None) terminal = TerminalTypes::fromWord(special);
            if (terminal == TerminalType::None)
                terminal = special.trimmed().isEmpty() ? TerminalType::Error : TerminalType::Custom;
            builder.addTerminal(terminal, side,
                                hasTime ? builder.timeFor(side, time.elapsedMs, time.totalMs) : KifLineBuilder::zeroTime(), special);
            if (!comment.isEmpty()) builder.appendComment(comment);
            break;
        }
        if (!obj.contains(QStringLiteral("move"))) {
            // 手のない項目は、本譜の最初の項目（開始局面のコメント）だけ読む
            if (isMainline && builder.line().entries.isEmpty() && !comment.isEmpty()) builder.appendComment(comment);
            continue;
        }

        const QJsonObject moveObject = obj[QStringLiteral("move")].toObject();
        const std::optional<UsiMove> move = JkfCodec::toUsiMove(moveObject);
        // 読めない手・指せない手は、その手の手前で手順を打ち切る（全形式で同じ）
        if (!move) {
            if (!report.rejectMove(ply, QStringLiteral("JKF: invalid move at ply %1").arg(ply))) return false;
            builder.stop();
            break;
        }
        // 書かれた color と piece（成る前の駒）が局面と違う手は読まない（全形式で同じ）
        WrittenMove written;
        written.side = writtenSide(moveObject, ply, report);
        written.piece = ShogiNotation::pieceFromCsaCode(moveObject[QStringLiteral("piece")].toString());
        const RecordTime recordTime = hasTime ? builder.timeFor(builder.sideToMove(), time.elapsedMs, time.totalMs)
                                              : KifLineBuilder::zeroTime();
        if (!builder.addMove(*move, recordTime, JkfCodec::notesOf(moveObject), written)) {
            if (report.isCanceled()) return false;
            if (!report.rejectMove(ply, builder.cannotRestore(QStringLiteral("JKF"), ply)))
                return false;
            builder.stop();
            break;
        }
        builder.warnIrregularity(report, QStringLiteral("JKF"), ply);
        if (!comment.isEmpty()) builder.appendComment(comment);
    }
    return true;
}

/// 手順の分岐を書かれた順（DFS 前順）に明示スタックで足す（再帰しない）
bool addJkfForks(KifParseResult& out, int rootParent, const QList<JkfFork>& initialForks, ParseReport& report)
{
    struct PendingFork {
        int parent = -1;
        JkfFork fork;
    };
    QList<PendingFork> stack;
    stack.reserve(initialForks.size());
    for (qsizetype i = initialForks.size() - 1; i >= 0; --i)
        stack.append(PendingFork{rootParent, initialForks.at(i)});

    while (!stack.isEmpty()) {
        if (report.isCanceled()) return false;
        const PendingFork current = stack.takeLast();
        const auto from = out.branchPoint(current.parent, current.fork.ply);
        const std::optional<Position> start = from ? from->position : std::nullopt;
        if (!start) {
            report.fail(QStringLiteral("JKF: invalid fork at ply %1").arg(current.fork.ply));
            return false;
        }
        KifLineBuilder builder(*start, current.fork.ply, from->previousMove, KifLineBuilder::LineKind::Variation,
                               report.context());
        builder.setTotals(current.fork.totals);
        QList<JkfFork> nested;
        if (!readJkfLine(current.fork.moves, false, builder, nested, report)) return false;
        out.addVariation(*from, builder.take());
        const int addedIndex = static_cast<int>(out.variations.size()) - 1;
        for (qsizetype i = nested.size() - 1; i >= 0; --i)
            stack.append(PendingFork{addedIndex, nested.at(i)});
    }
    return true;
}
} // namespace

// ========== 解析 ==========

KifuParseOutcome JkfToSfenConverter::parse(QStringView text, const ParseOptions& options)
{
    KifuParseOutcome outcome;
    ParseReport report(options);
    QJsonObject root;
    QString jsonError;
    if (!parseJson(text.toUtf8(), root, &jsonError)) {
        outcome.warning = jsonError;
        return outcome;
    }
    const QString initial = buildInitialSfen(root, &outcome.startKind);
    const std::optional<Position> start = Position::fromSfen(initial);
    if (!start) {
        outcome.warning = QStringLiteral("JKF: invalid initial position");
        return outcome;
    }
    if (!readRecord(root[QStringLiteral("moves")].toArray(), *start, outcome.record, report)) {
        outcome.record = {};
        outcome.warning = report.warnings();
        return outcome;
    }
    outcome.success = true;
    outcome.gameInfo = gameInfoFromRoot(root);
    outcome.warning = report.warnings();
    return outcome;
}

QList<KifGameInfoItem> JkfToSfenConverter::gameInfoFromRoot(const QJsonObject& root)
{
    QList<KifGameInfoItem> ordered;
    if (!root.contains(QStringLiteral("header"))) return ordered;

    const QJsonObject header = root[QStringLiteral("header")].toObject();
    const QStringList keys = header.keys();
    for (const QString& key : std::as_const(keys)) ordered.append({key, header[key].toString()});
    return ordered;
}

// ========== private ヘルパ ==========

bool JkfToSfenConverter::parseJson(const QByteArray& rawData, QJsonObject& root, QString* warn)
{
    // UTF-8 の BOM は JSON の解析前に除く
    const QByteArray data = rawData.startsWith("\xEF\xBB\xBF") ? rawData.mid(3) : rawData;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        if (warn) *warn = QStringLiteral("JSON parse error: %1").arg(parseError.errorString());
        return false;
    }

    if (!doc.isObject()) {
        if (warn) *warn = QStringLiteral("JKF root is not an object");
        return false;
    }

    root = doc.object();
    if (!root.value(QStringLiteral("moves")).isArray()) {
        if (warn) *warn = QStringLiteral("JKF: 'moves' must be an array");
        return false;
    }
    return true;
}

QString JkfToSfenConverter::buildInitialSfen(const QJsonObject& root, StartKind* kind)
{
    if (!root.contains(QStringLiteral("initial"))) {
        if (kind) *kind = StartKind::Default;
        return SfenUtils::hirateSfen();
    }

    const QJsonObject initial = root[QStringLiteral("initial")].toObject();
    const QString preset = initial[QStringLiteral("preset")].toString();

    if (preset == QStringLiteral("OTHER")) {
        if (initial.contains(QStringLiteral("data"))) {
            if (kind) *kind = StartKind::Diagram;
            const QJsonObject data = initial[QStringLiteral("data")].toObject();
            return JkfCodec::buildSfenFromInitialData(data);
        }
        return {};
    }

    if (kind) *kind = StartKind::Handicap;
    // 知らない preset は開始局面が分からない（空文字列）
    return JkfCodec::presetToSfen(preset);
}

bool JkfToSfenConverter::readRecord(const QJsonArray& moves, const Position& start, KifParseResult& out,
                                    ParseReport& report)
{
    KifLineBuilder builder(start, 1, std::nullopt, KifLineBuilder::LineKind::Mainline, report.context());
    QList<JkfFork> forks;
    if (!readJkfLine(moves, true, builder, forks, report)) return false;
    out.mainline = builder.take();
    return addJkfForks(out, -1, forks, report);
}
