#ifndef TSUMESTRICTCERTIFIER_H
#define TSUMESTRICTCERTIFIER_H

/// @file tsumestrictcertifier.h
/// @brief 長手数詰将棋の厳密証明ジョブ（TsumeCertificationPipeline の厳密証明ポリシーラッパー）

#include "matequeryloop.h"
#include "tsumecertificationpipeline.h"
#include "tsumematecache.h"
#include "tsumeshogiverifier.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <optional>
#include <string>

/**
 * @brief 候補局面 1 つを厳密基準（最終手一意・駒余りなし・全 1 枚除去確定判定）で証明する引き出し型ジョブ
 *
 * 実体の 4 段階ステートマシン・キャッシュ共有・チェックポイント永続化は TsumeCertificationPipeline へ委譲する。
 */
class TsumeStrictCertifier : public MateQuerySource
{
public:
    struct Settings {
        int targetMoves = 101;
        qint64 totalBudgetMs = 1800000;          ///< 1候補の厳密証明・トリミング全体の時間予算(ms)
        int queryMaxMs = 15000;                  ///< 1回のエンジン問い合わせ上限(ms)
        bool allowFinalMoveAlternatives = false; ///< 既定 false: 最終手も完全一意を要求
        bool requireNoSurplus = true;            ///< 既定 true: 駒余りを完全禁止
        bool strictMinLength = true;             ///< 既定 true: 自然終了した MinLength 応答を前提とする
        int maxVisitedNodes = 200000;
        int maxCacheEntries = 200000;
    };

    using Stage = TsumeCertificationPipeline::Stage;
    using RejectionReason = TsumeCertificationPipeline::RejectionReason;
    using Outcome = TsumeCertificationPipeline::Outcome;
    using CookInfo = TsumeCertificationPipeline::CookInfo;

    TsumeStrictCertifier(const QString& sfen, const Settings& settings);
    ~TsumeStrictCertifier() override;

    static std::unique_ptr<TsumeStrictCertifier> fromJson(const QJsonObject& json, const Settings& settings,
                                                          TsumeMateCache* sharedCache = nullptr);
    QJsonObject toJson() const { return m_pipeline->toJson(); }

    void attachSharedCache(TsumeMateCache* cache) { m_pipeline->attachSharedCache(cache); }
    void seedVerifiedCache(const std::map<std::string, TsumeshogiVerifier::CacheEntry>& entries)
    {
        m_pipeline->seedVerifiedCache(entries);
    }
    const TsumeMateCache& verifiedCache() const { return m_pipeline->verifiedCache(); }

    std::optional<MateQuery> nextQuery() override { return m_pipeline->nextQuery(); }
    void submit(const MateAnswer& answer, qint64 elapsedMs) override { m_pipeline->submit(answer, elapsedMs); }
    bool isDone() const override { return m_pipeline->isDone(); }

    void abort() { m_pipeline->abort(); }

    Stage stage() const { return m_pipeline->stage(); }
    RejectionReason rejectionReason() const { return m_pipeline->rejectionReason(); }
    const std::optional<Outcome>& outcome() const { return m_pipeline->outcome(); }
    const std::optional<CookInfo>& cookInfo() const { return m_pipeline->cookInfo(); }
    QString candidateSfen() const { return m_pipeline->candidateSfen(); }
    QString baseSfen() const { return m_pipeline->baseSfen(); }
    int queries() const { return m_pipeline->queries(); }
    qint64 spentMs() const { return m_pipeline->spentMs(); }
    int trimIndex() const { return m_pipeline->trimIndex(); }
    int trimTotal() const { return m_pipeline->trimTotal(); }
    int removedPieces() const { return m_pipeline->removedPieces(); }

    static QString stageName(Stage stage) { return TsumeCertificationPipeline::stageName(stage); }
    static QString rejectionReasonName(RejectionReason reason)
    {
        return TsumeCertificationPipeline::rejectionReasonName(reason);
    }

private:
    explicit TsumeStrictCertifier(std::unique_ptr<TsumeCertificationPipeline> pipeline);

    std::unique_ptr<TsumeCertificationPipeline> m_pipeline;
};

#endif // TSUMESTRICTCERTIFIER_H
