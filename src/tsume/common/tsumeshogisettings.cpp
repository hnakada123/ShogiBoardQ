/// @file tsumeshogisettings.cpp
/// @brief 詰将棋の設定のうち、宣言の表で表せない項目（以前の版の値の引き継ぎ）

#include "tsumeshogisettings.h"

namespace TsumeshogiSettings {

namespace {

void migrateCollectionLastFile()
{
    const Setting<QString> legacy{"TsumePlay/file", QString()};
    if (!legacy.isSaved()) return;
    const QString legacyFile = legacy();
    if (!legacyFile.isEmpty()) {
        CollectionPreferences prefs = collectionPreferences();
        if (prefs.lastFile.isEmpty()) {
            prefs.lastFile = legacyFile;
            collectionPreferences.set(prefs);
        }
    }
    legacy.remove();
}

void migrateGeneratorModeTimeouts()
{
    if (!tsumeshogiGeneratorTimeoutSec.isSaved()) return;
    const int legacyTimeout = tsumeshogiGeneratorTimeoutSec();
    if (!tsumeshogiGeneratorRetroTimeoutSec.isSaved()) {
        tsumeshogiGeneratorRetroTimeoutSec.set(legacyTimeout);
    }
    if (!tsumeshogiGeneratorSpliceTimeoutSec.isSaved()) {
        tsumeshogiGeneratorSpliceTimeoutSec.set(legacyTimeout);
    }
}

} // namespace

void upgradeLegacyGeneratorTargetMoves()
{
    const BoundedSetting<int>& target = tsumeshogiGeneratorTargetMoves;
    if (!target.isSaved()) return;
    const int saved = target();
    const int odd = GeneratorLimits::oddTargetMoves(saved);
    if (odd != saved) target.set(odd);
}

void migrateLegacy()
{
    upgradeLegacyGeneratorTargetMoves();
    migrateGeneratorModeTimeouts();
    migrateCollectionLastFile();
}

} // namespace TsumeshogiSettings
