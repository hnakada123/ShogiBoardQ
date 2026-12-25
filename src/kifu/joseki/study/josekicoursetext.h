#ifndef JOSEKICOURSETEXT_H
#define JOSEKICOURSETEXT_H

/// @file josekicoursetext.h
/// @brief 定跡学習の教材の文の言語と、翻訳キーの引き方

#include <QHash>
#include <QString>

/// 教材の文の言語の規則（言語コードは "ja"・"en"・"zh-CN"・"zh-TW"）
namespace JosekiCourseText {

/// 言語コード → (キー → 文)
using Translations = QHash<QString, QHash<QString, QString>>;

/// 設定した表示言語に対応する教材の言語コード
QString currentLocaleCode();

/// 翻訳キーを localeCode の文にする。無ければ英語（日本語を頼まれたときを除く）、日本語、ほかの言語の順に探し、
/// どれにも無ければ空
QString translate(const Translations& translations, const QString& key, const QString& localeCode);

} // namespace JosekiCourseText

#endif // JOSEKICOURSETEXT_H
