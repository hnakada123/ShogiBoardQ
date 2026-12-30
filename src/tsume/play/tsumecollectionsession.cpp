/// @file tsumecollectionsession.cpp
/// @brief 開いている詰将棋の局面集の実装

#include "tsumecollectionsession.h"
#include "engineprofilestore.h"
#include "positioncollectionfile.h"
#include "tsumemateengineclient.h"

#include <QRandomGenerator>
#include <algorithm>

bool TsumeCollectionSession::isMateEngine(const EngineEntry& engine)
{
    // 内蔵 Shidare は先頭項目「内蔵の判定」（インプロセス shidare_tsume）と重複するため除外する
    return !engine.builtin
        && TsumeMateEngineClient::canVerifyShortestMate(EngineProfileStore::loadOptions(engine.name));
}

TsumeCollectionSession::TsumeCollectionSession(QObject* parent)
    : TsumeCollectionSession(nullptr, parent)
{
}

TsumeCollectionSession::TsumeCollectionSession(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_repository(std::make_unique<TsumeProgressRepository>())
    , m_cache(std::make_unique<TsumeEvaluationCache>())
    , m_ownedService(sharedService ? nullptr : new TsumeAnalysisService(this))
    , m_service(sharedService ? sharedService : m_ownedService)
{
    if (m_repository->open()) m_cache->open();
    if (m_service) m_service->configure(m_enginePath, m_cache.get());
    m_evaluationTimer.setSingleShot(true);
    connect(&m_evaluationTimer, &QTimer::timeout, this, &TsumeCollectionSession::evaluateNext);
    connect(m_repository.get(), &TsumeProgressRepository::progressChanged,
            this, &TsumeCollectionSession::onRepositoryProgressChanged);
    connect(m_repository.get(), &TsumeProgressRepository::progressReset,
            this, &TsumeCollectionSession::onRepositoryProgressReset);
}

TsumeCollectionSession::~TsumeCollectionSession()
{
    cancelEvaluation();
}

// ============================================================
// 局面集
// ============================================================

TsumeCollectionSession::ReadFile TsumeCollectionSession::readFile(const QString& path, const CancelFlag& cancel)
{
    // 読み方と読めない理由の文は局面集ビューアと同じ（PositionCollectionFile::readFile）
    ReadFile read;
    read.path = path;
    read.file = PositionCollectionFile::readFile(path);
    if (read.file.ok) read.parsed = TsumeCollection::parse(read.file.text, cancel.get());
    // 文は読み終えたら要らない（確認済みの局面集の照合はバイト列で行う）。大きな局面集で持ち続けない
    read.file.text = QString();
    return read;
}

bool TsumeCollectionSession::load(const QString& path, QString* errorMessage, QList<int>* invalidLines)
{
    return apply(readFile(path), errorMessage, invalidLines);
}

bool TsumeCollectionSession::apply(const ReadFile& read, QString* errorMessage, QList<int>* invalidLines)
{
    if (!read.file.ok) {
        if (errorMessage) *errorMessage = read.file.error;
        return false;
    }
    const TsumeCollection::Result& parsed = read.parsed;
    if (parsed.problems.isEmpty()) {
        if (errorMessage) errorMessage->clear();
        return false;
    }
    cancelEvaluation();
    m_problems = parsed.problems;
    m_ids = parsed.positionIds;
    m_idSet = QSet<QString>(m_ids.cbegin(), m_ids.cend());
    m_file = read.path;
    m_results.clear();
    m_cache->setVerifiedCollection(read.file.bytes, parsed);
    refreshProgress();
    if (invalidLines) *invalidLines = parsed.invalidLines;
    return true;
}

// ============================================================
// 挑戦状況
// ============================================================

TsumeProgressRepository::Progress TsumeCollectionSession::progress(int index) const
{
    return m_progress.value(m_ids.value(index));
}

void TsumeCollectionSession::refreshProgress()
{
    m_progress = m_repository->progress(m_ids);
}

void TsumeCollectionSession::refreshProgress(const QList<int>& indexes)
{
    if (indexes.isEmpty()) return;
    QStringList targetIds;
    targetIds.reserve(indexes.size());
    for (int index : indexes) {
        const QString id = m_ids.value(index);
        if (!id.isEmpty()) targetIds.append(id);
    }
    if (targetIds.isEmpty()) return;
    const auto updated = m_repository->progress(targetIds);
    for (const QString& id : std::as_const(targetIds)) {
        const auto it = updated.constFind(id);
        if (it != updated.cend()) m_progress.insert(id, *it);
        else m_progress.remove(id);
    }
}

bool TsumeCollectionSession::resetProgress(bool allCollections)
{
    const bool reset = allCollections ? m_repository->resetAllProgress() : m_repository->resetProgress(m_ids);
    if (reset) refreshProgress();
    return reset;
}

QList<int> TsumeCollectionSession::filtered(Filter filter) const
{
    QList<int> indexes;
    for (int i = 0; i < problemCount(); ++i)
        if (matches(filter, progress(i))) indexes.append(i);
    return indexes;
}

bool TsumeCollectionSession::matches(Filter filter, const TsumeProgressRepository::Progress& progress)
{
    switch (filter) {
    case Filter::All: return true;
    case Filter::Unattempted: return progress.attempts == 0 && progress.solves == 0;
    case Filter::Unsolved: return progress.attempts > 0 && progress.solves == 0;
    case Filter::Solved: return progress.solves > 0;
    }
    return false;
}

std::array<int, 4> TsumeCollectionSession::filterCounts() const
{
    std::array<int, 4> counts{};
    for (int i = 0; i < problemCount(); ++i) {
        const auto current = progress(i);
        for (std::size_t filter = 0; filter < counts.size(); ++filter)
            if (matches(static_cast<Filter>(filter), current)) ++counts.at(filter);
    }
    return counts;
}

int TsumeCollectionSession::lastAttempted() const
{
    int last = -1;
    QString lastTime;   // ISO 8601（UTC）なので、文字列の順が時刻の順
    for (int i = 0; i < problemCount(); ++i) {
        const auto current = progress(i);
        const QString& time = std::max(current.lastAttempt, current.lastSolved);
        if (time > lastTime) {
            lastTime = time;
            last = i;
        }
    }
    return last;
}

int TsumeCollectionSession::resumeIndex() const
{
    const int count = problemCount();
    const int last = lastAttempted();
    for (int step = 0; step < count; ++step) {
        const int index = (std::max(last, 0) + step) % count;
        if (progress(index).solves == 0) return index;
    }
    return -1;
}

TsumeCollectionSession::Daily TsumeCollectionSession::daily(QDate today) const
{
    Daily result;
    result.streakDays = m_repository->solveStreak(today);
    if (m_ids.isEmpty()) return result;
    const auto solvedToday = m_repository->solvedOn(today);
    // 今日初めて正答した問題は候補に残す（解いても今日の問題が入れ替わらないように）
    QList<int> candidates;
    candidates.reserve(m_ids.size());
    for (int i = 0; i < problemCount(); ++i)
        if (progress(i).solves == 0 || solvedToday.value(m_ids.at(i)).first) candidates.append(i);
    const int wanted = std::min(kDailyProblems, problemCount());
    if (candidates.size() < wanted) candidates = filtered(Filter::All);

    // 日付と問題集だけで決まる並びから取る（開き直しても同じ問題になる）
    const quint32 seed[] = {static_cast<quint32>(today.toJulianDay()), static_cast<quint32>(problemCount()),
                            qChecksum(m_ids.constFirst().toUtf8())};
    QRandomGenerator random(seed);
    for (int i = 0; i < wanted; ++i) {
        const qsizetype other = i + static_cast<qsizetype>(random.bounded(static_cast<quint32>(candidates.size() - i)));
        candidates.swapItemsAt(i, other);
        result.problems.append(candidates.at(i));
    }
    std::sort(result.problems.begin(), result.problems.end());

    qint64 elapsed = 0;
    for (const int index : std::as_const(result.problems)) {
        const auto found = solvedToday.constFind(m_ids.at(index));
        if (found == solvedToday.constEnd()) result.remaining.append(index);
        else elapsed += found->elapsedMs;
    }
    if (const qsizetype solved = result.problems.size() - result.remaining.size(); solved > 0)
        result.averageSec = static_cast<int>((elapsed / solved + 500) / 1000);
    return result;
}

TsumeCollectionSession::Page TsumeCollectionSession::page(int count, int pageSize, int pageNumber)
{
    Page page;
    const int safeCount = std::max(0, count);
    const int safeSize = std::max(1, pageSize);
    page.count = safeCount;
    page.pages = std::max(1, (safeCount + safeSize - 1) / safeSize);
    page.begin = (std::clamp(pageNumber, 1, page.pages) - 1) * safeSize;
    page.end = std::min(safeCount, page.begin + safeSize);
    return page;
}

// ============================================================
// 手数の判定
// ============================================================

void TsumeCollectionSession::setEngine(const QString& enginePath)
{
    cancelEvaluation();
    m_enginePath = enginePath;
    if (m_service) m_service->configure(enginePath, m_cache.get());
    m_results.clear();
    emit evaluationChanged();
}

void TsumeCollectionSession::evaluate(const QList<int>& indexes)
{
    QList<int> missingIndexes;
    QStringList missingIds;
    missingIndexes.reserve(indexes.size());
    missingIds.reserve(indexes.size());
    for (int index : indexes) {
        const QString& id = m_ids.at(index);
        if (m_results.contains(id)) continue;
        missingIndexes.append(index);
        missingIds.append(id);
    }
    if (!missingIds.isEmpty()) {
        const QString engineKey = m_service ? m_service->engineKey() : QString();
        const QHash<QString, TsumeEvaluation> cachedBatch =
            m_cache->validatedCachedBatch(missingIds, engineKey, usesEngine());
        for (int index : std::as_const(missingIndexes)) {
            const QString& id = m_ids.at(index);
            if (const auto it = cachedBatch.constFind(id); it != cachedBatch.cend()) {
                m_results.insert(id, *it);
                continue;
            }
            if (!m_queuedSet.contains(index)) {
                m_queuedSet.insert(index);
                m_queue.append(index);
            }
        }
    }
    if (!m_paused && !m_queue.isEmpty()) m_evaluationTimer.start(0);
}

void TsumeCollectionSession::reevaluate(const QList<int>& indexes)
{
    cancelEvaluation();
    QStringList idsToRemove;
    idsToRemove.reserve(indexes.size());
    for (int index : indexes) {
        const QString& id = m_ids.at(index);
        m_results.remove(id);
        idsToRemove.append(id);
        if (!m_queuedSet.contains(index)) {
            m_queuedSet.insert(index);
            m_queue.append(index);
        }
    }
    const QString engineKey = m_service ? m_service->engineKey() : QString();
    m_cache->removeCachedBatch(idsToRemove, engineKey);
    emit evaluationChanged();
    if (!m_paused && !m_queue.isEmpty()) m_evaluationTimer.start(0);
}

void TsumeCollectionSession::cancelEvaluation()
{
    m_evaluationTimer.stop();
    m_handle.cancel();
    if (m_ownedService) m_ownedService->cancelAll();
    m_pending = -1;
    m_queue.clear();
    m_queuedSet.clear();
}

void TsumeCollectionSession::setPaused(bool paused)
{
    if (m_paused == paused) return;
    m_paused = paused;
    if (paused) {
        // 待ち行列を破棄せず進行中のみ中断して先頭に戻し、再開時に途中から続けられるようにする
        m_evaluationTimer.stop();
        m_handle.cancel();
        if (m_ownedService) m_ownedService->cancelAll();
        if (m_pending >= 0) {
            const int prevPending = m_pending;
            if (!m_queuedSet.contains(prevPending)) {
                m_queuedSet.insert(prevPending);
                m_queue.prepend(prevPending);
            }
            m_pending = -1;
            emit evaluationItemChanged(prevPending);
        }
    } else if (!m_queue.isEmpty()) {
        m_evaluationTimer.start(0);
    }
}

std::optional<TsumeEvaluation> TsumeCollectionSession::result(int index) const
{
    const auto found = m_results.constFind(m_ids.value(index));
    if (found == m_results.cend()) return std::nullopt;
    return *found;
}

void TsumeCollectionSession::forgetResults(const QList<int>& indexes)
{
    for (int index : indexes) m_results.remove(m_ids.value(index));
}

void TsumeCollectionSession::evaluateNext()
{
    if (m_paused || m_pending >= 0) return;
    while (!m_queue.isEmpty()) {
        const int index = m_queue.takeFirst();
        m_queuedSet.remove(index);
        if (m_results.contains(m_ids.at(index))) continue;
        m_pending = index;
        emit evaluationItemChanged(index);
        if (m_service) {
            m_handle = m_service->submitHandled(
                m_problems.at(index).sfen, m_timeoutMs, TsumeEvaluation::DetailLevel::LengthOnly,
                TsumeAnalysisService::Priority::Background,
                [this](const TsumeEvaluation& result) {
                    m_handle.detach();
                    onEvaluated(result);
                });
        }
        return;
    }
}

void TsumeCollectionSession::onEvaluated(const TsumeEvaluation& result)
{
    if (m_pending < 0 || m_paused) return;
    const int finishedIndex = m_pending;
    m_results.insert(m_ids.at(finishedIndex), result);
    m_pending = -1;
    emit evaluationItemChanged(finishedIndex);
    m_evaluationTimer.start(0);
}

void TsumeCollectionSession::onRepositoryProgressChanged(const QString& id)
{
    if (id.isEmpty() || !m_idSet.contains(id)) return;
    m_progress.insert(id, m_repository->progress(id));
}

void TsumeCollectionSession::onRepositoryProgressReset()
{
    refreshProgress();
}
