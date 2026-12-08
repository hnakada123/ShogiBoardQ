/// @file engineresourceadvisor.cpp
/// @brief PC スペックに基づく USI エンジンオプションの推奨値算出と上限超過診断の実装

#include "engineresourceadvisor.h"

#include <QStringList>

#include <algorithm>
#include <limits>

namespace {

constexpr qint64 kMinRecommendedHashMb = 16;
constexpr qint64 k32BitSafeHashCapMb = 1024;
constexpr qint64 k32BitDangerHashMb = 1536;
constexpr qint64 kLightHashCapMb = 4096;
constexpr qint64 kBalancedHashCapMb = 8192;
constexpr qint64 kPerformanceHashCapMb = 16384;
constexpr qint64 kMaxAuxHashRecommendationMb = 256;

/// value 以下の最大の 2 のべき乗を返す（下限 minVal）
qint64 floorPowerOfTwo(qint64 value, qint64 minVal)
{
    if (value <= minVal) return minVal;
    qint64 p = 1;
    while (p <= value / 2) p *= 2;
    return std::max(minVal, p);
}

/// オプションの min/max 文字列に従って値をクランプする
qint64 clampToOptionRange(const EngineOption& option, qint64 value)
{
    bool hasMin = false;
    const qint64 minVal = option.min.toLongLong(&hasMin);
    bool hasMax = false;
    const qint64 maxVal = option.max.toLongLong(&hasMax);

    qint64 effectiveMin = hasMin ? minVal : 1;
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

    // 常に 1 <= light <= balanced <= performance <= logical を保つ
    balanced = std::clamp(balanced, light, logical);
    performance = std::clamp(performance, balanced, logical);

    switch (profile) {
    case EngineResourceProfile::Light:
        return light;
    case EngineResourceProfile::Performance:
        return performance;
    case EngineResourceProfile::Balanced:
    default:
        return balanced;
    }
}

/// プロファイルに応じたハッシュ合計予算 (MB) を算出する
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

    // 現在の空きメモリが少ない場合はスワップ回避のため抑える
    if (spec.availableMemoryMb > 0) {
        const qint64 availPercent = (profile == EngineResourceProfile::Performance) ? 80 : 75;
        const qint64 availCap = std::max(kMinRecommendedHashMb, (spec.availableMemoryMb * availPercent) / 100);
        targetMb = std::min(targetMb, availCap);
    }

    // 診断の Caution しきい値 (総RAM 50%) を必ず超えないようにする
    targetMb = std::min(targetMb, std::max(kMinRecommendedHashMb, totalMb / 2));
    return std::max(kMinRecommendedHashMb, targetMb);
}

qint64 recommendAuxHashMb(const EngineOption& option, qint64 totalBudgetMb)
{
    const qint64 auxBudget = std::min(kMaxAuxHashRecommendationMb,
                                      std::max(kMinRecommendedHashMb, totalBudgetMb / 8));
    bool hasDefault = false;
    const qint64 defVal = option.defaultValue.toLongLong(&hasDefault);
    qint64 chosen = (hasDefault && defVal > 0 && defVal <= auxBudget)
        ? defVal
        : floorPowerOfTwo(auxBudget, kMinRecommendedHashMb);
    return clampToOptionRange(option, chosen);
}

int severityRank(ResourceSeverity severity)
{
    switch (severity) {
    case ResourceSeverity::Danger:
        return 2;
    case ResourceSeverity::Caution:
        return 1;
    case ResourceSeverity::Ok:
    default:
        return 0;
    }
}

void recordOptionFinding(ResourceAssessment& assessment, const QString& optionName, const ResourceFinding& finding)
{
    if (optionName.isEmpty()) return;
    auto it = assessment.optionFindings.find(optionName);
    if (it == assessment.optionFindings.end()
        || severityRank(finding.severity) > severityRank(it->severity)) {
        ResourceFinding copy = finding;
        copy.optionName = optionName;
        assessment.optionFindings.insert(optionName, copy);
    }
}

void addSummaryFinding(ResourceAssessment& assessment, const ResourceFinding& finding)
{
    if (severityRank(finding.severity) > severityRank(assessment.maxSeverity)) {
        assessment.maxSeverity = finding.severity;
    }
    assessment.summaryFindings.append(finding);
}

/// エンジンが報告した既定値を、対象オプションの推奨値として返す（既定値が数でない項目は除く）
QList<OptionRecommendation> recommendDefaults(const QList<EngineOption>& options)
{
    QList<OptionRecommendation> recommendations;
    for (const EngineOption& option : options) {
        const OptionResourceKind kind = EngineResourceAdvisor::classifyOption(option);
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

void evaluateThreadOption(const SystemSpec& spec,
                          const EngineOption& option,
                          qint64 value,
                          bool ponderEnabled,
                          ResourceAssessment& assessment)
{
    if (!spec.hasCpuInfo() || value <= 0) return;

    assessment.configuredThreads = std::max(assessment.configuredThreads, value);

    if (value > spec.logicalThreads) {
        const QString msg = EngineResourceAdvisor::tr(
            "%1 の設定値 (%2) がこのPCの論理CPUスレッド数 (%3) を超えています。"
            "探索効率の低下やPC全体の動作が不安定になる原因になります。")
            .arg(option.name)
            .arg(value)
            .arg(spec.logicalThreads);
        const ResourceFinding finding{option.name, OptionResourceKind::Threads, ResourceSeverity::Danger, msg};
        addSummaryFinding(assessment, finding);
        recordOptionFinding(assessment, option.name, finding);
    } else if (value == spec.logicalThreads && spec.logicalThreads >= 2) {
        const QString msg = ponderEnabled
            ? EngineResourceAdvisor::tr(
                  "%1 が論理CPUスレッド数 (%2) をすべて使用し、さらに先読みも有効です。"
                  "操作が重くなったり、エンジン同士の対局時に負荷が過大になる場合があります。")
                  .arg(option.name)
                  .arg(spec.logicalThreads)
            : EngineResourceAdvisor::tr(
                  "%1 が論理CPUスレッド数 (%2) をすべて使用します。"
                  "他の作業や画面操作が重くなったり、エンジン同士の対局時に負荷が過大になる場合があります。")
                  .arg(option.name)
                  .arg(spec.logicalThreads);
        const ResourceFinding finding{option.name, OptionResourceKind::Threads, ResourceSeverity::Caution, msg};
        addSummaryFinding(assessment, finding);
        recordOptionFinding(assessment, option.name, finding);
    }
}

void evaluateHashOptions(const SystemSpec& spec,
                         const QList<QPair<QString, qint64>>& mainHashes,
                         const QList<QPair<QString, qint64>>& auxHashes,
                         ResourceAssessment& assessment)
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

    // 同一置換表の別名オプション（Hash と USI_Hash 等）の値が食い違っている場合は注意を出す
    if (mainHashes.size() >= 2 && maxMainHashMb != minMainHashMb) {
        const QString msg = EngineResourceAdvisor::tr(
            "%1 (%2) と %3 (%4) の値が異なります。意図した置換表サイズになるよう同じ値に揃えることをおすすめします。")
            .arg(mainHashes.at(0).first, EngineResourceAdvisor::formatMemoryMb(mainHashes.at(0).second),
                 mainHashes.at(1).first, EngineResourceAdvisor::formatMemoryMb(mainHashes.at(1).second));
        const ResourceFinding finding{mainHashes.at(0).first, OptionResourceKind::MainHash, ResourceSeverity::Caution, msg};
        addSummaryFinding(assessment, finding);
        for (const auto& entry : mainHashes) {
            recordOptionFinding(assessment, entry.first, finding);
        }
    }

    if (!spec.hasMemoryInfo() || totalHashMb <= 0) return;

    const qint64 totalRamMb = spec.totalMemoryMb;
    const qint64 minDangerReserveMb = std::min<qint64>(1024, totalRamMb / 4);
    const QString primaryName = !mainHashes.isEmpty() ? mainHashes.first().first : auxHashes.first().first;

    ResourceFinding memoryFinding;
    memoryFinding.optionName = primaryName;
    memoryFinding.kind = !mainHashes.isEmpty() ? OptionResourceKind::MainHash : OptionResourceKind::AuxHash;

    if (!spec.is64Bit && totalHashMb > k32BitDangerHashMb) {
        memoryFinding.severity = ResourceSeverity::Danger;
        memoryFinding.message = EngineResourceAdvisor::tr(
            "ハッシュ設定 (%1) が 32bit 環境で安全に確保できるメモリ上限 (%2) を超えています。"
            "メモリ確保に失敗してエンジンが起動できない恐れがあります。")
            .arg(EngineResourceAdvisor::formatMemoryMb(totalHashMb),
                 EngineResourceAdvisor::formatMemoryMb(k32BitDangerHashMb));
    } else if (totalHashMb >= totalRamMb) {
        memoryFinding.severity = ResourceSeverity::Danger;
        memoryFinding.message = EngineResourceAdvisor::tr(
            "ハッシュ設定 (%1) がこのPCの搭載メモリ (%2) 以上です。"
            "メモリ不足によりエンジンが起動できないか、PCが極端に重くなる恐れがあります。")
            .arg(EngineResourceAdvisor::formatMemoryMb(totalHashMb),
                 EngineResourceAdvisor::formatSystemMemoryMb(totalRamMb));
    } else if (totalHashMb > (totalRamMb * 75) / 100 || (totalRamMb - totalHashMb) < minDangerReserveMb) {
        memoryFinding.severity = ResourceSeverity::Danger;
        memoryFinding.message = EngineResourceAdvisor::tr(
            "ハッシュ設定 (%1) が搭載メモリ (%2) の75%を超えています。"
            "メモリ不足やスワップ発生により動作が不安定になる恐れがあります。")
            .arg(EngineResourceAdvisor::formatMemoryMb(totalHashMb),
                 EngineResourceAdvisor::formatSystemMemoryMb(totalRamMb));
    } else if (totalHashMb > (totalRamMb * 50) / 100) {
        memoryFinding.severity = ResourceSeverity::Caution;
        memoryFinding.message = EngineResourceAdvisor::tr(
            "ハッシュ設定 (%1) が搭載メモリ (%2) の半分を超えています。"
            "他のアプリや2エンジン同時起動時にメモリ不足になる場合があります。")
            .arg(EngineResourceAdvisor::formatMemoryMb(totalHashMb),
                 EngineResourceAdvisor::formatSystemMemoryMb(totalRamMb));
    } else if (spec.availableMemoryMb > 0
               && totalHashMb > (spec.availableMemoryMb * 85) / 100
               && totalHashMb > 512) {
        memoryFinding.severity = ResourceSeverity::Caution;
        memoryFinding.message = EngineResourceAdvisor::tr(
            "ハッシュ設定 (%1) が現在の空きメモリ目安 (%2) に近い、または超えています。"
            "他のアプリを閉じるか値を下げることを検討してください。")
            .arg(EngineResourceAdvisor::formatMemoryMb(totalHashMb),
                 EngineResourceAdvisor::formatSystemMemoryMb(spec.availableMemoryMb));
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

OptionResourceKind EngineResourceAdvisor::classifyOption(const EngineOption& option)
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

bool EngineResourceAdvisor::hasManagedOptions(const QList<EngineOption>& options)
{
    for (const EngineOption& option : options) {
        if (classifyOption(option) != OptionResourceKind::None) return true;
    }
    return false;
}

QString EngineResourceAdvisor::profileKey(EngineResourceProfile profile)
{
    switch (profile) {
    case EngineResourceProfile::Performance:
        return QStringLiteral("performance");
    case EngineResourceProfile::Light:
        return QStringLiteral("light");
    case EngineResourceProfile::Default:
        return QStringLiteral("default");
    case EngineResourceProfile::Balanced:
    default:
        return QStringLiteral("balanced");
    }
}

EngineResourceProfile EngineResourceAdvisor::profileFromKey(const QString& key)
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

QList<EngineResourceProfile> EngineResourceAdvisor::profiles()
{
    return {EngineResourceProfile::Default, EngineResourceProfile::Light,
            EngineResourceProfile::Balanced, EngineResourceProfile::Performance};
}

QString EngineResourceAdvisor::profileDisplayName(EngineResourceProfile profile)
{
    switch (profile) {
    case EngineResourceProfile::Performance:
        return tr("性能重視");
    case EngineResourceProfile::Light:
        return tr("軽め");
    case EngineResourceProfile::Default:
        return tr("デフォルト");
    case EngineResourceProfile::Balanced:
    default:
        return tr("標準");
    }
}

QString EngineResourceAdvisor::profileDescription(EngineResourceProfile profile)
{
    switch (profile) {
    case EngineResourceProfile::Performance:
        return tr("検討・棋譜解析向けです。PCの余力を多く使います。");
    case EngineResourceProfile::Light:
        return tr("エンジン同士の対局や、ほかの作業と並行するとき向けです。");
    case EngineResourceProfile::Default:
        return tr("エンジンが報告する既定値に戻します。");
    case EngineResourceProfile::Balanced:
    default:
        return tr("通常の対局・日常の利用向けです。");
    }
}

QList<OptionRecommendation> EngineResourceAdvisor::recommend(const SystemSpec& spec,
                                                             const QList<EngineOption>& options,
                                                             EngineResourceProfile profile)
{
    if (profile == EngineResourceProfile::Default) return recommendDefaults(options);

    QList<OptionRecommendation> recommendations;

    const int recommendedThreads = spec.hasCpuInfo() ? recommendThreadsCount(spec, profile) : 0;
    const qint64 totalHashBudgetMb = spec.hasMemoryInfo() ? computeHashBudgetMb(spec, profile) : 0;

    // 補助ハッシュ（EvalHash 等）の推奨値を先に集計し、主ハッシュとの合算が予算を超えないようにする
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

    const qint64 mainBudgetMb = std::max(kMinRecommendedHashMb, totalHashBudgetMb - totalAuxRecommendedMb);
    const qint64 recommendedMainHashMb = spec.hasMemoryInfo()
        ? floorPowerOfTwo(mainBudgetMb, kMinRecommendedHashMb)
        : 0;

    for (const EngineOption& option : options) {
        const OptionResourceKind kind = classifyOption(option);
        if (kind == OptionResourceKind::None) continue;

        bool ok = false;
        const qint64 current = option.currentValue.toLongLong(&ok);
        const qint64 currentVal = ok ? current : 0;

        if (kind == OptionResourceKind::Threads && spec.hasCpuInfo()) {
            const qint64 rec = clampToOptionRange(option, recommendedThreads);
            recommendations.append({option.name, kind, currentVal, rec});
        } else if (kind == OptionResourceKind::MainHash && spec.hasMemoryInfo()) {
            const qint64 rec = clampToOptionRange(option, recommendedMainHashMb);
            recommendations.append({option.name, kind, currentVal, rec});
        } else if (kind == OptionResourceKind::AuxHash && spec.hasMemoryInfo()) {
            const qint64 rec = auxValues.value(option.name, kMinRecommendedHashMb);
            recommendations.append({option.name, kind, currentVal, rec});
        }
    }

    return recommendations;
}

ResourceAssessment EngineResourceAdvisor::evaluate(const SystemSpec& spec,
                                                   const QList<EngineOption>& options,
                                                   const QHash<QString, qint64>& currentValues,
                                                   bool ponderEnabled)
{
    ResourceAssessment assessment;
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

QString EngineResourceAdvisor::formatMemoryMb(qint64 memoryMb)
{
    if (memoryMb >= 1024) {
        const double gb = static_cast<double>(memoryMb) / 1024.0;
        return tr("%1 MB (%2 GB)").arg(memoryMb).arg(gb, 0, 'f', 1);
    }
    return tr("%1 MB").arg(memoryMb);
}

QString EngineResourceAdvisor::formatSystemMemoryMb(qint64 memoryMb)
{
    if (memoryMb >= 1024) {
        const double gb = static_cast<double>(memoryMb) / 1024.0;
        return tr("%1 GB").arg(gb, 0, 'f', 1);
    }
    return tr("%1 MB").arg(memoryMb);
}

QString EngineResourceAdvisor::formatOptionValue(OptionResourceKind kind, qint64 value)
{
    if (kind == OptionResourceKind::MainHash || kind == OptionResourceKind::AuxHash) {
        return tr("%1 MB").arg(value);
    }
    return QString::number(value);
}

QString EngineResourceAdvisor::formatConfirmMessage(const ResourceAssessment& assessment)
{
    QStringList lines;
    lines.append(tr("現在の設定は、このPCのスペック上限を超えています。"));
    lines.append(QString());
    for (const ResourceFinding& finding : assessment.summaryFindings) {
        if (finding.severity == ResourceSeverity::Danger) {
            lines.append(tr("・%1").arg(finding.message));
        }
    }
    lines.append(QString());
    lines.append(tr("このまま設定を適用すると、動作が不安定になったりメモリ不足で終了する可能性があります。続行しますか？"));
    return lines.join(QLatin1Char('\n'));
}
