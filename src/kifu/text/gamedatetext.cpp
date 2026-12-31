/// @file gamedatetext.cpp
/// @brief 対局情報の日付・日時の読み取りの実装

#include "gamedatetext.h"

#include <QRegularExpression>

namespace GameDateText {
namespace {

QString twoDigits(const QString& number)
{
    return number.rightJustified(2, QLatin1Char('0'));
}

} // namespace

std::optional<Parsed> parse(const QString& text)
{
    static const QRegularExpression dateRe(
        QStringLiteral("(\\d{4})\\s*[年/.\\-]\\s*(\\d{1,2})\\s*[月/.\\-]\\s*(\\d{1,2})"));
    static const QRegularExpression timeRe(QStringLiteral("^\\D*(\\d{1,2})[時:](\\d{1,2})[分:](\\d{1,2})"));

    const QRegularExpressionMatch date = dateRe.match(text);
    if (!date.hasMatch()) return std::nullopt;
    Parsed parsed{date.captured(1), twoDigits(date.captured(2)), twoDigits(date.captured(3)), {}};
    const QRegularExpressionMatch time = timeRe.match(text.mid(date.capturedEnd()));
    if (time.hasMatch()) {
        parsed.time = QStringLiteral("%1:%2:%3").arg(twoDigits(time.captured(1)), twoDigits(time.captured(2)),
                                                     twoDigits(time.captured(3)));
    }
    return parsed;
}

QString isoDate(const QString& text)
{
    const std::optional<Parsed> parsed = parse(text);
    return parsed ? QStringLiteral("%1-%2-%3").arg(parsed->year, parsed->month, parsed->day) : QString();
}

} // namespace GameDateText
