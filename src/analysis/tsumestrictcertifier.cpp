/// @file tsumestrictcertifier.cpp
/// @brief 長手数詰将棋の厳密証明ジョブの実装（TsumeCertificationPipeline へのポリシー委譲）

#include "tsumestrictcertifier.h"

namespace {
TsumeCertificationPipeline::Policy toPipelinePolicy(const TsumeStrictCertifier::Settings& settings)
{
    TsumeCertificationPipeline::Policy p;
    p.targetMoves = settings.targetMoves;
    p.totalBudgetMs = settings.totalBudgetMs;
    p.queryMaxMs = settings.queryMaxMs;
    p.verifyBudgetMs = settings.totalBudgetMs;
    p.verifyQueryMaxMs = settings.queryMaxMs;
    p.allowFinalMoveAlternatives = settings.allowFinalMoveAlternatives;
    p.requireNoSurplus = settings.requireNoSurplus;
    p.strictMinLength = settings.strictMinLength;
    p.maxVisitedNodes = settings.maxVisitedNodes;
    p.maxCacheEntries = settings.maxCacheEntries;
    p.validateInputOnStart = true;
    p.countCheckBaseFailureAsRejected = true;
    p.trimPreScreenSliceMs = 20;
    return p;
}
} // namespace

TsumeStrictCertifier::TsumeStrictCertifier(const QString& sfen, const Settings& settings)
    : m_pipeline(std::make_unique<TsumeCertificationPipeline>(sfen, toPipelinePolicy(settings)))
{
}

TsumeStrictCertifier::TsumeStrictCertifier(std::unique_ptr<TsumeCertificationPipeline> pipeline)
    : m_pipeline(std::move(pipeline))
{
}

TsumeStrictCertifier::~TsumeStrictCertifier() = default;

std::unique_ptr<TsumeStrictCertifier> TsumeStrictCertifier::fromJson(const QJsonObject& json,
                                                                     const Settings& settings,
                                                                     TsumeMateCache* sharedCache)
{
    auto pipeline = TsumeCertificationPipeline::fromJson(json, toPipelinePolicy(settings), sharedCache);
    if (!pipeline) return nullptr;
    return std::unique_ptr<TsumeStrictCertifier>(new TsumeStrictCertifier(std::move(pipeline)));
}
