#include "tsumeprogressstore.h"

TsumeProgressStore::TsumeProgressStore(const QString& dataDirectory, const QString& cacheDirectory)
    : m_repository(std::make_unique<TsumeProgressRepository>(dataDirectory))
    , m_cache(std::make_unique<TsumeEvaluationCache>(cacheDirectory))
{
}

TsumeProgressStore::~TsumeProgressStore() = default;

bool TsumeProgressStore::open()
{
    if (!m_repository->open()) return false;
    // キャッシュ障害は履歴保存・対局を妨げない
    m_cache->open();
    return true;
}
