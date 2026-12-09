/// @file settingsstore.cpp
/// @brief QSettings アクセスと設定ファイルパス解決のキャッシュ基盤の実装

#include "settingsstore.h"

#include "appidentity.h"
#include "apppaths.h"
#include "settingsnotifier.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QSettings>

#include <memory>

namespace SettingsStore {

namespace {

struct CacheKey {
    QByteArray configHomeEnv;
    QByteArray xdgConfigHomeEnv;
    QString appName;

    bool operator==(const CacheKey& other) const
    {
        return configHomeEnv == other.configHomeEnv
            && xdgConfigHomeEnv == other.xdgConfigHomeEnv
            && appName == other.appName;
    }
};

struct StoreState {
    bool initialized = false;
    CacheKey key;
    QString configDir;
    QString filePath;
    std::unique_ptr<QSettings> settings;
};

StoreState& state()
{
    static StoreState s;
    return s;
}

CacheKey currentCacheKey()
{
    return {qgetenv("SHOGIBOARDQ_CONFIG_HOME"), qgetenv("XDG_CONFIG_HOME"), QCoreApplication::applicationName()};
}

void ensureCurrent(StoreState& s)
{
    const CacheKey now = currentCacheKey();
    if (s.initialized && s.key == now && !s.filePath.isEmpty()) return;

    const QString configDir = AppPaths::configDirectory();
    s.initialized = true;
    s.key = now;
    if (s.configDir == configDir && !s.filePath.isEmpty()) return;

    s.configDir = configDir;
    AppPaths::ensurePrivateDirectory(configDir);
    s.filePath = configDir + QLatin1Char('/') + QLatin1String(AppIdentity::kSettingsFileName);
    s.settings.reset();
}

} // namespace

QString settingsFilePath()
{
    StoreState& s = state();
    ensureCurrent(s);
    return s.filePath;
}

QSettings& open()
{
    StoreState& s = state();
    ensureCurrent(s);
    if (!s.settings) {
        s.settings = std::make_unique<QSettings>(s.filePath, QSettings::IniFormat);
        AppPaths::restrictToOwner(s.filePath);
    }
    return *s.settings;
}

QVariant readVariant(QLatin1StringView key, const QVariant& fallback)
{
    return open().value(key, fallback);
}

void writeVariant(QLatin1StringView key, const QVariant& value)
{
    open().setValue(key, value);
    SettingsNotifier::instance().notifySettingChanged(QString(key));
}

bool contains(QLatin1StringView key)
{
    return open().contains(key);
}

void remove(QLatin1StringView key)
{
    open().remove(key);
    SettingsNotifier::instance().notifySettingChanged(QString(key));
}

void sync()
{
    open().sync();
    AppPaths::restrictToOwner(state().filePath);
}

void reload()
{
    StoreState& s = state();
    s.initialized = false;
    s.settings.reset();
}

bool resetAll()
{
    QSettings& settings = open();
    settings.clear();
    settings.sync();
    AppPaths::restrictToOwner(state().filePath);
    const bool ok = settings.status() == QSettings::NoError;
    SettingsNotifier::instance().notifyAllSettingsReset();
    return ok;
}

} // namespace SettingsStore
