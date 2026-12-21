/// @file notationstyle.cpp
/// @brief 表示言語と棋譜の表記の設定の実装

#include "notationstyle.h"

#include "shoginotation.h"

#include <QLocale>

namespace NotationStyle {

namespace {
// 表示用の設定はメインスレッドで起動時に決める（configure を呼ぶのは起動時の ApplicationTranslations だけで、
// 表記の設定の変更は再起動で反映する。revision が変わるのはテストの中だけ）
Options current;
int currentRevision = 0;
} // namespace

QString resolveLanguage(const QString& setting, const QString& systemLocale)
{
    const QString requested = setting == QStringLiteral("system") ? systemLocale : setting;
    const QLocale locale(requested);
    if (locale.language() == QLocale::Japanese) return QStringLiteral("ja_JP");
    if (locale.language() == QLocale::Chinese)
        return locale.script() == QLocale::TraditionalHanScript ? QStringLiteral("zh_TW") : QStringLiteral("zh_CN");
    return QStringLiteral("en");
}

void configure(const QString& language, const QString& notation, bool alwaysOrigin)
{
    const bool followsLanguage = notation != QStringLiteral("japanese") && notation != QStringLiteral("western");
    if (notation == QStringLiteral("western") || (followsLanguage && language == QStringLiteral("en")))
        current.notation = Notation::Western;
    else if (followsLanguage && language == QStringLiteral("zh_CN"))
        current.notation = Notation::SimplifiedChinese;
    else if (followsLanguage && language == QStringLiteral("zh_TW"))
        current.notation = Notation::TraditionalChinese;
    else
        current.notation = Notation::Japanese;
    current.alwaysOrigin = alwaysOrigin;
    ++currentRevision;
}

Options options()
{
    return current;
}

int revision()
{
    return currentRevision;
}

QString rankLabel(int rank)
{
    if (rank < 1 || rank > 9) return {};
    return current.notation == Notation::Western ? QString(QChar('a' + rank - 1))
                                                 : ShogiNotation::rankKanji(rank);
}

} // namespace NotationStyle
