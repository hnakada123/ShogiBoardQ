/// @file tsumecertificationpipeline.cpp
/// @brief 候補局面の 4 段階認証パイプラインの実装

#include "tsumecertificationpipeline.h"

#include "tsumegeneratorlimits.h"
#include "tsumelocalsolver.h"
#include "tsumepositionops.h"

#include <QElapsedTimer>
#include <QJsonArray>

#include <algorithm>

namespace {
constexpr TsumeshogiCandidateScreener::Limits kTrimScreenLimits{20, 5, 2};
} // namespace

TsumeCertificationPipeline::TsumeCertificationPipeline()
    : m_cancelFlag(makeCancelFlag())
{
}

TsumeCertificationPipeline::TsumeCertificationPipeline(const QString& sfen, const Policy& policy)
    : m_policy(policy)
    , m_candidateSfen(sfen)
    , m_ownedCache(policy.maxCacheEntries > 0 ? static_cast<std::size_t>(policy.maxCacheEntries) : 0)
    , m_cancelFlag(makeCancelFlag())
{
    if (m_policy.validateInputOnStart
        && (!TsumeGeneratorLimits::isTargetMoves(m_policy.targetMoves)
            || m_candidateSfen.isEmpty()
            || TsumePositionOps::isDefenderKingInCheck(m_candidateSfen))) {
        reject(RejectionReason::Invalid, false);
    }
}

TsumeCertificationPipeline::~TsumeCertificationPipeline() = default;

TsumeLocalSolver& TsumeCertificationPipeline::localSolver()
{
    if (!m_localSolver) m_localSolver = std::make_unique<TsumeLocalSolver>();
    return *m_localSolver;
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
    case RejectionReason::Inconclusive: return QStringLiteral("inconclusive");
    }
    return QStringLiteral("unknown");
}

void TsumeCertificationPipeline::attachSharedCache(TsumeMateCache* cache)
{
    m_sharedCache = cache;
    if (m_verification) m_verification->verifier().attachSharedCache(&activeCache());
}

void TsumeCertificationPipeline::seedVerifiedCache(const std::map<std::string, TsumeMateCache::Entry>& entries)
{
    activeCache().importFromMap(entries);
    if (m_verification) m_verification->verifier().attachSharedCache(&activeCache());
}

bool TsumeCertificationPipeline::budgetExhausted() const
{
    return m_policy.totalBudgetMs > 0 && m_spentMs >= m_policy.totalBudgetMs;
}

qint64 TsumeCertificationPipeline::remainingBudgetMs() const
{
    if (m_policy.totalBudgetMs <= 0) return m_policy.verifyBudgetMs;
    return std::max<qint64>(0, m_policy.totalBudgetMs - m_spentMs);
}

int TsumeCertificationPipeline::queryLimitMs() const
{
    if (m_policy.totalBudgetMs <= 0) return std::max(1, m_policy.queryMaxMs);
    const qint64 rem = remainingBudgetMs();
    if (rem <= 0) return 0;
    return static_cast<int>(std::min<qint64>(std::max(1, m_policy.queryMaxMs), rem));
}

void TsumeCertificationPipeline::abort()
{
    if (m_cancelFlag) m_cancelFlag->store(true, std::memory_order_relaxed);
    m_verification.reset();
    m_outcome.reset();
    m_stage = Stage::Rejected;
    if (m_rejectionReason == RejectionReason::None) m_rejectionReason = RejectionReason::Inconclusive;
}

std::optional<MateQuery> TsumeCertificationPipeline::nextQuery()
{
    if (isDone()) return std::nullopt;
    if (budgetExhausted()) {
        reject(RejectionReason::Inconclusive);
        return std::nullopt;
    }

    switch (m_stage) {
    case Stage::CheckBase: {
        const int limit = queryLimitMs();
        if (limit <= 0) {
            reject(RejectionReason::Inconclusive);
            return std::nullopt;
        }
        return MateQuery{m_candidateSfen, limit, m_policy.strictMinLength, false};
    }
    case Stage::VerifyBase:
    case Stage::VerifyTrimmed: {
        if (!m_verification) {
            reject(RejectionReason::Inconclusive);
            return std::nullopt;
        }
        const std::optional<MateQuery> query = m_verification->nextQuery();
        if (m_verification->isDone()) {
            finishVerification();
            return isDone() ? std::nullopt : nextQuery();
        }
        return query;
    }
    case Stage::TrimProbe:
        return nextTrimQuery();
    case Stage::Certified:
    case Stage::Rejected:
        break;
    }
    return std::nullopt;
}

void TsumeCertificationPipeline::submit(const MateAnswer& answer, qint64 elapsedMs)
{
    if (isDone()) return;
    ++m_queries;
    m_spentMs += std::max<qint64>(0, elapsedMs);

    switch (m_stage) {
    case Stage::CheckBase:
        recordCache(m_candidateSfen, answer);
        onCheckBaseAnswer(answer);
        return;
    case Stage::VerifyBase:
    case Stage::VerifyTrimmed:
        if (!m_verification) {
            reject(RejectionReason::Inconclusive);
            return;
        }
        m_verification->submit(answer, elapsedMs);
        if (m_verification->isDone()) finishVerification();
        return;
    case Stage::TrimProbe:
        recordCache(m_trimSfen, answer);
        onTrimProbeAnswer(answer);
        return;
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
    const bool countStat = m_policy.countCheckBaseFailureAsRejected;
    if (answer.kind == MateAnswer::Kind::Mate) {
        if (answer.pv.size() != m_policy.targetMoves) {
            reject(RejectionReason::WrongLength, countStat);
            return;
        }
        m_passedLengthCheck = true;
        startVerification(m_candidateSfen, Stage::VerifyBase);
        return;
    }
    if (answer.kind == MateAnswer::Kind::NoMate) {
        reject(RejectionReason::NoMate, countStat);
        return;
    }
    reject(RejectionReason::Inconclusive, countStat);
}

void TsumeCertificationPipeline::startVerification(const QString& sfen, Stage stage)
{
    m_stage = stage;
    TsumeshogiVerifier::Options opts;
    opts.allowFinalMoveAlternatives = m_policy.allowFinalMoveAlternatives;
    opts.requireNoSurplus = m_policy.requireNoSurplus;
    opts.maxVisitedNodes = m_policy.maxVisitedNodes;
    opts.maxCacheEntries = m_policy.maxCacheEntries;
    opts.skipImmediateMateQueries = true;

    const qint64 verifyBudget = remainingBudgetMs();
    const int perQueryMax = m_policy.totalBudgetMs > 0
        ? std::max(1, m_policy.queryMaxMs)
        : std::max(1, m_policy.verifyQueryMaxMs);
    m_verification = std::make_unique<TsumeVerificationJob>(sfen, m_policy.targetMoves, opts, verifyBudget, perQueryMax);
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
            if (!result.cookMove.isEmpty()) {
                m_cookInfo = CookInfo{result.mainMove, result.cookMove, result.cookPly};
            }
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

    // 1 枚除去後の検証：判定不能・不整合は「その駒が必要である証明」にならないため全体を棄却
    if (result.status == Status::Unknown || result.status == Status::Invalid || result.status == Status::WrongLength
        || (result.status == Status::NoMate && m_trimProvenInTarget)) {
        reject(RejectionReason::Inconclusive);
        return;
    }
    // 余詰・駒余り・不詰になる除去は採らない（その駒は必要駒と確定）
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

std::optional<MateQuery> TsumeCertificationPipeline::nextTrimQuery()
{
    QElapsedTimer sliceTimer;
    if (m_policy.trimPreScreenSliceMs > 0) sliceTimer.start();

    while (m_trimIndex < m_trimPositions.size()) {
        if (m_cancelFlag && m_cancelFlag->load(std::memory_order_relaxed)) {
            reject(RejectionReason::Inconclusive);
            return std::nullopt;
        }
        const QString sfen = m_trimPositions.at(m_trimIndex);
        if (TsumePositionOps::isDefenderKingInCheck(sfen)) {
            ++m_trimIndex;
            continue;
        }

        // 共有キャッシュで既に不詰が確定していれば外部問い合わせを省略
        if (const TsumeMateCache::Entry* cached = activeCache().find(sfen.toStdString())) {
            if (cached->reply == TsumeMateCache::Reply::NoMate) {
                ++m_trimIndex;
                continue;
            }
        }

        const auto verdict = localSolver().screenForTarget(sfen, m_policy.targetMoves, kTrimScreenLimits,
                                                           *m_cancelFlag, 1);
        if (verdict == TsumeshogiCandidateScreener::Verdict::NotMateInTarget) {
            ++m_trimIndex;
            if (m_policy.trimPreScreenSliceMs > 0 && sliceTimer.elapsed() >= m_policy.trimPreScreenSliceMs) {
                return std::nullopt;
            }
            continue;
        }
        if (verdict == TsumeshogiCandidateScreener::Verdict::MultipleFirstMoves) {
            ++m_rejectedCount;
            ++m_trimIndex;
            if (m_policy.trimPreScreenSliceMs > 0 && sliceTimer.elapsed() >= m_policy.trimPreScreenSliceMs) {
                return std::nullopt;
            }
            continue;
        }
        const int limit = queryLimitMs();
        if (limit <= 0) {
            reject(RejectionReason::Inconclusive);
            return std::nullopt;
        }
        m_trimSfen = sfen;
        m_trimProvenInTarget = (verdict == TsumeshogiCandidateScreener::Verdict::Candidate);
        return MateQuery{sfen, limit, m_policy.strictMinLength, false};
    }

    // すべての 1 枚除去で確定判定を終えた局面だけを採択
    m_outcome = Outcome{m_baseSfen, m_basePv, m_removedPieces, m_queries, m_spentMs};
    m_stage = Stage::Certified;
    return std::nullopt;
}

void TsumeCertificationPipeline::onTrimProbeAnswer(const MateAnswer& answer)
{
    switch (answer.kind) {
    case MateAnswer::Kind::Mate:
        if (answer.pv.size() != m_policy.targetMoves) {
            if (m_policy.strictMinLength) {
                // 自然終了した MinLength で目標手数未満または超過と確定 → 目標手数では成立しない（必要駒）
                ++m_trimIndex;
                return;
            }
            // 時間打ち切りありの通常探索では長さ違いは最短手数変更の証明にならないため棄却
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
    QJsonObject obj;
    obj[QStringLiteral("stage")] = stageName(m_stage);
    obj[QStringLiteral("candidate_sfen")] = m_candidateSfen;
    obj[QStringLiteral("base_sfen")] = m_baseSfen;
    obj[QStringLiteral("base_pv")] = QJsonArray::fromStringList(m_basePv);
    obj[QStringLiteral("trim_positions")] = QJsonArray::fromStringList(m_trimPositions);
    obj[QStringLiteral("trim_index")] = m_trimIndex;
    obj[QStringLiteral("trim_sfen")] = m_trimSfen;
    obj[QStringLiteral("trim_proven_in_target")] = m_trimProvenInTarget;
    obj[QStringLiteral("removed_pieces")] = m_removedPieces;
    obj[QStringLiteral("queries")] = m_queries;
    obj[QStringLiteral("spent_ms")] = QString::number(m_spentMs);
    // 非共有キャッシュのみ埋め込む（共有キャッシュ利用時はジェネレータ側トップレベル strict_cache へ一括保存）
    if (!m_sharedCache) {
        obj[QStringLiteral("verified_cache")] = m_ownedCache.toJson();
    }
    return obj;
}

std::unique_ptr<TsumeCertificationPipeline> TsumeCertificationPipeline::fromJson(
    const QJsonObject& json, const Policy& policy, TsumeMateCache* sharedCache)
{
    const QString candidate = json.value(QStringLiteral("candidate_sfen")).toString();
    if (candidate.isEmpty()) return nullptr;

    std::unique_ptr<TsumeCertificationPipeline> job(new TsumeCertificationPipeline());
    job->m_policy = policy;
    job->m_ownedCache.setMaxEntries(policy.maxCacheEntries > 0 ? static_cast<std::size_t>(policy.maxCacheEntries) : 0);
    job->m_sharedCache = sharedCache;
    job->m_candidateSfen = candidate;
    job->m_baseSfen = json.value(QStringLiteral("base_sfen")).toString();
    for (const auto& v : json.value(QStringLiteral("base_pv")).toArray()) job->m_basePv.append(v.toString());
    for (const auto& v : json.value(QStringLiteral("trim_positions")).toArray()) {
        job->m_trimPositions.append(v.toString());
    }
    job->m_trimIndex = std::clamp(json.value(QStringLiteral("trim_index")).toInt(),
                                  0, static_cast<int>(job->m_trimPositions.size()));
    job->m_trimSfen = json.value(QStringLiteral("trim_sfen")).toString();
    job->m_trimProvenInTarget = json.value(QStringLiteral("trim_proven_in_target")).toBool();
    job->m_removedPieces = std::max(0, json.value(QStringLiteral("removed_pieces")).toInt());
    job->m_queries = std::max(0, json.value(QStringLiteral("queries")).toInt());
    const QJsonValue spentVal = json.value(QStringLiteral("spent_ms"));
    if (spentVal.isString()) {
        bool ok = false;
        const qint64 parsed = spentVal.toString().toLongLong(&ok);
        job->m_spentMs = ok ? std::max<qint64>(0, parsed) : 0;
    } else {
        job->m_spentMs = std::max<qint64>(0, static_cast<qint64>(spentVal.toDouble()));
    }
    if (json.contains(QStringLiteral("verified_cache"))) {
        job->activeCache().loadJson(json.value(QStringLiteral("verified_cache")).toArray());
    }

    const QString stageStr = json.value(QStringLiteral("stage")).toString();
    if (stageStr == QLatin1String("check_base")) {
        job->m_stage = Stage::CheckBase;
    } else if (stageStr == QLatin1String("verify_base")) {
        job->m_passedLengthCheck = true;
        job->startVerification(job->m_candidateSfen, Stage::VerifyBase);
    } else if (stageStr == QLatin1String("trim_probe")) {
        job->m_passedLengthCheck = !job->m_baseSfen.isEmpty();
        job->m_stage = job->m_baseSfen.isEmpty() ? Stage::CheckBase : Stage::TrimProbe;
    } else if (stageStr == QLatin1String("verify_trimmed")) {
        if (job->m_trimSfen.isEmpty() || job->m_baseSfen.isEmpty()) {
            job->m_stage = Stage::CheckBase;
        } else {
            job->m_passedLengthCheck = true;
            job->startVerification(job->m_trimSfen, Stage::VerifyTrimmed);
        }
    } else {
        return nullptr;
    }
    return job;
}
