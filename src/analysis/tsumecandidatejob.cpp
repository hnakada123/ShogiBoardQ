/// @file tsumecandidatejob.cpp
/// @brief 詰将棋の候補局面1つ分の処理の実装（TsumeCertificationPipeline へのポリシー委譲）

#include "tsumecandidatejob.h"

#include "tsumepositionops.h"

namespace {
TsumeCertificationPipeline::Policy toPipelinePolicy(const TsumeCandidateJob::Settings& settings)
{
    TsumeCertificationPipeline::Policy p;
    p.targetMoves = settings.targetMoves;
    p.totalBudgetMs = 0; // 各ステップ個別予算モード
    p.queryMaxMs = settings.timeoutMs;
    p.verifyBudgetMs = settings.timeoutMs;
    p.verifyQueryMaxMs = TsumeVerificationJob::kQueryMaxMs;
    p.allowFinalMoveAlternatives = settings.allowFinalMoveAlternatives;
    p.requireNoSurplus = false;
    p.strictMinLength = false;
    p.maxVisitedNodes = 10000;
    p.maxCacheEntries = 10000;
    p.validateInputOnStart = false;
    p.countCheckBaseFailureAsRejected = false;
    p.trimPreScreenSliceMs = 20;
    return p;
}
} // namespace

TsumeCandidateJob::TsumeCandidateJob(const QString& sfen, const Settings& settings)
    : m_pipeline(std::make_unique<TsumeCertificationPipeline>(sfen, toPipelinePolicy(settings)))
{
}

TsumeCandidateJob::~TsumeCandidateJob() = default;

void TsumeCandidateJob::abort()
{
    m_pipeline->abort();
    m_outcome.reset();
}

std::optional<MateQuery> TsumeCandidateJob::nextQuery()
{
    auto query = m_pipeline->nextQuery();
    syncOutcome();
    return query;
}

void TsumeCandidateJob::submit(const MateAnswer& answer, qint64 elapsedMs)
{
    m_pipeline->submit(answer, elapsedMs);
    syncOutcome();
}

TsumeCandidateJob::Stage TsumeCandidateJob::stage() const
{
    switch (m_pipeline->stage()) {
    case TsumeCertificationPipeline::Stage::CheckBase: return Stage::CheckLength;
    case TsumeCertificationPipeline::Stage::VerifyBase: return Stage::Verify;
    case TsumeCertificationPipeline::Stage::TrimProbe: return Stage::Trim;
    case TsumeCertificationPipeline::Stage::VerifyTrimmed: return Stage::VerifyTrimmed;
    case TsumeCertificationPipeline::Stage::Certified: return Stage::Accepted;
    case TsumeCertificationPipeline::Stage::Rejected: return Stage::Rejected;
    }
    return Stage::Rejected;
}

void TsumeCandidateJob::syncOutcome()
{
    if (m_pipeline->stage() == TsumeCertificationPipeline::Stage::Certified && m_pipeline->outcome()) {
        const auto& out = *m_pipeline->outcome();
        m_outcome = Outcome{out.sfen, out.pv};
    } else if (m_pipeline->stage() == TsumeCertificationPipeline::Stage::Rejected) {
        m_outcome.reset();
    }
}

QStringList TsumeCandidateJob::onePieceRemovedPositions(const QString& sfen)
{
    return TsumePositionOps::onePieceRemovedSfens(sfen);
}
