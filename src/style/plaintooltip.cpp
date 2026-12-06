/// @file plaintooltip.cpp
/// @brief 外から来た文字列を、文字のまま出すツールチップの実装

#include "plaintooltip.h"

#include <QTextDocument>

namespace {
constexpr qsizetype kMaxToolTipChars = 2000;

QString clipForToolTip(const QString& text, qsizetype limit)
{
    if (limit <= 0) return {};
    if (text.size() <= limit) return text;
    qsizetype end = limit;
    if (text.at(end - 1).isHighSurrogate()) --end;
    return text.left(end) + QChar(u'…');
}
} // namespace

QString plainToolTip(const QString& text)
{
    return plainToolTip(QStringList{text});
}

QString plainToolTip(const QStringList& sections)
{
    QStringList escaped;
    qsizetype remaining = kMaxToolTipChars;
    for (const QString& section : sections) {
        if (section.isEmpty() || remaining <= 0) continue;
        const QString clipped = clipForToolTip(section, remaining);
        escaped.append(clipped.toHtmlEscaped());
        remaining -= section.size() > remaining ? remaining : section.size();
    }
    if (escaped.isEmpty()) return {};
    // <qt> で必ず HTML として読ませ（タグの無い文字はそのまま出る）、空白と改行は pre-wrap で残す
    return QStringLiteral("<qt style='white-space:pre-wrap'>%1</qt>").arg(escaped.join(QStringLiteral("<hr/>")));
}

QString shownToolTipText(const QString& toolTip)
{
    if (!Qt::mightBeRichText(toolTip)) return toolTip;
    QTextDocument document;
    document.setHtml(toolTip);
    return document.toPlainText();
}
