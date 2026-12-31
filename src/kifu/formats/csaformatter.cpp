/// @file csaformatter.cpp
/// @brief CSA形式の文字列生成ヘルパ関数の実装

#include "csaformatter.h"
#include "gamedatetext.h"
#include "kifuexportcommon.h"
#include "timecontroltext.h"
#include "gameinfokeys.h"

#include <QRegularExpression>

// ========================================
// CsaFormatter namespace
// ========================================

namespace CsaFormatter {

QString timeToken(const RecordTime& time)
{
    if (!time.valid) return QStringLiteral("T0");
    const qint64 seconds = time.elapsedMs / 1000;
    const qint64 millis = time.elapsedMs % 1000;
    if (millis == 0) return QStringLiteral("T%1").arg(seconds);
    return QStringLiteral("T%1.%2").arg(seconds).arg(millis, 3, 10, QLatin1Char('0'));
}

QString convertToCsaDateTime(const QString& dateTimeStr)
{
    // すでに CSA の書式なら、時刻の書き方も含めてそのまま使う
    if (dateTimeStr.indexOf(QLatin1Char('/')) == 4) return dateTimeStr;
    const std::optional<GameDateText::Parsed> parsed = GameDateText::parse(dateTimeStr);
    if (!parsed) return dateTimeStr;
    const QString date = QStringLiteral("%1/%2/%3").arg(parsed->year, parsed->month, parsed->day);
    return parsed->time.isEmpty() ? date : date + QLatin1Char(' ') + parsed->time;
}

namespace {

/// 持ち時間の決まりを CSA の $TIME の値（"秒+秒読み+加算"）にする
QString csaTimeValue(const TimeControlSide& side)
{
    return QStringLiteral("%1+%2+%3").arg(side.mainMs / 1000).arg(side.byoyomiMs / 1000).arg(side.incrementMs / 1000);
}

} // namespace

QString convertToCsaTime(const QString& timeStr)
{
    // このアプリの書式（"mm:ss"・"mm:ss+秒読み"・"mm:ss+加算秒秒加算"）は TimeControlText で読む
    if (const std::optional<TimeControlSide> side = TimeControlText::parseSide(timeStr))
        return QStringLiteral("$TIME:") + csaTimeValue(*side);

    // 既にV3.0形式: "秒+秒読み+フィッシャー"
    static const QRegularExpression reV30(
        QStringLiteral("^(\\d+(?:\\.\\d+)?)\\+(\\d+(?:\\.\\d+)?)\\+(\\d+(?:\\.\\d+)?)$"));
    if (reV30.match(timeStr).hasMatch()) return QStringLiteral("$TIME:%1").arg(timeStr);

    // ほかのソフトの書式: "○分" や "○分○秒"（大きすぎる値は加算・乗算前に上限で止める）
    constexpr qint64 kMaxCsaMinutes = 60'000'000LL;
    constexpr qint64 kMaxCsaSeconds = 365LL * 24 * 60 * 60;
    static const QRegularExpression reMinSec(QStringLiteral("(\\d+)分(?:(\\d+)秒)?"));
    if (const QRegularExpressionMatch m = reMinSec.match(timeStr); m.hasMatch()) {
        bool minOk = false;
        const qint64 rawMin = m.captured(1).toLongLong(&minOk);
        const qint64 minutes = minOk ? qBound(qint64(0), rawMin, kMaxCsaMinutes) : kMaxCsaMinutes;
        qint64 seconds = 0;
        if (!m.captured(2).isEmpty()) {
            bool secOk = false;
            const qint64 rawSec = m.captured(2).toLongLong(&secOk);
            seconds = secOk ? qBound(qint64(0), rawSec, kMaxCsaSeconds) : kMaxCsaSeconds;
        }
        return QStringLiteral("$TIME:%1+0+0").arg(minutes * 60 + seconds);
    }

    // 秒読みだけ: "○秒"
    static const QRegularExpression reSec(QStringLiteral("(\\d+)秒"));
    if (const QRegularExpressionMatch m = reSec.match(timeStr); m.hasMatch()) {
        bool secOk = false;
        const qint64 rawSec = m.captured(1).toLongLong(&secOk);
        const qint64 seconds = secOk ? qBound(qint64(0), rawSec, kMaxCsaSeconds) : kMaxCsaSeconds;
        return QStringLiteral("$TIME:0+%1+0").arg(seconds);
    }

    // 既知の書式でない値はそのまま残すので、1行にしてから書く（改行が残ると別の CSA の行になる。セキュリティ監査 V13）
    return QStringLiteral("$TIME_LIMIT:%1").arg(KifuExportCommon::singleLine(timeStr));
}

QStringList convertToCsaTimeLines(const QString& timeStr)
{
    const std::optional<TimeControlText::Parsed> parsed = TimeControlText::parse(timeStr);
    // 時間制限のない対局（「無制限」）は $TIME を書かずに表す
    if (parsed && parsed->unlimited) return {};
    // 先後で違う持ち時間（"先手 mm:ss+秒 / 後手 mm:ss+秒"、駒落ちは下手・上手）は CSA V3.0 の $TIME+ と $TIME- に分ける
    if (parsed && parsed->perSide) {
        return {QStringLiteral("$TIME+:") + csaTimeValue(parsed->timeControl.black),
                QStringLiteral("$TIME-:") + csaTimeValue(parsed->timeControl.white)};
    }
    return {convertToCsaTime(timeStr)};
}

QString timeLimitToTimeControl(const QString& value)
{
    static const QRegularExpression re(QStringLiteral("^(\\d+):(\\d{2})(?:\\+(\\d+))?$"));
    const QRegularExpressionMatch m = re.match(value.trimmed());
    if (!m.hasMatch() || m.captured(2).toInt() >= 60) return value;
    TimeControlSide side;
    // 桁の多い値は上限で止める（桁あふれさせない。セキュリティ監査 V22）
    constexpr qint64 kMaxHours = 1'000'000;
    constexpr qint64 kMaxByoyomiSeconds = 365LL * 24 * 60 * 60;
    side.mainMs = (qMin(m.captured(1).toLongLong(), kMaxHours) * 60 + m.captured(2).toLongLong()) * 60 * 1000;
    side.byoyomiMs = qMin(m.captured(3).toLongLong(), kMaxByoyomiSeconds) * 1000;
    return TimeControlText::format(side);
}

namespace {

struct CsaInfoKey {
    const char* csa;
    const QString& gameInfo;
};

// 読むときは語の最初の行、書くときは項目名の最初の行を使う（後ろの行は別名）
const CsaInfoKey kInfoKeys[] = {
    {"EVENT", GameInfoKeys::kEvent},
    {"SITE", GameInfoKeys::kSite},
    {"START_TIME", GameInfoKeys::kStartDateTime},
    {"END_TIME", GameInfoKeys::kEndDateTime},
    {"TIME_LIMIT", GameInfoKeys::kTimeControl},
    {"TIME", GameInfoKeys::kCsaTime},
    {"TIME+", GameInfoKeys::kCsaBlackTime},
    {"TIME-", GameInfoKeys::kCsaWhiteTime},
    {"MAX_MOVES", GameInfoKeys::kMaxMoves},
    {"SMAX_MOVES", GameInfoKeys::kMaxMoves},
    {"JISHOGI", GameInfoKeys::kJishogiPoints},
    {"JISHOGI_POINTS", GameInfoKeys::kJishogiPoints},
    {"JISHOGI_POINT", GameInfoKeys::kJishogiPoints},
    {"JISHOGI", GameInfoKeys::kJishogi},
    {"OPENING", GameInfoKeys::kOpening},
    {"NOTE", GameInfoKeys::kNote},
};

} // namespace

QString gameInfoKeyFromCsa(const QString& csaKey)
{
    for (const auto& entry : kInfoKeys) {
        if (csaKey == QLatin1String(entry.csa)) return entry.gameInfo;
    }
    return {};
}

QString csaKeyFromGameInfo(const QString& gameInfoKey)
{
    for (const auto& entry : kInfoKeys) {
        if (gameInfoKey == entry.gameInfo) return QString::fromLatin1(entry.csa);
    }
    return {};
}

QString escapeNote(const QString& note)
{
    QString value = note;
    value.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    value.replace(QStringLiteral("\n"), QStringLiteral("\\n"));
    return value;
}

QString unescapeNote(const QString& value)
{
    QString decoded;
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value.at(i) == QLatin1Char('\\') && i + 1 < value.size()) {
            if (value.at(i + 1) == QLatin1Char('n')) { decoded += QLatin1Char('\n'); ++i; continue; }
            if (value.at(i + 1) == QLatin1Char('\\')) { decoded += QLatin1Char('\\'); ++i; continue; }
        }
        decoded += value.at(i);
    }
    return decoded;
}

} // namespace CsaFormatter
