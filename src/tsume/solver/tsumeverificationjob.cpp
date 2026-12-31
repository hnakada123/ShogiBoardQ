/// @file tsumeverificationjob.cpp
/// @brief 唯一解の検査を総予算つきの問い合わせとして進める処理の実装

#include "tsumeverificationjob.h"

#include <algorithm>

TsumeVerificationJob::TsumeVerificationJob(const QString& sfen, int targetMoves,
                                           const TsumeshogiVerifier::Options& options, qint64 budgetMs,
                                           int queryMaxMs, OnTimeout onTimeout)
    : m_answers(options.maxCacheEntries > 0 ? static_cast<std::size_t>(options.maxCacheEntries) : 0)
    , m_sfen(sfen)
    , m_targetMoves(targetMoves)
    , m_options(options)
    , m_budgetMs(budgetMs)
    , m_queryMaxMs(std::max(1, queryMaxMs))
    , m_onTimeout(onTimeout)
{
    startPass();
}

void TsumeVerificationJob::startPass()
{
    m_hasUnanswered = false;
    m_verifier.start(m_sfen, m_targetMoves, m_options);
    if (m_onTimeout == OnTimeout::RetryLonger) m_verifier.attachSharedCache(&m_answers);
}

bool TsumeVerificationJob::retryWithLongerLimit()
{
    if (m_onTimeout != OnTimeout::RetryLonger || m_aborted || !m_hasUnanswered
        || m_verifier.result().status != TsumeshogiVerifier::Status::Unknown) {
        return false;
    }
    const qint64 remaining = m_budgetMs - m_spentMs;
    if (remaining <= m_queryMaxMs) return false;   // 残りの時間では、答えの出なかった上限より長く調べられない
    m_queryMaxMs = static_cast<int>(std::min<qint64>(remaining, static_cast<qint64>(m_queryMaxMs) * kRetryFactor));
    startPass();
    return true;
}

void TsumeVerificationJob::abort()
{
    m_aborted = true;
    m_verifier.abort();
}

std::optional<MateQuery> TsumeVerificationJob::nextQuery()
{
    if (m_spentMs >= m_budgetMs) m_verifier.abort();
    QString sfen = m_verifier.nextPosition();
    if (retryWithLongerLimit()) sfen = m_verifier.nextPosition();
    if (isDone() || sfen.isEmpty()) return std::nullopt;
    const qint64 remaining = m_budgetMs - m_spentMs;
    if (remaining <= 0) {
        m_verifier.abort();
        return std::nullopt;
    }
    ++m_queries;
    return MateQuery{sfen, static_cast<int>(std::min<qint64>(remaining, m_queryMaxMs))};
}

void TsumeVerificationJob::submit(const MateAnswer& answer, qint64 elapsedMs)
{
    m_spentMs += std::max<qint64>(0, elapsedMs);
    if (answer.kind == MateAnswer::Kind::Unknown) m_hasUnanswered = true;
    switch (answer.kind) {
    case MateAnswer::Kind::Mate: m_verifier.submit(TsumeshogiVerifier::Reply::Mate, answer.pv); return;
    case MateAnswer::Kind::NoMate: m_verifier.submit(TsumeshogiVerifier::Reply::NoMate); return;
    case MateAnswer::Kind::TooLong:
    case MateAnswer::Kind::Unknown:
    case MateAnswer::Kind::Unsupported: m_verifier.submit(TsumeshogiVerifier::Reply::Unknown); return;
    }
}

bool TsumeVerificationJob::isDone() const
{
    return m_verifier.result().status != TsumeshogiVerifier::Status::Running;
}
