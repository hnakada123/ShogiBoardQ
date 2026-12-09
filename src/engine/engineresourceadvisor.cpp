/// @file engineresourceadvisor.cpp
/// @brief EngineResourcePolicy と EngineResourceText を束ねるファサード実装

#include "engineresourceadvisor.h"

#include "engineresourcetext.h"

namespace {

ResourceFinding toResourceFinding(const EngineResourcePolicy::PolicyFinding& finding)
{
    return {finding.optionName, finding.kind, finding.severity, EngineResourceText::formatFinding(finding)};
}

} // namespace

OptionResourceKind EngineResourceAdvisor::classifyOption(const EngineOption& option)
{
    return EngineResourcePolicy::classifyOption(option);
}

bool EngineResourceAdvisor::hasManagedOptions(const QList<EngineOption>& options)
{
    return EngineResourcePolicy::hasManagedOptions(options);
}

QString EngineResourceAdvisor::profileKey(EngineResourceProfile profile)
{
    return EngineResourcePolicy::profileKey(profile);
}

EngineResourceProfile EngineResourceAdvisor::profileFromKey(const QString& key)
{
    return EngineResourcePolicy::profileFromKey(key);
}

QList<EngineResourceProfile> EngineResourceAdvisor::profiles()
{
    return EngineResourcePolicy::profiles();
}

QString EngineResourceAdvisor::profileDisplayName(EngineResourceProfile profile)
{
    return EngineResourceText::profileDisplayName(profile);
}

QString EngineResourceAdvisor::profileDescription(EngineResourceProfile profile)
{
    return EngineResourceText::profileDescription(profile);
}

QList<OptionRecommendation> EngineResourceAdvisor::recommend(const SystemSpec& spec,
                                                             const QList<EngineOption>& options,
                                                             EngineResourceProfile profile)
{
    return EngineResourcePolicy::recommend(spec, options, profile);
}

ResourceAssessment EngineResourceAdvisor::evaluate(const SystemSpec& spec,
                                                   const QList<EngineOption>& options,
                                                   const QHash<QString, qint64>& currentValues,
                                                   bool ponderEnabled)
{
    const EngineResourcePolicy::PolicyAssessment raw =
        EngineResourcePolicy::evaluate(spec, options, currentValues, ponderEnabled);

    ResourceAssessment assessment;
    assessment.maxSeverity = raw.maxSeverity;
    assessment.estimatedHashMb = raw.estimatedHashMb;
    assessment.configuredThreads = raw.configuredThreads;
    assessment.summaryFindings.reserve(raw.summaryFindings.size());
    for (const auto& finding : raw.summaryFindings) {
        assessment.summaryFindings.append(toResourceFinding(finding));
    }
    assessment.optionFindings.reserve(raw.optionFindings.size());
    for (auto it = raw.optionFindings.cbegin(); it != raw.optionFindings.cend(); ++it) {
        assessment.optionFindings.insert(it.key(), toResourceFinding(it.value()));
    }
    return assessment;
}

QString EngineResourceAdvisor::formatMemoryMb(qint64 memoryMb)
{
    return EngineResourceText::formatMemoryMb(memoryMb);
}

QString EngineResourceAdvisor::formatSystemMemoryMb(qint64 memoryMb)
{
    return EngineResourceText::formatSystemMemoryMb(memoryMb);
}

QString EngineResourceAdvisor::formatOptionValue(OptionResourceKind kind, qint64 value)
{
    return EngineResourceText::formatOptionValue(kind, value);
}

QString EngineResourceAdvisor::formatConfirmMessage(const ResourceAssessment& assessment)
{
    return EngineResourceText::formatConfirmMessage(assessment);
}
