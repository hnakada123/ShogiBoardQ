/// @file engineresourcepolicy.cpp
/// @brief USI エンジンリソース推奨・診断の純粋ロジック実装

#include "engineresourcepolicy.h"

#include <QPair>

#include <algorithm>
#include <limits>

namespace EngineResourcePolicy {

namespace {

using namespace Thresholds;

qint64 floorPowerOfTwo(qint64 value, qint64 minVal)
{
    if (value <= minVal) return minVal;
    qint64 p = 1;
    while (p <= value / 2) p *= 2;
    return std::max(minVal, p);
}

qint64 clampToOptionRange(const EngineOption& option, qint64 value)
{
    bool hasMin = false;
    const qint64 minVal = option.min.toLongLong(&hasMin);
    bool hasMax = false;
    const qint64 maxVal = option.max.toLongLong(&hasMax);

    const qint64 effectiveMin = hasMin ? minVal : 1;
    if (hasMax && effectiveMin <= maxVal) {
        return std::clamp(value, effectiveMin, maxVal);
    }
    return std::max(effectiveMin, value);
}

int recommendThreadsCount(const SystemSpec& spec, EngineResourceProfile profile)
{
    const int logical = spec.logicalThreads;
    if (logical <= 1) return 1;

    const int physical = spec.physicalCores;
    const bool hasDistinctPhysical = (physical > 0 && physical < logical);

    const int light = hasDistinctPhysical
        ? std::max(1, physical / 2)
        : (logical <= 3 ? 1 : (logical == 4 ? 2 : std::max(1, (logical - 2) / 2)));

    int balanced = 1;
    if (hasDistinctPhysical) {
        balanced = (logical - physical >= 2 || logical < 4) ? physical : std::max(1, logical - 2);
    } else if (logical <= 3) {
        balanced = logical - 1;
    } else if (logical == 4) {
        balanced = 2;
    } else if (logical <= 8) {
        balanced = logical - 2;
    } else {
        balanced = std::max(1, (logical * 3) / 4);
    }

    int performance = 1;
    if (logical <= 4) {
        performance = logical - 1;
    } else if (logical <= 8 && !hasDistinctPhysical) {
        performance = logical - 1;
    } else {
        performance = logical - 2;
    }

    balanced = std::clamp(balanced, light, logical);
    performance = std::clamp(performance, balanced, logical);

    switch (profile) {
    case EngineResourceProfile::Light: return light;
    case EngineResourceProfile::Performance: return performance;
    case EngineResourceProfile::Balanced:
    default: return balanced;
    }
}

qint64 computeHashBudgetMb(const SystemSpec& spec, EngineResourceProfile profile)
{
    const qint64 totalMb = spec.totalMemoryMb;
    qint64 osReserveMb = 4096;
    if (totalMb <= 4096) {
        osReserveMb = 1536;
    } else if (totalMb <= 8192) {
        osReserveMb = 2560;
    }

    const qint64 usableMb = std::max<qint64>(64, totalMb - osReserveMb);
    qint64 targetMb = 0;
    switch (profile) {
    case EngineResourceProfile::Light:
        targetMb = std::min({totalMb / 10, usableMb / 2, kLightHashCapMb});
        break;
    case EngineResourceProfile::Performance:
        targetMb = std::min({totalMb / 2, (usableMb * 3) / 4, kPerformanceHashCapMb});
        break;
    case EngineResourceProfile::Balanced:
    default:
        targetMb = std::min({totalMb / 5, usableMb / 2, kBalancedHashCapMb});
        break;
    }

    if (!spec.is64Bit) {
        targetMb = std::min(targetMb, k32BitSafeHashCapMb);
    }

    if (spec.availableMemoryMb > 0) {
        const qint64 availPercent = (profile == EngineResourceProfile::Performance) ? 80 : 75;
        const qint64 availCap = std::max(kMinRecommendedHashMb, (spec.availableMemoryMb * availPercent) / 100);
        targetMb = std::min(targetMb, availCap);
    }

    // 診断の Caution しきい値（総RAM kHashCautionRamPercent%）と共通定数で整合させる
    const qint64 cautionCap = std::max(kMinRecommendedHashMb, (totalMb * kHashCautionRamPercent) / 100);
    targetMb = std::min(targetMb, cautionCap);
    return std::max(kMinRecommendedHashMb, targetMb);
}

qint64 recommendAuxHashMb(const EngineOption& option, qint64 totalBudgetMb)
{
    const qint64 auxBudget = std::min(kMaxAuxHashRecommendationMb,
                                      std::max(kMinRecommendedHashMb, totalBudgetMb / 8));
    bool hasDefault = false;
    const qint64 defVal = option.defaultValue.toLongLong(&hasDefault);
    const qint64 chosen = (hasDefault && defVal > 0 && defVal <= auxBudget)
        ? defVal
        : floorPowerOfTwo(auxBudget, kMinRecommendedHashMb);
    return clampToOptionRange(option, chosen);
}

int severityRank(ResourceSeverity severity)
{
    switch (severity) {
    case ResourceSeverity::Danger: return 2;
    case ResourceSeverity::Caution: return 1;
    case ResourceSeverity::Ok:
    default: return 0;
    }
}

void recordOptionFinding(PolicyAssessment& assessment, const QString& optionName, const PolicyFinding& finding)
{
    if (optionName.isEmpty()) return;
    const auto it = assessment.optionFindings.find(optionName);
    if (it == assessment.optionFindings.end() || severityRank(finding.severity) > severityRank(it->severity)) {
        PolicyFinding copy = finding;
        copy.optionName = optionName;
        assessment.optionFindings.insert(optionName, copy);
    }
}

void addSummaryFinding(PolicyAssessment& assessment, const PolicyFinding& finding)
{
    if (severityRank(finding.severity) > severityRank(assessment.maxSeverity)) {
        assessment.maxSeverity = finding.severity;
    }
    assessment.summaryFindings.append(finding);
}

QList<OptionRecommendation> recommendDefaults(const QList<EngineOption>& options)
{
    QList<OptionRecommendation> recommendations;
    for (const EngineOption& option : options) {
        const OptionResourceKind kind = classifyOption(option);
        if (kind == OptionResourceKind::None) continue;
        bool hasDefault = false;
        const qint64 defaultValue = option.defaultValue.toLongLong(&hasDefault);
        if (!hasDefault) continue;
        bool ok = false;
        const qint64 current = option.currentValue.toLongLong(&ok);
        recommendations.append({option.name, kind, ok ? current : 0, clampToOptionRange(option, defaultValue)});
    }
    return recommendations;
}

qint64 resolveOptionValue(const EngineOption& option, const QHash<QString, qint64>& currentValues)
{
    const auto it = currentValues.constFind(option.name);
    if (it != currentValues.cend()) return it.value();
    bool ok = false;
    const qint64 parsed = option.currentValue.toLongLong(&ok);
    return ok ? parsed : 0;
}

void evaluateThreadOption(const SystemSpec& spec, const EngineOption& option, qint64 value,
                          bool ponderEnabled, PolicyAssessment& assessment)
{
    if (!spec.hasCpuInfo() || value <= 0) return;

    assessment.configuredThreads = std::max(assessment.configuredThreads, value);

    if (value > spec.logicalThreads) {
        const PolicyFinding finding{option.name, QString(), OptionResourceKind::Threads,
                                    ResourceSeverity::Danger, FindingCode::ThreadsExceedLogical,
                                    value, 0, spec.logicalThreads};
        addSummaryFinding(assessment, finding);
        recordOptionFinding(assessment, option.name, finding);
    } else if (value == spec.logicalThreads && spec.logicalThreads >= 2) {
        const FindingCode code = ponderEnabled
            ? FindingCode::ThreadsEqualLogicalWithPonder
            : FindingCode::ThreadsEqualLogical;
        const PolicyFinding finding{option.name, QString(), OptionResourceKind::Threads,
                                    ResourceSeverity::Caution, code, value, 0, spec.logicalThreads};
        addSummaryFinding(assessment, finding);
        recordOptionFinding(assessment, option.name, finding);
    }
}

void evaluateHashOptions(const SystemSpec& spec, const QList<QPair<QString, qint64>>& mainHashes,
                         const QList<QPair<QString, qint64>>& auxHashes, PolicyAssessment& assessment)
{
    if (mainHashes.isEmpty() && auxHashes.isEmpty()) return;

    qint64 maxMainHashMb = 0;
    qint64 minMainHashMb = std::numeric_limits<qint64>::max();
    for (const auto& entry : mainHashes) {
        maxMainHashMb = std::max<qint64>(maxMainHashMb, std::max<qint64>(0, entry.second));
        minMainHashMb = std::min<qint64>(minMainHashMb, std::max<qint64>(0, entry.second));
    }

    qint64 totalAuxHashMb = 0;
    for (const auto& entry : auxHashes) {
        totalAuxHashMb += std::max<qint64>(0, entry.second);
    }

    const qint64 totalHashMb = maxMainHashMb + totalAuxHashMb;
    assessment.estimatedHashMb = totalHashMb;

    if (mainHashes.size() >= 2 && maxMainHashMb != minMainHashMb) {
        qsizetype mismatchIdx = 1;
        for (qsizetype i = 1; i < mainHashes.size(); ++i) {
            if (std::max<qint64>(0, mainHashes.at(i).second) != std::max<qint64>(0, mainHashes.at(0).second)) {
                mismatchIdx = i;
                break;
            }
        }
        const PolicyFinding finding{mainHashes.at(0).first, mainHashes.at(mismatchIdx).first,
                                    OptionResourceKind::MainHash, ResourceSeverity::Caution,
                                    FindingCode::MainHashMismatch,
                                    mainHashes.at(0).second, mainHashes.at(mismatchIdx).second, 0};
        addSummaryFinding(assessment, finding);
        for (const auto& entry : mainHashes) {
            recordOptionFinding(assessment, entry.first, finding);
        }
    }

    if (!spec.hasMemoryInfo() || totalHashMb <= 0) return;

    const qint64 totalRamMb = spec.totalMemoryMb;
    const qint64 minDangerReserveMb = std::min<qint64>(kHashDangerMinReserveMb, totalRamMb / 4);
    const QString primaryName = !mainHashes.isEmpty() ? mainHashes.first().first : auxHashes.first().first;

    PolicyFinding memoryFinding;
    memoryFinding.optionName = primaryName;
    memoryFinding.kind = !mainHashes.isEmpty() ? OptionResourceKind::MainHash : OptionResourceKind::AuxHash;
    memoryFinding.primaryValue = totalHashMb;

    if (!spec.is64Bit && totalHashMb > k32BitDangerHashMb) {
        memoryFinding.severity = ResourceSeverity::Danger;
        memoryFinding.code = FindingCode::HashExceeds32BitLimit;
        memoryFinding.limitValue = k32BitDangerHashMb;
    } else if (totalHashMb >= totalRamMb) {
        memoryFinding.severity = ResourceSeverity::Danger;
        memoryFinding.code = FindingCode::HashExceedsTotalRam;
        memoryFinding.limitValue = totalRamMb;
    } else if (totalHashMb > (totalRamMb * kHashDangerRamPercent) / 100
               || (totalRamMb - totalHashMb) < minDangerReserveMb) {
        memoryFinding.severity = ResourceSeverity::Danger;
        memoryFinding.code = FindingCode::HashExceedsDangerRamPercent;
        memoryFinding.limitValue = totalRamMb;
    } else if (totalHashMb > (totalRamMb * kHashCautionRamPercent) / 100) {
        memoryFinding.severity = ResourceSeverity::Caution;
        memoryFinding.code = FindingCode::HashExceedsCautionRamPercent;
        memoryFinding.limitValue = totalRamMb;
    } else if (spec.availableMemoryMb > 0
               && totalHashMb > (spec.availableMemoryMb * kHashCautionAvailPercent) / 100
               && totalHashMb > kHashCautionMinMb) {
        memoryFinding.severity = ResourceSeverity::Caution;
        memoryFinding.code = FindingCode::HashNearAvailableMemory;
        memoryFinding.limitValue = spec.availableMemoryMb;
    }

    if (memoryFinding.severity == ResourceSeverity::Ok) return;

    addSummaryFinding(assessment, memoryFinding);
    for (const auto& entry : mainHashes) {
        recordOptionFinding(assessment, entry.first, memoryFinding);
    }
    for (const auto& entry : auxHashes) {
        if (entry.second > 0) recordOptionFinding(assessment, entry.first, memoryFinding);
    }
}

} // namespace

OptionResourceKind classifyOption(const EngineOption& option)
{
    if (option.type.compare(QLatin1String(EngineOption::kTypeSpin), Qt::CaseInsensitive) != 0) {
        return OptionResourceKind::None;
    }

    if (option.name.compare(QLatin1String("Threads"), Qt::CaseInsensitive) == 0
        || option.name.compare(QLatin1String("USI_Threads"), Qt::CaseInsensitive) == 0
        || option.name.compare(QLatin1String("NumberOfThreads"), Qt::CaseInsensitive) == 0) {
        return OptionResourceKind::Threads;
    }

    if (option.name.compare(QLatin1String("USI_Hash"), Qt::CaseInsensitive) == 0
        || option.name.compare(QLatin1String("Hash"), Qt::CaseInsensitive) == 0
        || option.name.compare(QLatin1String("TTSize"), Qt::CaseInsensitive) == 0) {
        return OptionResourceKind::MainHash;
    }

    if (option.name.compare(QLatin1String("EvalHash"), Qt::CaseInsensitive) == 0) {
        return OptionResourceKind::AuxHash;
    }

    return OptionResourceKind::None;
}

bool hasManagedOptions(const QList<EngineOption>& options)
{
    for (const EngineOption& option : options) {
        if (classifyOption(option) != OptionResourceKind::None) return true;
    }
    return false;
}

QString profileKey(EngineResourceProfile profile)
{
    switch (profile) {
    case EngineResourceProfile::Performance: return QStringLiteral("performance");
    case EngineResourceProfile::Light: return QStringLiteral("light");
    case EngineResourceProfile::Default: return QStringLiteral("default");
    case EngineResourceProfile::Balanced:
    default: return QStringLiteral("balanced");
    }
}

EngineResourceProfile profileFromKey(const QString& key)
{
    if (key.compare(QLatin1String("performance"), Qt::CaseInsensitive) == 0) {
        return EngineResourceProfile::Performance;
    }
    if (key.compare(QLatin1String("light"), Qt::CaseInsensitive) == 0) {
        return EngineResourceProfile::Light;
    }
    if (key.compare(QLatin1String("default"), Qt::CaseInsensitive) == 0) {
        return EngineResourceProfile::Default;
    }
    return EngineResourceProfile::Balanced;
}

QList<EngineResourceProfile> profiles()
{
    return {EngineResourceProfile::Default, EngineResourceProfile::Light,
            EngineResourceProfile::Balanced, EngineResourceProfile::Performance};
}

QList<OptionRecommendation> recommend(const SystemSpec& spec, const QList<EngineOption>& options,
                                      EngineResourceProfile profile)
{
    if (profile == EngineResourceProfile::Default) return recommendDefaults(options);

    QList<OptionRecommendation> recommendations;
    const int recommendedThreads = spec.hasCpuInfo() ? recommendThreadsCount(spec, profile) : 0;
    const qint64 totalHashBudgetMb = spec.hasMemoryInfo() ? computeHashBudgetMb(spec, profile) : 0;

    qint64 totalAuxRecommendedMb = 0;
    QHash<QString, qint64> auxValues;
    if (spec.hasMemoryInfo()) {
        for (const EngineOption& option : options) {
            if (classifyOption(option) != OptionResourceKind::AuxHash) continue;
            const qint64 auxMb = recommendAuxHashMb(option, totalHashBudgetMb);
            auxValues.insert(option.name, auxMb);
            totalAuxRecommendedMb += auxMb;
        }
    }

    const qint64 mainBudgetMb = std::max(Thresholds::kMinRecommendedHashMb, totalHashBudgetMb - totalAuxRecommendedMb);
    const qint64 recommendedMainHashMb = spec.hasMemoryInfo()
        ? floorPowerOfTwo(mainBudgetMb, Thresholds::kMinRecommendedHashMb)
        : 0;

    for (const EngineOption& option : options) {
        const OptionResourceKind kind = classifyOption(option);
        if (kind == OptionResourceKind::None) continue;

        bool ok = false;
        const qint64 current = option.currentValue.toLongLong(&ok);
        const qint64 currentVal = ok ? current : 0;

        if (kind == OptionResourceKind::Threads && spec.hasCpuInfo()) {
            recommendations.append({option.name, kind, currentVal, clampToOptionRange(option, recommendedThreads)});
        } else if (kind == OptionResourceKind::MainHash && spec.hasMemoryInfo()) {
            recommendations.append({option.name, kind, currentVal, clampToOptionRange(option, recommendedMainHashMb)});
        } else if (kind == OptionResourceKind::AuxHash && spec.hasMemoryInfo()) {
            recommendations.append({option.name, kind, currentVal,
                                    auxValues.value(option.name, Thresholds::kMinRecommendedHashMb)});
        }
    }

    return recommendations;
}

PolicyAssessment evaluate(const SystemSpec& spec, const QList<EngineOption>& options,
                          const QHash<QString, qint64>& currentValues, bool ponderEnabled)
{
    PolicyAssessment assessment;
    QList<QPair<QString, qint64>> mainHashes;
    QList<QPair<QString, qint64>> auxHashes;

    for (const EngineOption& option : options) {
        const OptionResourceKind kind = classifyOption(option);
        if (kind == OptionResourceKind::None) continue;

        const qint64 value = resolveOptionValue(option, currentValues);
        if (kind == OptionResourceKind::Threads) {
            evaluateThreadOption(spec, option, value, ponderEnabled, assessment);
        } else if (kind == OptionResourceKind::MainHash) {
            mainHashes.append(qMakePair(option.name, value));
        } else if (kind == OptionResourceKind::AuxHash) {
            auxHashes.append(qMakePair(option.name, value));
        }
    }

    evaluateHashOptions(spec, mainHashes, auxHashes, assessment);
    return assessment;
}

} // namespace EngineResourcePolicy
