/// @file appsettingsmigration.cpp
/// @brief アプリ起動時の全層設定マイグレーション統合実装

#include "appsettingsmigration.h"

#include "appearancesettings.h"
#include "networksettings.h"
#include "settingscommon.h"
#include "settingsmigrator.h"
#include "settingsstore.h"
#include "tsumeshogisettings.h"
#include "uisettingsmigrator.h"

namespace AppSettingsMigration {

void migrateIfNeeded()
{
    const quint64 before = SettingsStore::generation();
    SettingsMigrator::migrateIfNeeded();
    NetworkSettings::migrateLegacy();
    TsumeshogiSettings::migrateLegacy();
    AppearanceSettings::migrateLegacy();
    UiSettingsMigrator::migrateIfNeeded();
    if (SettingsStore::generation() != before) {
        SettingsCommon::sync();
    }
}

} // namespace AppSettingsMigration
