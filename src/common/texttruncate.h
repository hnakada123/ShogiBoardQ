#ifndef TEXTTRUNCATE_H
#define TEXTTRUNCATE_H

/// @file texttruncate.h
/// @brief UTF-16 サロゲートペアを分断しない文字列切り詰めユーティリティ

#include <QChar>
#include <QString>
#include <QStringView>

namespace TextTruncate {

/// maxChars 文字以内に収めつつ、末尾で UTF-16 上位サロゲートを分断しない安全な長さを返す
inline qsizetype safePrefixLength(QStringView text, qsizetype maxChars)
{
    if (maxChars <= 0) return 0;
    if (text.size() <= maxChars) return text.size();
    qsizetype len = maxChars;
    if (len > 0 && text.at(len - 1).isHighSurrogate()) {
        --len;
    }
    return len;
}

/// maxChars 文字以内に切り詰めた文字列を返す（上限以下ならそのまま返す）
inline QString truncate(const QString& text, qsizetype maxChars)
{
    if (maxChars <= 0) return QString();
    if (text.size() <= maxChars) return text;
    return text.left(safePrefixLength(text, maxChars));
}

/// maxChars 文字を超える場合に安全な位置で切り詰め、末尾に省略記号を付けて返す
inline QString truncateWithEllipsis(const QString& text, qsizetype maxChars, QChar ellipsis = QChar(u'…'))
{
    if (maxChars <= 0) return QString();
    if (text.size() <= maxChars) return text;
    return text.left(safePrefixLength(text, maxChars)) + ellipsis;
}

} // namespace TextTruncate

#endif // TEXTTRUNCATE_H
