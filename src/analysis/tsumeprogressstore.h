#ifndef TSUMEPROGRESSSTORE_H
#define TSUMEPROGRESSSTORE_H

#include "tsumeevaluation.h"
#include "tsumeevaluationcache.h"
#include "tsumeprogressrepository.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

namespace TsumeCollection { struct Result; }

/// 履歴（TsumeProgressRepository: AppData）と再生成可能な解析結果（TsumeEvaluationCache: Cache）を束ねる互換ファサード。
class TsumeProgressStore
{
public:
    using Progress = TsumeProgressRepository::Progress;

    explicit TsumeProgressStore(const QString& dataDirectory = {}, const QString& cacheDirectory = {});
    ~TsumeProgressStore();
    TsumeProgressStore(const TsumeProgressStore&) = delete;
    TsumeProgressStore& operator=(const TsumeProgressStore&) = delete;

    bool open();
    QString error() const { return m_repository->error(); }

    Progress progress(const QString& id) { return m_repository->progress(id); }
    QHash<QString, Progress> progress(const QStringList& ids) { return m_repository->progress(ids); }
    bool recordAttempt(const QString& id) { return m_repository->recordAttempt(id); }
    bool recordSolved(const QString& id) { return m_repository->recordSolved(id); }
    /// 指定局面の挑戦・正答履歴を一括削除する。解析キャッシュは保持する。
    bool resetProgress(const QStringList& ids) { return m_repository->resetProgress(ids); }
    bool resetAllProgress() { return m_repository->resetAllProgress(); }

    std::optional<TsumeEvaluation> cached(const QString& id, const QString& engine)
    {
        return m_cache->cached(id, engine);
    }
    /// 合法手順を一度確認したキャッシュを再利用。手順必須時は手数だけの記録を返さない。
    std::optional<TsumeEvaluation> validatedCached(const QString& id, const QString& engine, bool requireLine)
    {
        return m_cache->validatedCached(id, engine, requireLine);
    }
    /// 同梱監査と内容が一致する問題集だけを登録。外部の自己申告の検証記録は採用しない。
    void setVerifiedCollection(const QByteArray& contents, const TsumeCollection::Result& parsed)
    {
        m_cache->setVerifiedCollection(contents, parsed);
    }
    void cache(const QString& id, const QString& engine, const TsumeEvaluation& result)
    {
        m_cache->cache(id, engine, result);
    }
    void removeCached(const QString& id, const QString& engine)
    {
        m_cache->removeCached(id, engine);
    }
    void clearCertifiedBypass(const QString& id, const QString& engine)
    {
        m_cache->clearCertifiedBypass(id, engine);
    }

    TsumeProgressRepository* repository() const { return m_repository.get(); }
    TsumeEvaluationCache* evaluationCache() const { return m_cache.get(); }

private:
    std::unique_ptr<TsumeProgressRepository> m_repository;
    std::unique_ptr<TsumeEvaluationCache> m_cache;
};

#endif
