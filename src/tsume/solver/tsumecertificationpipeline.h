#ifndef TSUMECERTIFICATIONPIPELINE_H
#define TSUMECERTIFICATIONPIPELINE_H

/// @file tsumecertificationpipeline.h
/// @brief 候補局面の 4 段階認証パイプライン（手数確認 → 唯一解検査 → 1 枚除去 → 除去後唯一解検査）

#include "matequeryloop.h"
#include "threadtypes.h"
#include "tsumematecache.h"
#include "tsumemateoutcome.h"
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
#include <variant>

class TsumeLocalSolver;
namespace TsumeImmuneFilter {
class EpitopeLibrary;
}

/**
 * @brief TsumeCandidateJob（ランダム生成）と TsumeStrictCertifier（逆算厳密証明）の共通 4 段階ステートマシン
 *
 * CheckBase → VerifyBase → TrimProbe → VerifyTrimmed → Certified / Rejected の状態遷移を
 * 直交サブ構造体（TargetSpec / BudgetSpec / RuleSpec / DriverSpec）に整理された Policy で制御する。
 * step() は明示的 std::variant<MateQuery, YieldSlice, Finished> を返し、
 * JSON 永続化は TsumeCertificationSerializer へ分離する。
 */
class TsumeCertificationPipeline : public MateQuerySource
{
public:
    /// 目標手数仕様（単一手数または奇数手数範囲）
    struct TargetSpec {
        int targetMoves = 3;
        int minTargetMoves = 0; ///< targetMoves == 0 の範囲モード下限（奇数）
        int maxTargetMoves = 0; ///< targetMoves == 0 の範囲モード上限（奇数）
    };

    /// 時間予算・スライス仕様
    struct BudgetSpec {
        qint64 totalBudgetMs = 0;                               ///< > 0 なら全段階合計の時間予算(ms)、0 は総予算なし
        int queryMaxMs = 5000;                                  ///< CheckBase / TrimProbe の 1 問い合わせ上限(ms)
        qint64 verifyBudgetMs = 5000;                           ///< totalBudgetMs == 0 時の各 Verify 段階の予算(ms)
        int verifyQueryMaxMs = TsumeVerificationJob::kQueryMaxMs; ///< totalBudgetMs == 0 時の Verify 1 問い合わせ上限
        int trimPreScreenSliceMs = 20;                          ///< TrimProbe の 1 回の事前選別上限時間(ms、0=無制限)
    };

    /// 詰将棋検証ルール・キャッシュ上限仕様
    struct RuleSpec {
        bool allowFinalMoveAlternatives = true;
        bool requireNoSurplus = false;
        bool strictMinLength = false;
        int maxVisitedNodes = 10000;
        int maxCacheEntries = 10000;
        bool validateInputOnStart = false;          ///< 開始時に不正局面・王手済みを即 Invalid で棄却するか
        bool countCheckBaseFailureAsRejected = false; ///< CheckBase 棄却を rejectedCount に含めるか
    };

    /// 探索ドライバ固有仕様（内蔵 df-pn 制御・獲得免疫フィルタ）
    struct DriverSpec {
        int baseSearchMaxPlies = 0;            ///< CheckBase の探索手数上限（0 = 無制限、内蔵 df-pn 用）
        bool boundTrimProbePlies = false;      ///< TrimProbe で確定手数を上限として問い合わせる（内蔵 df-pn 用）
        bool skipLocalTrimPreScreen = false;   ///< TrimProbe の軽量ローカル事前選別を省略（内蔵 df-pn 用）
        TsumeImmuneFilter::EpitopeLibrary* immuneLibrary = nullptr; ///< 非所有。非 null なら CheckBase 直後に免疫検査
    };

    struct Policy {
        TargetSpec target;
        BudgetSpec budget;
        RuleSpec rules;
        DriverSpec driver;

        /// 内蔵 df-pn ドライバ向け設定（手数上限・事前選別省略）を適用する
        Policy& withBuiltinDriver(int maxPlies)
        {
            driver.baseSearchMaxPlies = maxPlies;
            driver.boundTrimProbePlies = true;
            driver.skipLocalTrimPreScreen = true;
            budget.trimPreScreenSliceMs = 0;
            return *this;
        }

        /// 逆算生成・厳密証明向けプリセット（最終手一意・駒余りなし・自然終了 MinLength・入力即時検証）
        static Policy strict(int targetMoves, qint64 totalBudgetMs = 1800000, int queryMaxMs = 15000,
                             bool allowFinalMoveAlternatives = false, bool requireNoSurplus = true,
                             bool strictMinLength = true, int maxVisitedNodes = 200000,
                             int maxCacheEntries = 200000)
        {
            Policy p;
            p.target.targetMoves = targetMoves;
            p.budget.totalBudgetMs = totalBudgetMs;
            p.budget.queryMaxMs = queryMaxMs;
            p.budget.verifyBudgetMs = totalBudgetMs;
            p.budget.verifyQueryMaxMs = queryMaxMs;
            p.budget.trimPreScreenSliceMs = 20;
            p.rules.allowFinalMoveAlternatives = allowFinalMoveAlternatives;
            p.rules.requireNoSurplus = requireNoSurplus;
            p.rules.strictMinLength = strictMinLength;
            p.rules.maxVisitedNodes = maxVisitedNodes;
            p.rules.maxCacheEntries = maxCacheEntries;
            p.rules.validateInputOnStart = true;
            p.rules.countCheckBaseFailureAsRejected = true;
            return p;
        }

        /// ランダム生成向けプリセット（各ステップ個別予算・駒余り許容・通常探索）
        static Policy candidate(int targetMoves, int timeoutMs = 5000, bool allowFinalMoveAlternatives = true)
        {
            Policy p;
            p.target.targetMoves = targetMoves;
            p.budget.totalBudgetMs = 0;
            p.budget.queryMaxMs = timeoutMs;
            p.budget.verifyBudgetMs = timeoutMs;
            p.budget.verifyQueryMaxMs = TsumeVerificationJob::kQueryMaxMs;
            p.budget.trimPreScreenSliceMs = 20;
            p.rules.allowFinalMoveAlternatives = allowFinalMoveAlternatives;
            p.rules.requireNoSurplus = false;
            p.rules.strictMinLength = false;
            p.rules.maxVisitedNodes = 10000;
            p.rules.maxCacheEntries = 10000;
            p.rules.validateInputOnStart = false;
            p.rules.countCheckBaseFailureAsRejected = false;
            return p;
        }

        /// 内蔵 df-pn（TsumeLocalSolver::driveCertifier）向けの厳密証明プリセット（単一手数または範囲手数に対応）
        static Policy localStrict(int targetMoves, int minTargetMoves, int maxTargetMoves,
                                  int perQueryTimeoutMs = 1500, bool allowFinalMoveAlternatives = false,
                                  bool requireNoSurplus = true,
                                  TsumeImmuneFilter::EpitopeLibrary* immuneLibrary = nullptr)
        {
            Policy p;
            p.target.targetMoves = targetMoves;
            p.target.minTargetMoves = minTargetMoves;
            p.target.maxTargetMoves = maxTargetMoves;
            p.budget.totalBudgetMs = 0;
            p.budget.queryMaxMs = std::max(1, perQueryTimeoutMs);
            p.budget.verifyBudgetMs = std::max<qint64>(static_cast<qint64>(p.budget.queryMaxMs) * 256LL, 1800000LL);
            p.budget.verifyQueryMaxMs = p.budget.queryMaxMs;
            p.rules.allowFinalMoveAlternatives = allowFinalMoveAlternatives;
            p.rules.requireNoSurplus = requireNoSurplus;
            p.rules.strictMinLength = true;
            p.rules.maxVisitedNodes = 200000;
            p.rules.maxCacheEntries = 200000;
            p.rules.validateInputOnStart = true;
            p.rules.countCheckBaseFailureAsRejected = true;
            p.withBuiltinDriver(targetMoves > 0 ? targetMoves : maxTargetMoves);
            p.driver.immuneLibrary = immuneLibrary;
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

    /// 唯一解の検査が見つけた余詰（統一 TsumeCookInfo の別名）
    using CookInfo = TsumeCookInfo;

    /// step() の明示的戻り値型（問い合わせ要求・スライス譲歩・終了）
    struct YieldSlice {};
    struct Finished {};
    using StepResult = std::variant<MateQuery, YieldSlice, Finished>;

    /// シリアライザとの間でやり取りするチェックポイント状態スナップショット
    struct Snapshot {
        Stage stage = Stage::CheckBase;
        QString candidateSfen;
        int resolvedTarget = 0;
        QString baseSfen;
        QStringList basePv;
        int trimIndex = 0;
        QString trimSfen;
        bool trimProvenInTarget = false;
        int removedPieces = 0;
        int queries = 0;
        qint64 spentMs = 0;
        bool includeOwnedCache = false;
        QJsonArray ownedCacheJson;
    };

    TsumeCertificationPipeline(const QString& sfen, const Policy& policy);
    ~TsumeCertificationPipeline() override;

    static std::unique_ptr<TsumeCertificationPipeline> fromJson(
        const QJsonObject& json, const Policy& policy, TsumeMateCache* sharedCache = nullptr);
    QJsonObject toJson() const;

    Snapshot exportSnapshot() const;
    static std::unique_ptr<TsumeCertificationPipeline> restoreSnapshot(
        const Snapshot& snap, const Policy& policy, TsumeMateCache* sharedCache,
        bool hasVerifiedCacheJson, const QJsonArray& verifiedCacheJson);

    void attachSharedCache(TsumeMateCache* cache);
    /// 外部の再利用可能な TsumeLocalSolver を非所有注入する（未注入時は遅延生成）
    void attachLocalSolver(TsumeLocalSolver* solver);
    void seedVerifiedCache(const std::map<std::string, TsumeMateCache::Entry>& entries);
    const TsumeMateCache& verifiedCache() const { return activeCache(); }

    /// 次のステップを明示的なバリアントで返す（MateQuery / YieldSlice / Finished）
    StepResult step();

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
    StepResult stepTrimQuery();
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
    TsumeMateCache* m_sharedCache = nullptr;   ///< 非所有
    TsumeLocalSolver* m_sharedSolver = nullptr; ///< 非所有（優先使用）
    std::unique_ptr<TsumeLocalSolver> m_ownedSolver;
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
