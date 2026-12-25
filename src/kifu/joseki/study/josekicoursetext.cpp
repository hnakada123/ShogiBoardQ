/// @file josekicoursetext.cpp
/// @brief 定跡学習の教材の文の言語と、翻訳キーの引き方の実装

#include "josekicoursetext.h"

#include "applicationtranslations.h"

namespace JosekiCourseText {

QString currentLocaleCode()
{
    const QString language = ApplicationTranslations::configuredLanguage();
    if (language == QLatin1String("ja_JP")) return QStringLiteral("ja");
    if (language == QLatin1String("zh_CN")) return QStringLiteral("zh-CN");
    if (language == QLatin1String("zh_TW")) return QStringLiteral("zh-TW");
    return QStringLiteral("en");
}

QString translate(const Translations& translations, const QString& key, const QString& localeCode)
{
    if (key.isEmpty()) return {};
    const auto lookup = [&translations, &key](const QString& lang) -> QString {
        const auto langIt = translations.constFind(lang);
        return langIt == translations.constEnd() ? QString() : langIt->value(key);
    };
    if (!localeCode.isEmpty()) {
        const QString exact = lookup(localeCode);
        if (!exact.isEmpty()) return exact;
    }
    if (localeCode != QLatin1String("ja")) {
        const QString en = lookup(QStringLiteral("en"));
        if (!en.isEmpty()) return en;
    }
    const QString ja = lookup(QStringLiteral("ja"));
    if (!ja.isEmpty()) return ja;
    for (const auto& texts : translations) {
        const QString text = texts.value(key);
        if (!text.isEmpty()) return text;
    }
    return {};
}

} // namespace JosekiCourseText
