/// @file settingsmigrator.cpp
/// @brief コア設定（services 層）の起動時冪等マイグレータ実装

#include "settingsmigrator.h"

#include "engineprofilestore.h"
#include "gamesettings.h"
#include "networksettings.h"
#include "settingscommon.h"
#include "tsumeshogisettings.h"

#include <QSettings>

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

void migrateTsumeCollectionLastFile()
{
    const Setting<QString> legacy{"TsumePlay/file", QString()};
    if (!legacy.isSaved()) return;
    const QString legacyFile = legacy();
    if (!legacyFile.isEmpty()) {
        TsumeshogiSettings::CollectionPreferences prefs = TsumeshogiSettings::collectionPreferences();
        if (prefs.lastFile.isEmpty()) {
            prefs.lastFile = legacyFile;
            TsumeshogiSettings::collectionPreferences.set(prefs);
        }
    }
    legacy.remove();
}

void migrateTsumeGeneratorModeTimeouts()
{
    if (!TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec.isSaved()) return;
    const int legacyTimeout = TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec();
    if (!TsumeshogiSettings::tsumeshogiGeneratorRetroTimeoutSec.isSaved()) {
        TsumeshogiSettings::tsumeshogiGeneratorRetroTimeoutSec.set(legacyTimeout);
    }
    if (!TsumeshogiSettings::tsumeshogiGeneratorSpliceTimeoutSec.isSaved()) {
        TsumeshogiSettings::tsumeshogiGeneratorSpliceTimeoutSec.set(legacyTimeout);
    }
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
    if (NetworkSettings::csaLegacyPassword.isSaved()) {
        NetworkSettings::csaLegacyPassword.remove();
    }
    migrateGameInfoColumnWidths();
    migrateJishogiScoreDialogSize();
    migrateStartingPosition();
    TsumeshogiSettings::upgradeLegacyGeneratorTargetMoves();
    migrateTsumeGeneratorModeTimeouts();
    migrateTsumeCollectionLastFile();
    if (kSchemaVersionKey() < kCurrentSchemaVersion) {
        kSchemaVersionKey.set(kCurrentSchemaVersion);
    }
    SettingsCommon::sync();
}

} // namespace SettingsMigrator
