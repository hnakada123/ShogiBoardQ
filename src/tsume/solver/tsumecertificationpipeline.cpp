/// @file tsumecertificationpipeline.cpp
/// @brief 候補局面の 4 段階認証パイプラインの実装

#include "tsumecertificationpipeline.h"

#include "tsumecertificationserializer.h"
#include "tsumegeneratorlimits.h"
#include "tsumeimmunefilter.h"
#include "tsumelocalsolver.h"
#include "tsumepositionops.h"

#include <QElapsedTimer>
#include <QJsonArray>

#include <algorithm>

namespace {

constexpr TsumeLocalSolver::ScreenLimits kTrimScreenLimits{20, 5, 2};

/// エンジンの詰みの答えは、手順が sfen からの詰み手順として正しいときだけ使う。正しくなければ判定不能にする
MateAnswer checkedAnswer(const QString& sfen, const MateAnswer& answer)
{
    if (answer.kind != MateAnswer::Kind::Mate || TsumePositionOps::validateMateLine(sfen, answer.pv).valid) {
        return answer;
    }
    MateAnswer unknown;
    unknown.kind = MateAnswer::Kind::Unknown;
    return unknown;
}

} // namespace

TsumeCertificationPipeline::TsumeCertificationPipeline()
    : m_cancelFlag(makeCancelFlag())
{
}

TsumeCertificationPipeline::TsumeCertificationPipeline(const QString& sfen, const Policy& policy)
    : m_policy(policy)
    , m_candidateSfen(sfen)
    , m_ownedCache(policy.rules.maxCacheEntries > 0 ? static_cast<std::size_t>(policy.rules.maxCacheEntries) : 0)
    , m_cancelFlag(makeCancelFlag())
    , m_resolvedTarget(policy.target.targetMoves > 0 ? policy.target.targetMoves : 0)
{
    const bool targetValid = (m_policy.target.targetMoves > 0)
        ? TsumeGeneratorLimits::isTargetMoves(m_policy.target.targetMoves)
        : (m_policy.target.minTargetMoves >= 1 && m_policy.target.minTargetMoves <= m_policy.target.maxTargetMoves
           && m_policy.target.maxTargetMoves <= TsumeGeneratorLimits::kMaxTargetMoves);
    if (m_policy.rules.validateInputOnStart
        && (!targetValid
            || m_candidateSfen.isEmpty()
            || TsumePositionOps::isDefenderKingInCheck(m_candidateSfen))) {
        reject(RejectionReason::Invalid, false);
    }
}

TsumeCertificationPipeline::~TsumeCertificationPipeline() = default;

TsumeLocalSolver& TsumeCertificationPipeline::localSolver()
{
    if (m_sharedSolver) return *m_sharedSolver;
    if (!m_ownedSolver) m_ownedSolver = std::make_unique<TsumeLocalSolver>();
    return *m_ownedSolver;
}

QString TsumeCertificationPipeline::stageName(Stage stage)
{
    switch (stage) {
    case Stage::CheckBase: return QStringLiteral("check_base");
    case Stage::VerifyBase: return QStringLiteral("verify_base");
    case Stage::TrimProbe: return QStringLiteral("trim_probe");
    case Stage::VerifyTrimmed: return QStringLiteral("verify_trimmed");
    case Stage::Certified: return QStringLiteral("certified");
    case Stage::Rejected: return QStringLiteral("rejected");
    }
    return QStringLiteral("unknown");
}

QString TsumeCertificationPipeline::rejectionReasonName(RejectionReason reason)
{
    switch (reason) {
    case RejectionReason::None: return QStringLiteral("none");
    case RejectionReason::Invalid: return QStringLiteral("invalid");
    case RejectionReason::WrongLength: return QStringLiteral("wrong_length");
    case RejectionReason::NoMate: return QStringLiteral("nomate");
    case RejectionReason::Multiple: return QStringLiteral("multiple");
    case RejectionReason::Surplus: return QStringLiteral("surplus");
    case RejectionReason::ImmuneFiltered: return QStringLiteral("immune_filtered");
    case RejectionReason::Inconclusive: return QStringLiteral("inconclusive");
    }
    return QStringLiteral("unknown");
}

void TsumeCertificationPipeline::attachSharedCache(TsumeMateCache* cache)
{
    m_sharedCache = cache;
    if (m_verification) m_verification->verifier().attachSharedCache(&activeCache());
}

void TsumeCertificationPipeline::attachLocalSolver(TsumeLocalSolver* solver)
{
    m_sharedSolver = solver;
}

void TsumeCertificationPipeline::seedVerifiedCache(const std::map<std::string, TsumeMateCache::Entry>& entries)
{
    activeCache().importFromMap(entries);
    if (m_verification) m_verification->verifier().attachSharedCache(&activeCache());
}

bool TsumeCertificationPipeline::budgetExhausted() const
{
    return m_policy.budget.totalBudgetMs > 0 && m_spentMs >= m_policy.budget.totalBudgetMs;
}

qint64 TsumeCertificationPipeline::remainingBudgetMs() const
{
    if (m_policy.budget.totalBudgetMs <= 0) return m_policy.budget.verifyBudgetMs;
    return std::max<qint64>(0, m_policy.budget.totalBudgetMs - m_spentMs);
}

int TsumeCertificationPipeline::queryLimitMs() const
{
    if (m_policy.budget.totalBudgetMs <= 0) return std::max(1, m_policy.budget.queryMaxMs);
    const qint64 rem = remainingBudgetMs();
    if (rem <= 0) return 0;
    return static_cast<int>(std::min<qint64>(std::max(1, m_policy.budget.queryMaxMs), rem));
}

void TsumeCertificationPipeline::abort()
{
    if (m_cancelFlag) m_cancelFlag->store(true, std::memory_order_relaxed);
    m_verification.reset();
    m_outcome.reset();
    m_stage = Stage::Rejected;
    if (m_rejectionReason == RejectionReason::None) m_rejectionReason = RejectionReason::Inconclusive;
}

TsumeCertificationPipeline::StepResult TsumeCertificationPipeline::step()
{
    if (isDone()) return Finished{};
    if (budgetExhausted()) {
        reject(RejectionReason::Inconclusive);
        return Finished{};
    }

    switch (m_stage) {
    case Stage::CheckBase: {
        const int limit = queryLimitMs();
        if (limit <= 0) {
            reject(RejectionReason::Inconclusive);
            return Finished{};
        }
        return MateQuery{m_candidateSfen, limit, m_policy.rules.strictMinLength, false,
                         m_policy.driver.baseSearchMaxPlies};
    }
    case Stage::VerifyBase:
    case Stage::VerifyTrimmed: {
        if (!m_verification) {
            reject(RejectionReason::Inconclusive);
            return Finished{};
        }
        const std::optional<MateQuery> query = m_verification->nextQuery();
        if (m_verification->isDone()) {
            finishVerification();
            return isDone() ? StepResult{Finished{}} : step();
        }
        if (query) return *query;
        return YieldSlice{};
    }
    case Stage::TrimProbe:
        return stepTrimQuery();
    case Stage::Certified:
    case Stage::Rejected:
        break;
    }
    return Finished{};
}

std::optional<MateQuery> TsumeCertificationPipeline::nextQuery()
{
    const StepResult res = step();
    if (const auto* query = std::get_if<MateQuery>(&res)) return *query;
    return std::nullopt;
}

void TsumeCertificationPipeline::submit(const MateAnswer& answer, qint64 elapsedMs)
{
    if (isDone()) return;
    ++m_queries;
    m_spentMs += std::max<qint64>(0, elapsedMs);

    switch (m_stage) {
    case Stage::CheckBase: {
        const MateAnswer checked = checkedAnswer(m_candidateSfen, answer);
        recordCache(m_candidateSfen, checked);
        onCheckBaseAnswer(checked);
        return;
    }
    case Stage::VerifyBase:
    case Stage::VerifyTrimmed:
        if (!m_verification) {
            reject(RejectionReason::Inconclusive);
            return;
        }
        m_verification->submit(answer, elapsedMs);
        if (m_verification->isDone()) finishVerification();
        return;
    case Stage::TrimProbe: {
        const MateAnswer checked = checkedAnswer(m_trimSfen, answer);
        recordCache(m_trimSfen, checked);
        onTrimProbeAnswer(checked);
        return;
    }
    case Stage::Certified:
    case Stage::Rejected:
        return;
    }
}

void TsumeCertificationPipeline::recordCache(const QString& sfen, const MateAnswer& answer)
{
    if (sfen.isEmpty()) return;
    if (answer.kind == MateAnswer::Kind::Mate) {
        activeCache().insert(sfen.toStdString(),
                             TsumeMateCache::Entry{TsumeMateCache::Reply::Mate, static_cast<int>(answer.pv.size())});
    } else if (answer.kind == MateAnswer::Kind::NoMate) {
        activeCache().insert(sfen.toStdString(),
                             TsumeMateCache::Entry{TsumeMateCache::Reply::NoMate, 0});
    }
}

void TsumeCertificationPipeline::onCheckBaseAnswer(const MateAnswer& answer)
{
    const bool countStat = m_policy.rules.countCheckBaseFailureAsRejected;
    switch (answer.kind) {
    case MateAnswer::Kind::Mate: {
        const int plies = static_cast<int>(answer.pv.size());
        const bool lengthOk = (m_policy.target.targetMoves > 0)
            ? (plies == m_policy.target.targetMoves)
            : (TsumeGeneratorLimits::isTargetMoves(plies)
               && plies >= m_policy.target.minTargetMoves && plies <= m_policy.target.maxTargetMoves);
        if (!lengthOk) {
            reject(RejectionReason::WrongLength, countStat);
            return;
        }
        m_resolvedTarget = plies;
        if (m_policy.driver.immuneLibrary != nullptr) {
            const auto conf = TsumeImmuneFilter::detectSoundConfluence(
                m_candidateSfen, answer.pv, true, m_policy.rules.allowFinalMoveAlternatives);
            if (conf.isValid()
                || m_policy.driver.immuneLibrary->matchesLine(m_candidateSfen, answer.pv,
                                                              m_policy.rules.allowFinalMoveAlternatives)) {
                reject(RejectionReason::ImmuneFiltered, false);
                return;
            }
        }
        m_passedLengthCheck = true;
        startVerification(m_candidateSfen, Stage::VerifyBase);
        return;
    }
    case MateAnswer::Kind::NoMate:
        reject(RejectionReason::NoMate, countStat);
        return;
    case MateAnswer::Kind::TooLong:
        reject(RejectionReason::WrongLength, countStat);
        return;
    case MateAnswer::Kind::Unknown:
    case MateAnswer::Kind::Unsupported:
        reject(RejectionReason::Inconclusive, countStat);
        return;
    }
}

void TsumeCertificationPipeline::startVerification(const QString& sfen, Stage stage)
{
    m_stage = stage;
    TsumeshogiVerifier::Options opts;
    opts.allowFinalMoveAlternatives = m_policy.rules.allowFinalMoveAlternatives;
    opts.requireNoSurplus = m_policy.rules.requireNoSurplus;
    opts.maxVisitedNodes = m_policy.rules.maxVisitedNodes;
    opts.maxCacheEntries = m_policy.rules.maxCacheEntries;
    opts.skipImmediateMateQueries = true;

    const qint64 verifyBudget = remainingBudgetMs();
    const int perQueryMax = m_policy.budget.totalBudgetMs > 0
        ? std::max(1, m_policy.budget.queryMaxMs)
        : std::max(1, m_policy.budget.verifyQueryMaxMs);
    m_verification = std::make_unique<TsumeVerificationJob>(sfen, m_resolvedTarget, opts, verifyBudget, perQueryMax);
    m_verification->verifier().attachSharedCache(&activeCache());
}

void TsumeCertificationPipeline::finishVerification()
{
    using Status = TsumeshogiVerifier::Status;
    const TsumeshogiVerifier::Result result = m_verification->result();
    const QString sfen = m_verification->sfen();
    const bool trimmed = (m_stage == Stage::VerifyTrimmed);
    m_verification.reset();

    if (result.status == Status::Unique) {
        startTrimming(sfen, result.pv, trimmed);
        return;
    }

    if (!trimmed) {
        switch (result.status) {
        case Status::Multiple:
            if (!result.cookMove.isEmpty()) m_cookInfo = result.cookInfo();
            reject(RejectionReason::Multiple);
            return;
        case Status::Surplus:
            reject(RejectionReason::Surplus);
            return;
        case Status::NoMate:
            reject(RejectionReason::NoMate);
            return;
        case Status::WrongLength:
            reject(RejectionReason::WrongLength);
            return;
        case Status::Invalid:
            reject(RejectionReason::Invalid);
            return;
        case Status::Running:
        case Status::Unique:
        case Status::Unknown:
            reject(RejectionReason::Inconclusive);
            return;
        }
    }

    if (result.status == Status::Unknown || result.status == Status::Invalid || result.status == Status::WrongLength
        || (result.status == Status::NoMate && m_trimProvenInTarget)) {
        reject(RejectionReason::Inconclusive);
        return;
    }
    ++m_rejectedCount;
    ++m_trimIndex;
    m_stage = Stage::TrimProbe;
}

void TsumeCertificationPipeline::startTrimming(const QString& sfen, const QStringList& pv, bool incrementRemoved)
{
    if (incrementRemoved) ++m_removedPieces;
    m_stage = Stage::TrimProbe;
    m_baseSfen = sfen;
    m_basePv = pv;
    m_trimPositions = TsumePositionOps::onePieceRemovedSfens(sfen);
    m_trimIndex = 0;
    m_trimSfen.clear();
    m_trimProvenInTarget = false;
}

TsumeCertificationPipeline::StepResult TsumeCertificationPipeline::stepTrimQuery()
{
    QElapsedTimer sliceTimer;
    if (m_policy.budget.trimPreScreenSliceMs > 0) sliceTimer.start();

    while (m_trimIndex < m_trimPositions.size()) {
        if (m_cancelFlag && m_cancelFlag->load(std::memory_order_relaxed)) {
            reject(RejectionReason::Inconclusive);
            return Finished{};
        }
        const QString sfen = m_trimPositions.at(m_trimIndex);
        if (TsumePositionOps::isDefenderKingInCheck(sfen)) {
            ++m_trimIndex;
            continue;
        }

        if (const TsumeMateCache::Entry* cached = activeCache().find(sfen.toStdString())) {
            if (cached->reply == TsumeMateCache::Reply::NoMate) {
                ++m_trimIndex;
                continue;
            }
        }

        auto verdict = TsumeLocalSolver::ScreenVerdict::Unknown;
        if (!m_policy.driver.skipLocalTrimPreScreen) {
            verdict = localSolver().screenForTarget(sfen, m_resolvedTarget, kTrimScreenLimits, *m_cancelFlag, 1);
            if (verdict == TsumeLocalSolver::ScreenVerdict::NotMateInTarget) {
                ++m_trimIndex;
                if (m_policy.budget.trimPreScreenSliceMs > 0
                    && sliceTimer.elapsed() >= m_policy.budget.trimPreScreenSliceMs) {
                    return YieldSlice{};
                }
                continue;
            }
            if (verdict == TsumeLocalSolver::ScreenVerdict::MultipleFirstMoves) {
                ++m_rejectedCount;
                ++m_trimIndex;
                if (m_policy.budget.trimPreScreenSliceMs > 0
                    && sliceTimer.elapsed() >= m_policy.budget.trimPreScreenSliceMs) {
                    return YieldSlice{};
                }
                continue;
            }
        }
        const int limit = queryLimitMs();
        if (limit <= 0) {
            reject(RejectionReason::Inconclusive);
            return Finished{};
        }
        m_trimSfen = sfen;
        m_trimProvenInTarget = (verdict == TsumeLocalSolver::ScreenVerdict::Candidate);
        return MateQuery{sfen, limit, m_policy.rules.strictMinLength, false,
                         m_policy.driver.boundTrimProbePlies ? m_resolvedTarget : 0};
    }

    m_outcome = Outcome{m_baseSfen, m_basePv, m_removedPieces, m_queries, m_spentMs};
    m_stage = Stage::Certified;
    return Finished{};
}

void TsumeCertificationPipeline::onTrimProbeAnswer(const MateAnswer& answer)
{
    switch (answer.kind) {
    case MateAnswer::Kind::Mate:
        if (answer.pv.size() != m_resolvedTarget) {
            if (m_policy.rules.strictMinLength) {
                ++m_trimIndex;
                return;
            }
            reject(RejectionReason::Inconclusive);
            return;
        }
        startVerification(m_trimSfen, Stage::VerifyTrimmed);
        return;
    case MateAnswer::Kind::NoMate:
        if (m_trimProvenInTarget) {
            reject(RejectionReason::Inconclusive);
            return;
        }
        ++m_trimIndex;
        return;
    case MateAnswer::Kind::TooLong:
        if (m_trimProvenInTarget) {
            reject(RejectionReason::Inconclusive);
            return;
        }
        ++m_trimIndex;
        return;
    case MateAnswer::Kind::Unknown:
    case MateAnswer::Kind::Unsupported:
        reject(RejectionReason::Inconclusive);
        return;
    }
}

void TsumeCertificationPipeline::reject(RejectionReason reason, bool countStat)
{
    if (countStat) {
        ++m_rejectedCount;
        if (reason == RejectionReason::Inconclusive) ++m_inconclusiveCount;
    }
    m_verification.reset();
    m_rejectionReason = reason;
    m_stage = Stage::Rejected;
}

QJsonObject TsumeCertificationPipeline::toJson() const
{
    return TsumeCertificationSerializer::toJson(*this);
}

std::unique_ptr<TsumeCertificationPipeline> TsumeCertificationPipeline::fromJson(
    const QJsonObject& json, const Policy& policy, TsumeMateCache* sharedCache)
{
    return TsumeCertificationSerializer::fromJson(json, policy, sharedCache);
}

TsumeCertificationPipeline::Snapshot TsumeCertificationPipeline::exportSnapshot() const
{
    Snapshot snap;
    snap.stage = m_stage;
    snap.candidateSfen = m_candidateSfen;
    snap.resolvedTarget = m_resolvedTarget;
    snap.baseSfen = m_baseSfen;
    snap.basePv = m_basePv;
    snap.trimIndex = m_trimIndex;
    snap.trimSfen = m_trimSfen;
    snap.trimProvenInTarget = m_trimProvenInTarget;
    snap.removedPieces = m_removedPieces;
    snap.queries = m_queries;
    snap.spentMs = m_spentMs;
    if (!m_sharedCache) {
        snap.includeOwnedCache = true;
        snap.ownedCacheJson = m_ownedCache.toJson();
    }
    return snap;
}

std::unique_ptr<TsumeCertificationPipeline> TsumeCertificationPipeline::restoreSnapshot(
    const Snapshot& snap, const Policy& policy, TsumeMateCache* sharedCache,
    bool hasVerifiedCacheJson, const QJsonArray& verifiedCacheJson)
{
    std::unique_ptr<TsumeCertificationPipeline> job(new TsumeCertificationPipeline());
    job->m_policy = policy;
    if (policy.target.targetMoves > 0) {
        job->m_resolvedTarget = policy.target.targetMoves;
    } else if (TsumeGeneratorLimits::isTargetMoves(snap.resolvedTarget)
               && snap.resolvedTarget >= policy.target.minTargetMoves
               && snap.resolvedTarget <= policy.target.maxTargetMoves) {
        job->m_resolvedTarget = snap.resolvedTarget;
    } else {
        job->m_resolvedTarget = 0;
    }
    job->m_ownedCache.setMaxEntries(
        policy.rules.maxCacheEntries > 0 ? static_cast<std::size_t>(policy.rules.maxCacheEntries) : 0);
    job->m_sharedCache = sharedCache;
    job->m_candidateSfen = snap.candidateSfen;
    job->m_queries = snap.queries;
    job->m_spentMs = snap.spentMs;
    if (hasVerifiedCacheJson) job->activeCache().loadJson(verifiedCacheJson);

    const int basePlies = static_cast<int>(snap.basePv.size());
    const bool baseLengthOk = (policy.target.targetMoves > 0)
        ? (basePlies == policy.target.targetMoves)
        : (TsumeGeneratorLimits::isTargetMoves(basePlies)
           && basePlies >= policy.target.minTargetMoves && basePlies <= policy.target.maxTargetMoves);
    const bool baseUsable = !snap.baseSfen.isEmpty() && baseLengthOk
        && TsumePositionOps::validateMateLine(snap.baseSfen, snap.basePv).valid;
    if (baseUsable) {
        job->m_resolvedTarget = basePlies;
        job->m_baseSfen = snap.baseSfen;
        job->m_basePv = snap.basePv;
        job->m_trimPositions = TsumePositionOps::onePieceRemovedSfens(snap.baseSfen);
        job->m_trimIndex = std::clamp(snap.trimIndex, 0, static_cast<int>(job->m_trimPositions.size()));
        job->m_trimProvenInTarget = snap.trimProvenInTarget;
        job->m_removedPieces = snap.removedPieces;
    }

    switch (snap.stage) {
    case Stage::CheckBase:
        job->m_stage = Stage::CheckBase;
        break;
    case Stage::VerifyBase:
        if (job->m_resolvedTarget > 0) {
            job->m_passedLengthCheck = true;
            job->startVerification(job->m_candidateSfen, Stage::VerifyBase);
        } else {
            job->m_stage = Stage::CheckBase;
        }
        break;
    case Stage::TrimProbe:
        if (baseUsable) {
            job->m_passedLengthCheck = true;
            job->m_stage = Stage::TrimProbe;
        } else {
            job->m_stage = Stage::CheckBase;
        }
        break;
    case Stage::VerifyTrimmed:
        if (baseUsable && !snap.trimSfen.isEmpty()
            && snap.trimSfen == job->m_trimPositions.value(job->m_trimIndex)) {
            job->m_trimSfen = snap.trimSfen;
            job->m_passedLengthCheck = true;
            job->startVerification(job->m_trimSfen, Stage::VerifyTrimmed);
        } else {
            job->m_baseSfen.clear();
            job->m_basePv.clear();
            job->m_trimPositions.clear();
            job->m_trimIndex = 0;
            job->m_removedPieces = 0;
            job->m_stage = Stage::CheckBase;
        }
        break;
    case Stage::Certified:
    case Stage::Rejected:
        return nullptr;
    }
    return job;
}
