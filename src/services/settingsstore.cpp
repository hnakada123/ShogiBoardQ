/// @file settingsstore.cpp
/// @brief QSettings アクセスと設定ファイルパス解決のキャッシュ基盤の実装

#include "settingsstore.h"

#include "appidentity.h"
#include "apppaths.h"
#include "privatefileio.h"
#include "settingsnotifier.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QLoggingCategory>
#include <QSettings>

#include <cstdlib>
#include <cstring>
#include <memory>

namespace SettingsStore {

namespace {

bool envEquals(const char* name, const QByteArray& cached)
{
    const char* raw = std::getenv(name);
    if (!raw || raw[0] == '\0') return cached.isEmpty();
    return std::strlen(raw) == static_cast<size_t>(cached.size())
        && std::memcmp(raw, cached.constData(), static_cast<size_t>(cached.size())) == 0;
}

QByteArray readEnvBytes(const char* name)
{
    const char* raw = std::getenv(name);
    return raw ? QByteArray(raw) : QByteArray();
}

struct StoreState {
    bool initialized = false;
    quint64 generation = 1;
    QByteArray configHomeEnv;
    QByteArray xdgConfigHomeEnv;
    QString appName;
    QString configDir;
    QString filePath;
    std::unique_ptr<QSettings> settings;
};

StoreState& state()
{
    static StoreState s;
    return s;
}

void ensureCurrent(StoreState& s)
{
    if (s.initialized && !s.filePath.isEmpty()
        && envEquals("SHOGIBOARDQ_CONFIG_HOME", s.configHomeEnv)
        && envEquals("XDG_CONFIG_HOME", s.xdgConfigHomeEnv)
        && QCoreApplication::applicationName() == s.appName) {
        return;
    }

    const QByteArray configHome = readEnvBytes("SHOGIBOARDQ_CONFIG_HOME");
    const QByteArray xdgConfigHome = readEnvBytes("XDG_CONFIG_HOME");
    const QString appName = QCoreApplication::applicationName();
    const QString configDir = AppPaths::configDirectory();
    s.initialized = true;
    s.configHomeEnv = configHome;
    s.xdgConfigHomeEnv = xdgConfigHome;
    s.appName = appName;
    if (s.configDir == configDir && !s.filePath.isEmpty()) return;

    s.configDir = configDir;
    const bool dirOk = AppPaths::ensurePrivateDirectory(configDir);
    s.filePath = configDir + QLatin1Char('/') + QLatin1String(AppIdentity::kSettingsFileName);
    if (!dirOk || !PrivateFileIO::isNonSymlinkRegularOrAbsent(s.filePath)) {
        qWarning("SettingsStore: unsafe settings directory or file path: %s", qPrintable(s.filePath));
    } else {
        // 初回起動時の umask 露出窓を防ぐため、新規設定ファイルを 0600 で事前作成する（M12）
        (void)PrivateFileIO::precreateOwnerOnlyFileIfAbsent(s.filePath);
    }
    s.settings.reset();
    ++s.generation;
}

QSettings& openInternal(StoreState& s)
{
    ensureCurrent(s);
    if (!s.settings) {
        if (PrivateFileIO::isNonSymlinkRegularOrAbsent(s.filePath)) {
            (void)PrivateFileIO::precreateOwnerOnlyFileIfAbsent(s.filePath);
        }
        s.settings = std::make_unique<QSettings>(s.filePath, QSettings::IniFormat);
        AppPaths::restrictToOwner(s.filePath);
    }
    return *s.settings;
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
    QSettings& settings = openInternal(s);
    // 呼び出し側が QSettings を直接変更（clear / setValue 等）し得るためキャッシュ世代を進める
    ++s.generation;
    return settings;
}

const QSettings& readView()
{
    return openInternal(state());
}

namespace detail {

QSettings& accessForRead()
{
    return openInternal(state());
}

QSettings& accessForWrite()
{
    return openInternal(state());
}

void commitWrite(QStringView notifyKey)
{
    ++state().generation;
    if (!notifyKey.isEmpty()) {
        SettingsNotifier::instance().notifySettingChanged(notifyKey.toString());
    }
}

} // namespace detail

QVariant readVariant(QLatin1StringView key, const QVariant& fallback)
{
    return openInternal(state()).value(key, fallback);
}

void writeVariant(QLatin1StringView key, const QVariant& value)
{
    StoreState& s = state();
    openInternal(s).setValue(key, value);
    ++s.generation;
    SettingsNotifier::instance().notifySettingChanged(QString(key));
}

bool contains(QLatin1StringView key)
{
    return openInternal(state()).contains(key);
}

void remove(QLatin1StringView key)
{
    StoreState& s = state();
    openInternal(s).remove(key);
    ++s.generation;
    SettingsNotifier::instance().notifySettingChanged(QString(key));
}

quint64 generation()
{
    StoreState& s = state();
    ensureCurrent(s);
    return s.generation;
}

void sync()
{
    StoreState& s = state();
    openInternal(s).sync();
    ++s.generation;
    AppPaths::restrictToOwner(s.filePath);
}

void reload()
{
    StoreState& s = state();
    s.initialized = false;
    s.settings.reset();
    ++s.generation;
}

bool resetAll()
{
    StoreState& s = state();
    QSettings& settings = openInternal(s);
    settings.clear();
    settings.sync();
    ++s.generation;
    AppPaths::restrictToOwner(s.filePath);
    SettingsNotifier::instance().notifySettingChanged(QString());
    return settings.status() == QSettings::NoError;
}

} // namespace SettingsStore
