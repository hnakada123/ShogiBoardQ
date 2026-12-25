/// @file applicationtranslations.cpp
/// @brief 起動時の言語設定と翻訳ファイルの読み込み

#include "applicationtranslations.h"
#include "appsettings.h"
#include "executabledirectory.h"
#include "notationstyle.h"
#include "logcategories.h"

#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QLocale>

QString ApplicationTranslations::configuredLanguage()
{
    const QStringList systemLanguages = QLocale::system().uiLanguages();
    return NotationStyle::resolveLanguage(AppSettings::language(),
        systemLanguages.isEmpty() ? QLocale::system().name() : systemLanguages.first());
}

ApplicationTranslations::ApplicationTranslations(const QString& translationsDirectory)
    : m_language(configuredLanguage())
{
    const QString qtLanguage = m_language == QStringLiteral("ja_JP") ? QStringLiteral("ja") : m_language;
    if (m_qtTranslator.load(QStringLiteral(":/translations/qt/qtbase_") + qtLanguage + QStringLiteral(".qm"))
        || m_qtTranslator.load(QStringLiteral("qtbase_") + qtLanguage, QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QCoreApplication::installTranslator(&m_qtTranslator);

    const QDir directory(translationsDirectory.isEmpty()
        ? ExecutableDirectory::path() : translationsDirectory);
    if (m_appTranslator.load(directory.filePath(QStringLiteral("ShogiBoardQ_") + m_language + QStringLiteral(".qm"))))
        QCoreApplication::installTranslator(&m_appTranslator);
    else
        qCWarning(lcApp) << "Translation file not found:" << m_language;

    NotationStyle::configure(m_language, AppSettings::moveNotation(), AppSettings::notationOrigin());
}
