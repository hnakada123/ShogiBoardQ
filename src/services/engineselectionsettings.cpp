/// @file engineselectionsettings.cpp
/// @brief 機能ごとに選んだエンジンの保存の実装

#include "engineselectionsettings.h"

#include "settingsstore.h"

#include <QSettings>

// 機能ごとのキー（名前のキーと、以前の版が保存していた番号・パスのキー。以前の版のキーは読むだけ）

EngineSelectionSettings::SelectionKeys EngineSelectionSettings::considerationSelection()
{
    return {"Consideration/engineName", "Consideration/engineIndex", nullptr};
}

EngineSelectionSettings::SelectionKeys EngineSelectionSettings::kifuAnalysisSelection()
{
    return {"KifuAnalysis/engineName", "KifuAnalysis/engineIndex", nullptr};
}

EngineSelectionSettings::SelectionKeys EngineSelectionSettings::tsumeSearchSelection()
{
    return {"TsumeSearch/engineName", nullptr, "TsumeSearch/enginePath"};
}

EngineSelectionSettings::SelectionKeys EngineSelectionSettings::tsumeshogiGeneratorSelection()
{
    return {"TsumeshogiGenerator/engineName", "TsumeshogiGenerator/engineIndex", nullptr};
}

EngineSelectionSettings::SelectionKeys EngineSelectionSettings::csaGameSelection()
{
    return {"CsaGameSettings/engineName", "CsaGameSettings/engineNumber", nullptr};
}

EngineSelectionSettings::SelectionKeys EngineSelectionSettings::tsumeCollectionSelection()
{
    // 判定エンジンの名前（内蔵エンジンなら空の文字列）。以前の版は判定エンジンをパスで保存し、
    // 内蔵の Hayanagi は "@hayanagi" と書いていた
    return {"TsumeCollection/engineName", nullptr, "TsumeCollection/engine", "@hayanagi"};
}

std::optional<QString> EngineSelectionSettings::savedSelectionName(const SelectionKeys& keys)
{
    const QSettings& settings = SettingsStore::readView();
    if (!keys.name) return std::nullopt;
    if (settings.contains(keys.name)) return settings.value(keys.name).toString();
    if (keys.legacyPath && keys.legacyBuiltinPath
        && settings.value(keys.legacyPath).toString() == QLatin1String(keys.legacyBuiltinPath)) {
        return QString();
    }
    return std::nullopt;
}

int EngineSelectionSettings::restoreSelection(const SelectionKeys& keys, const RegisteredEngines& engines)
{
    const QSettings& settings = SettingsStore::readView();
    if (keys.name) {
        const int byName = engines.indexOfName(settings.value(keys.name).toString());
        if (byName >= 0) return byName;
    }
    if (keys.legacyIndex && settings.contains(keys.legacyIndex)) {
        const int index = settings.value(keys.legacyIndex).toInt();
        if (index >= 0 && index < engines.entries().size()) return index;
    }
    if (keys.legacyPath) {
        return engines.indexOfPath(settings.value(keys.legacyPath).toString());
    }
    return -1;
}

int EngineSelectionSettings::restorePlayerEngine(const QString& savedName, const char* legacyIndexKey,
                                            const char* legacyPathKey, const RegisteredEngines& engines)
{
    if (!savedName.isEmpty()) return engines.indexOfName(savedName);
    const int index = restoreSelection({nullptr, legacyIndexKey, legacyPathKey}, engines);
    if (index >= 0) return index;
    return engines.isEmpty() ? -1 : 0;
}

void EngineSelectionSettings::saveSelection(const SelectionKeys& keys, const QString& engineName)
{
    SettingsStore::withWriteAccess([&](QSettings& settings) {
        if (keys.name) settings.setValue(keys.name, engineName);
        if (keys.legacyIndex) settings.remove(keys.legacyIndex);
        if (keys.legacyPath) settings.remove(keys.legacyPath);
    });
}
