#ifndef TSUMECERTIFICATIONPIPELINE_H
#define TSUMECERTIFICATIONPIPELINE_H

/// @file tsumecertificationpipeline.h
/// @brief 候補局面の 4 段階認証パイプライン（手数確認 → 唯一解検査 → 1 枚除去 → 除去後唯一解検査）

#include "matequeryloop.h"
#include "threadtypes.h"
#include "tsumematecache.h"
#include "tsumeshogiverifier.h"
#include "tsumeverificationjob.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>

class TsumeLocalSolver;
namespace TsumeImmuneFilter {
class EpitopeLibrary;
}

/**
 * @brief TsumeCandidateJob（ランダム生成）と TsumeStrictCertifier（逆算厳密証明）の共通 4 段階ステートマシン
 *
 * CheckBase → VerifyBase → TrimProbe → VerifyTrimmed → Certified / Rejected の状態遷移を
 * Policy 構造体でパラメータ化し、共有 TsumeMateCache・再利用可能な TsumeLocalSolver・
 * CancelFlag・1 呼び出し 1 候補の非凍結トリミング・JSON チェックポイントを一元提供する。
 */
class TsumeCertificationPipeline : public MateQuerySource
{
public:
    struct Policy {
        int targetMoves = 3;
        int minTargetMoves = 0;                   ///< targetMoves == 0 の範囲モード下限（奇数）
        int maxTargetMoves = 0;                   ///< targetMoves == 0 の範囲モード上限（奇数）
        int baseSearchMaxPlies = 0;               ///< CheckBase の探索手数上限（0 = 無制限、内蔵 df-pn ドライバ用）
        bool boundTrimProbePlies = false;         ///< TrimProbe で確定手数を上限として問い合わせる（内蔵 df-pn ドライバ用）
        bool skipLocalTrimPreScreen = false;      ///< TrimProbe の軽量ローカル事前選別を省略（内蔵 df-pn ドライバ用）
        qint64 totalBudgetMs = 0;                 ///< > 0 なら全段階合計の時間予算(ms)、0 は総予算なし
        int queryMaxMs = 5000;                    ///< CheckBase / TrimProbe の 1 問い合わせ上限(ms)
        qint64 verifyBudgetMs = 5000;             ///< totalBudgetMs == 0 時の各 Verify 段階の予算(ms)
        int verifyQueryMaxMs = TsumeVerificationJob::kQueryMaxMs; ///< totalBudgetMs == 0 時の Verify 1 問い合わせ上限
        bool allowFinalMoveAlternatives = true;
        bool requireNoSurplus = false;
        bool strictMinLength = false;
        int maxVisitedNodes = 10000;
        int maxCacheEntries = 10000;
        bool validateInputOnStart = false;        ///< 開始時に不正局面・王手済みを即 Invalid で棄却するか
        bool countCheckBaseFailureAsRejected = false; ///< CheckBase 棄却を rejectedCount に含めるか
        int trimPreScreenSliceMs = 20;            ///< TrimProbe の 1 回の nextQuery() 内ローカル事前選別の上限時間(ms、0=無制限)
        TsumeImmuneFilter::EpitopeLibrary* immuneLibrary = nullptr; ///< 非所有。非 null なら CheckBase 直後に自然＋獲得免疫検査を行う

        /// 逆算生成・厳密証明向けプリセット（最終手一意・駒余りなし・自然終了 MinLength・入力即時検証）
        static Policy strict(int targetMoves, qint64 totalBudgetMs = 1800000, int queryMaxMs = 15000,
                             bool allowFinalMoveAlternatives = false, bool requireNoSurplus = true,
                             bool strictMinLength = true, int maxVisitedNodes = 200000,
                             int maxCacheEntries = 200000)
        {
            Policy p;
            p.targetMoves = targetMoves;
            p.totalBudgetMs = totalBudgetMs;
            p.queryMaxMs = queryMaxMs;
            p.verifyBudgetMs = totalBudgetMs;
            p.verifyQueryMaxMs = queryMaxMs;
            p.allowFinalMoveAlternatives = allowFinalMoveAlternatives;
            p.requireNoSurplus = requireNoSurplus;
            p.strictMinLength = strictMinLength;
            p.maxVisitedNodes = maxVisitedNodes;
            p.maxCacheEntries = maxCacheEntries;
            p.validateInputOnStart = true;
            p.countCheckBaseFailureAsRejected = true;
            p.trimPreScreenSliceMs = 20;
            return p;
        }

        /// ランダム生成向けプリセット（各ステップ個別予算・駒余り許容・通常探索）
        static Policy candidate(int targetMoves, int timeoutMs = 5000, bool allowFinalMoveAlternatives = true)
        {
            Policy p;
            p.targetMoves = targetMoves;
            p.totalBudgetMs = 0;
            p.queryMaxMs = timeoutMs;
            p.verifyBudgetMs = timeoutMs;
            p.verifyQueryMaxMs = TsumeVerificationJob::kQueryMaxMs;
            p.allowFinalMoveAlternatives = allowFinalMoveAlternatives;
            p.requireNoSurplus = false;
            p.strictMinLength = false;
            p.maxVisitedNodes = 10000;
            p.maxCacheEntries = 10000;
            p.validateInputOnStart = false;
            p.countCheckBaseFailureAsRejected = false;
            p.trimPreScreenSliceMs = 20;
            return p;
        }

        /// 内蔵 df-pn（TsumeLocalSolver::driveCertifier）向けの厳密証明プリセット（単一手数または範囲手数に対応）
        static Policy localStrict(int targetMoves, int minTargetMoves, int maxTargetMoves,
                                  int perQueryTimeoutMs = 1500, bool allowFinalMoveAlternatives = false,
                                  bool requireNoSurplus = true,
                                  TsumeImmuneFilter::EpitopeLibrary* immuneLibrary = nullptr)
        {
            Policy p;
            p.targetMoves = targetMoves;
            p.minTargetMoves = minTargetMoves;
            p.maxTargetMoves = maxTargetMoves;
            p.baseSearchMaxPlies = targetMoves > 0 ? targetMoves : maxTargetMoves;
            p.boundTrimProbePlies = true;
            p.skipLocalTrimPreScreen = true;
            p.totalBudgetMs = 0;
            p.queryMaxMs = std::max(1, perQueryTimeoutMs);
            p.verifyBudgetMs = std::max<qint64>(static_cast<qint64>(p.queryMaxMs) * 256LL, 1800000LL);
            p.verifyQueryMaxMs = p.queryMaxMs;
            p.allowFinalMoveAlternatives = allowFinalMoveAlternatives;
            p.requireNoSurplus = requireNoSurplus;
            p.strictMinLength = true;
            p.maxVisitedNodes = 200000;
            p.maxCacheEntries = 200000;
            p.validateInputOnStart = true;
            p.countCheckBaseFailureAsRejected = true;
            p.trimPreScreenSliceMs = 0;
            p.immuneLibrary = immuneLibrary;
            return p;
        }
    };

    enum class Stage {
        CheckBase,
        VerifyBase,
        TrimProbe,
        VerifyTrimmed,
        Certified,
        Rejected,
    };

    enum class RejectionReason {
        None,
        Invalid,
        WrongLength,
        NoMate,
        Multiple,
        Surplus,
        ImmuneFiltered,
        Inconclusive,
    };

    struct Outcome {
        QString sfen;
        QStringList pv;
        int removedPieces = 0;
        int queries = 0;
        qint64 spentMs = 0;
    };

    /// 唯一解の検査が見つけた余詰（同じ局面で詰む2つの攻手）
    struct CookInfo {
        QString mainMove;
        QString cookMove;
        int ply = -1;       ///< 余詰のある攻方の手番（0 が初手）
        QStringList path;   ///< 候補の局面から余詰のある局面までの手順（ply 手）
    };

    TsumeCertificationPipeline(const QString& sfen, const Policy& policy);
    ~TsumeCertificationPipeline() override;

    static std::unique_ptr<TsumeCertificationPipeline> fromJson(
        const QJsonObject& json, const Policy& policy, TsumeMateCache* sharedCache = nullptr);
    QJsonObject toJson() const;

    void attachSharedCache(TsumeMateCache* cache);
    void seedVerifiedCache(const std::map<std::string, TsumeMateCache::Entry>& entries);
    const TsumeMateCache& verifiedCache() const { return activeCache(); }

    std::optional<MateQuery> nextQuery() override;
    void submit(const MateAnswer& answer, qint64 elapsedMs) override;
    bool isDone() const override { return m_stage == Stage::Certified || m_stage == Stage::Rejected; }

    void abort() override;

    Stage stage() const { return m_stage; }
    RejectionReason rejectionReason() const { return m_rejectionReason; }
    int resolvedTargetMoves() const { return m_resolvedTarget; }
    const std::optional<Outcome>& outcome() const { return m_outcome; }
    const std::optional<CookInfo>& cookInfo() const { return m_cookInfo; }
    const QString& candidateSfen() const { return m_candidateSfen; }
    const QString& baseSfen() const { return m_baseSfen; }
    bool passedLengthCheck() const { return m_passedLengthCheck; }
    int queries() const { return m_queries; }
    qint64 spentMs() const { return m_spentMs; }
    int rejectedCount() const { return m_rejectedCount; }
    int inconclusiveCount() const { return m_inconclusiveCount; }
    int trimIndex() const { return m_trimIndex; }
    int trimTotal() const { return static_cast<int>(m_trimPositions.size()); }
    int removedPieces() const { return m_removedPieces; }
    int verificationQueries() const { return m_verification ? m_verification->queries() : 0; }

    static QString stageName(Stage stage);
    static QString rejectionReasonName(RejectionReason reason);

private:
    TsumeCertificationPipeline();

    TsumeMateCache& activeCache() { return m_sharedCache ? *m_sharedCache : m_ownedCache; }
    const TsumeMateCache& activeCache() const { return m_sharedCache ? *m_sharedCache : m_ownedCache; }
    TsumeLocalSolver& localSolver();

    bool budgetExhausted() const;
    qint64 remainingBudgetMs() const;
    int queryLimitMs() const;
    void startVerification(const QString& sfen, Stage stage);
    void finishVerification();
    void startTrimming(const QString& sfen, const QStringList& pv, bool incrementRemoved);
    std::optional<MateQuery> nextTrimQuery();
    void onCheckBaseAnswer(const MateAnswer& answer);
    void onTrimProbeAnswer(const MateAnswer& answer);
    void recordCache(const QString& sfen, const MateAnswer& answer);
    void reject(RejectionReason reason, bool countStat = true);

    Policy m_policy;
    Stage m_stage = Stage::CheckBase;
    RejectionReason m_rejectionReason = RejectionReason::None;
    QString m_candidateSfen;
    std::optional<Outcome> m_outcome;
    std::optional<CookInfo> m_cookInfo;

    std::unique_ptr<TsumeVerificationJob> m_verification;
    TsumeMateCache m_ownedCache;
    TsumeMateCache* m_sharedCache = nullptr; ///< 非所有
    std::unique_ptr<TsumeLocalSolver> m_localSolver;
    CancelFlag m_cancelFlag;

    QString m_baseSfen;
    QStringList m_basePv;
    QStringList m_trimPositions;
    int m_trimIndex = 0;
    QString m_trimSfen;
    bool m_trimProvenInTarget = false;
    int m_resolvedTarget = 0;
    bool m_passedLengthCheck = false;
    int m_removedPieces = 0;
    int m_queries = 0;
    qint64 m_spentMs = 0;
    int m_rejectedCount = 0;
    int m_inconclusiveCount = 0;
};

#endif // TSUMECERTIFICATIONPIPELINE_H
