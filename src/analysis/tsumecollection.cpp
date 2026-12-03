#include "tsumecollection.h"
#include "enginemovevalidator.h"
#include "positioncollectionfile.h"
#include "positionvalidator.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

// Q_INIT_RESOURCE は名前空間の外で宣言し、静的ライブラリからもリソースをリンクする。
// 公開した版ごとの監査記録（20260926版・20261001版・15〜31手詰の20261127版・33〜41手詰の20261203版）を同梱する。
static const QList<QJsonObject>& trustedCollectionReports()
{
    static const QList<QJsonObject> reports = []() {
        Q_INIT_RESOURCE(tsumeshogi);
        QList<QJsonObject> loaded;
        for (const auto* name : {"validated-collections-20260926.json",
                                 "validated-collections-20261001.json",
                                 "validated-collections-20261127.json",
                                 "validated-collections-20261203.json"}) {
            QFile file(QStringLiteral(":/tsumeshogi/") + QLatin1String(name));
            if (file.open(QIODevice::ReadOnly)) loaded.append(QJsonDocument::fromJson(file.readAll()).object());
        }
        return loaded;
    }();
    return reports;
}

/// 監査記録 report に、内容のハッシュ hash が一致するファイルがあれば、その詰み手数を返す（なければ0）
static int verifiedMateLengthIn(const QJsonObject& report, const QString& hash,
                                const TsumeCollection::Result& parsed)
{
    const QJsonArray files = report.value(QStringLiteral("files")).toArray();
    for (const auto& entry : files) {
        const auto file = entry.toObject();
        if (file.value(QStringLiteral("sha256")).toString() != hash) continue;
        const int count = file.value(QStringLiteral("positions")).toInt();
        const int plies = file.value(QStringLiteral("target_plies")).toInt();
        if (count != parsed.problems.size() || plies < 1 || plies % 2 != 1
            || file.value(QStringLiteral("unique_positions")).toInt() != count
            || file.value(QStringLiteral("legal_mate_lines")).toInt() != count
            || file.value(QStringLiteral("shortest_mate_exact_target")).toInt() != count
            || file.value(QStringLiteral("positions_with_removable_piece")).toInt(-1) != 0
            || file.value(QStringLiteral("inconclusive_positions")).toInt(-1) != 0) {
            return 0;
        }
        for (const auto& problem : parsed.problems) {
            if (problem.referenceMoves.size() != plies) return 0;
        }
        return plies;
    }
    return 0;
}

/// 同梱監査レポートが信頼できるスキーマ（v2 の schema_version/certification_level または既存 v1 形式）を満たすか
static bool isTrustedReportSchema(const QJsonObject& report)
{
    if (report.value(QStringLiteral("method")).toString()
        != QStringLiteral("all_single_piece_removals_to_defender_hand")) {
        return false;
    }
    if (report.contains(QStringLiteral("schema_version"))) {
        const int version = report.value(QStringLiteral("schema_version")).toInt();
        const QString level = report.value(QStringLiteral("certification_level")).toString();
        return version >= 2 && (level == QStringLiteral("strict_min_length") || level == QStringLiteral("hayanagi_shortest"));
    }
    // 既存 3 JSON（schema_version 導入前）の後方互換判定
    const bool isHayanagiReport =
        report.value(QStringLiteral("independent_shortest_search")).toString()
            == QStringLiteral("Hayanagi TsumeSearch with a fresh table per SFEN")
        && report.value(QStringLiteral("allow_final_move_alternatives")).toBool();
    const bool isStrictMinLengthReport =
        report.value(QStringLiteral("engine")).toString()
            == QStringLiteral("KomoringHeights (MinLength, go mate infinite natural completion)")
        && !report.value(QStringLiteral("allow_final_move_alternatives")).toBool()
        && report.value(QStringLiteral("require_no_surplus")).toBool();
    return isHayanagiReport || isStrictMinLengthReport;
}

int TsumeCollection::verifiedMateLength(const QByteArray& contents, const Result& parsed)
{
    if (parsed.problems.isEmpty() || !parsed.invalidLines.isEmpty()
        || parsed.positionIds.size() != parsed.problems.size()) {
        return 0;
    }
    // 隣接するJSONやファイル名を根拠にしない。同梱した監査記録だけを信頼する。
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(contents, QCryptographicHash::Sha256).toHex());
    for (const auto& report : trustedCollectionReports()) {
        if (!isTrustedReportSchema(report)) continue;
        const int plies = verifiedMateLengthIn(report, hash, parsed);
        if (plies > 0) return plies;
    }
    return 0;
}

QString TsumeCollection::positionId(const QString& sfen)
{
    const std::optional<Position> position = Position::fromSfen(sfen);
    if (!position || PositionValidator::boardProblem(*position) != PositionValidator::Problem::None) return {};
    return position->positionKey();
}

bool TsumeCollection::validMateLine(const QString& sfen, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() % 2 != 1) return false;
    std::optional<Position> position = Position::fromSfen(sfen);
    if (!position || PositionValidator::boardProblem(*position) != PositionValidator::Problem::None) return false;
    const Turn attacker = position->sideToMove();
    for (const QString& text : pv) {
        // 攻方の手はすべて王手で、どの手も合法手
        const bool attack = position->sideToMove() == attacker;
        const std::optional<UsiMove> move = UsiMove::parse(text);
        if (!move || !EngineMoveValidator::applyIfLegal(*position, *move)) return false;
        if (attack && !EngineMoveValidator::isInCheck(*position, position->sideToMove())) return false;
    }
    const EngineMoveValidator::Context end = EngineMoveValidator::load(*position);
    return EngineMoveValidator::checkCount(end) > 0 && EngineMoveValidator::legalMoveCount(end) == 0;
}

TsumeCollection::Result TsumeCollection::parse(const QString& text, const std::atomic_bool* cancel)
{
    Result result;
    const PositionCollectionFile::ParsedContents contents = PositionCollectionFile::parseWithPositions(text, cancel);
    result.invalidLines = contents.invalidLines;
    result.unreadLines = contents.unreadLines;
    result.problems.reserve(contents.lines.size());
    result.positionIds.reserve(contents.lines.size());

    for (const auto& entry : contents.lines) {
        // 1 パス解析済みの Position をそのまま利用し、玉方（非手番側）の玉がある有効局面のみ採用する
        const bool hasDefenderKing = entry.position.sideToMove() == Turn::Black ? entry.whiteKing : entry.blackKing;
        if (entry.positionValid && !entry.resolvedSfen.isEmpty() && hasDefenderKing) {
            const QString id = entry.position.positionKey();
            result.positionIds.append(id);
            TsumeProblem problem{entry.resolvedSfen, entry.line.referenceMoves(), entry.line.lineNumber, id};
            problem.referenceMoveCount = entry.referenceMoveCount;
            result.problems.append(std::move(problem));
        } else {
            result.invalidLines.append(entry.line.lineNumber);
        }
    }
    std::sort(result.invalidLines.begin(), result.invalidLines.end());
    return result;
}
