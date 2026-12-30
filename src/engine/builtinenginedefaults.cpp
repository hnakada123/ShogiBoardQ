/// @file builtinenginedefaults.cpp
/// @brief 内蔵エンジンの最初の設定の実装

#include "builtinenginedefaults.h"

#include <algorithm>

#include "builtinengines.h"
#include "engineprofilestore.h"
#include "engineresourceadvisor.h"

namespace BuiltinEngineDefaults {

QList<EngineOption> recommended(const QList<EngineOption>& options, const SystemSpec& spec)
{
    QList<EngineOption> changed;
    const QList<OptionRecommendation> recommendations =
        EngineResourceAdvisor::recommend(spec, options, EngineResourceProfile::Light);
    for (const OptionRecommendation& item : recommendations) {
        const auto option = std::find_if(options.cbegin(), options.cend(), [&item](const EngineOption& candidate) {
            return candidate.name == item.optionName;
        });
        if (option == options.cend()) continue;
        const qint64 value = item.kind == OptionResourceKind::MainHash ? qMin(item.recommendedValue, kMaxHashMb)
                                                                       : item.recommendedValue;
        if (value <= item.currentValue) continue;
        EngineOption copy = *option;
        copy.currentValue = QString::number(value);
        changed.append(copy);
    }
    return changed;
}

void applyOnFirstRun()
{
    const QList<EngineEntry> engines = BuiltinEngines::entries();
    for (const EngineEntry& engine : engines) {
        if (EngineProfileStore::hasSavedOptions(engine.name)) continue;
        // 変える項目だけを保存する（ほかの項目は、アプリを更新したときに新しい既定値のまま使える）
        const QList<EngineOption> changed =
            recommended(BuiltinEngines::defaultOptions(engine.name, engine.path), SystemSpecDetector::detect());
        if (!changed.isEmpty()) EngineProfileStore::saveOptions(engine.name, changed);
    }
}

} // namespace BuiltinEngineDefaults
