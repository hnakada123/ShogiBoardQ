/// @file settingscommon.cpp
/// @brief 設定サービスの共通インフラストラクチャ実装

#include "settingscommon.h"
#include <QSettings>
#include <QDir>
#include <memory>
#include "appidentity.h"
#include "apppaths.h"
#include "settingsnotifier.h"

namespace SettingsCommon {

namespace {
struct SettingsState {
    QString configDir;
    QString filePath;
    std::unique_ptr<QSettings> settings;
};

SettingsState& state()
{
    static SettingsState s;
    return s;
}

void ensureCurrent(SettingsState& s)
{
    const QString configDir = AppPaths::configDirectory();
    if (s.configDir == configDir && !s.filePath.isEmpty()) return;
    s.configDir = configDir;
    AppPaths::ensurePrivateDirectory(configDir);
    s.filePath = configDir + QLatin1Char('/') + QLatin1String(AppIdentity::kSettingsFileName);
    s.settings.reset();
}
} // namespace

QString settingsFilePath()
{
    SettingsState& s = state();
    ensureCurrent(s);
    return s.filePath;
}

QSettings& openSettings()
{
    SettingsState& s = state();
    ensureCurrent(s);
    if (!s.settings) {
        s.settings = std::make_unique<QSettings>(s.filePath, QSettings::IniFormat);
        AppPaths::restrictToOwner(s.filePath);
    }
    return *s.settings;
}

void sync()
{
    openSettings().sync();
    AppPaths::restrictToOwner(state().filePath);
}

void reload()
{
    state().settings.reset();
}

QString escapeKey(const QString& name)
{
    QString key;
    key.reserve(name.size());
    for (const QChar ch : name) {
        if (ch == QLatin1Char('%')) key += QStringLiteral("%25");
        else if (ch == QLatin1Char('/')) key += QStringLiteral("%2F");
        else if (ch == QLatin1Char('\\')) key += QStringLiteral("%5C");
        else key += ch;
    }
    return key;
}

QString unescapeKey(const QString& key)
{
    QString name;
    name.reserve(key.size());
    for (qsizetype i = 0; i < key.size(); ++i) {
        const QStringView code = QStringView(key).mid(i, 3);
        if (code == u"%2F") { name += QLatin1Char('/'); i += 2; }
        else if (code == u"%5C") { name += QLatin1Char('\\'); i += 2; }
        else if (code == u"%25") { name += QLatin1Char('%'); i += 2; }
        else name += key.at(i);
    }
    return name;
}

bool resetAllSettings()
{
    QSettings& settings = openSettings();
    settings.clear();
    settings.sync();
    AppPaths::restrictToOwner(state().filePath);
    const bool ok = settings.status() == QSettings::NoError;
    SettingsNotifier::instance().notifyAllSettingsReset();
    return ok;
}

} // namespace SettingsCommon
