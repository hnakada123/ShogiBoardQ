/// @file settingsmigrator.cpp
/// @brief コア設定（services 層）の起動時冪等マイグレータ実装

#include "settingsmigrator.h"

#include "engineprofilestore.h"
#include "gamesettings.h"
#include "settingscommon.h"

namespace SettingsMigrator {

namespace {

inline constexpr SettingKey<int> kSchemaVersionKey{"Meta/schemaVersion", 0};

void migrateGameInfoColumnWidths()
{
    const Setting<int> legacy{"GameInfo/keyColumnWidth", 0};
    if (!legacy.isSaved()) return;
    const ListSetting<int> widths = GameSettings::gameInfoColumnWidths();
    if (widths().isEmpty()) {
        widths.set({qMax(0, legacy())});
    }
    legacy.remove();
}

void migrateJishogiScoreDialogSize()
{
    const auto& size = GameSettings::jishogiScoreDialogSize;
    if (!size.isSaved()) return;
    const QSize saved = size();
    if (saved.width() < GameSettings::kJishogiScoreDialogMinimumSize.width()
        || saved.height() < GameSettings::kJishogiScoreDialogMinimumSize.height()) {
        size.remove();
    }
}

void migrateStartingPosition()
{
    namespace StartGame = GameSettings::StartGame;
    if (!StartGame::startingPositionNumber.isSaved()) return;
    StartGame::setStartingPosition(StartGame::startingPosition());
}

} // namespace

void migrateIfNeeded()
{
    if (kSchemaVersionKey() >= kCurrentSchemaVersion) return;
    migrateAll();
}

void migrateAll()
{
    EngineProfileStore::migrateLegacyOptionGroups();
    migrateGameInfoColumnWidths();
    migrateJishogiScoreDialogSize();
    migrateStartingPosition();
    if (kSchemaVersionKey() < kCurrentSchemaVersion) {
        kSchemaVersionKey.set(kCurrentSchemaVersion);
    }
    SettingsCommon::sync();
}

} // namespace SettingsMigrator
