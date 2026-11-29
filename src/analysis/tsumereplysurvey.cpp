#include "tsumereplysurvey.h"

#include "position.h"
#include "tsumematecache.h"
#include "tsumepositionops.h"

#include <algorithm>

namespace {
/// 並べる順の組（詰まない応手・詰む応手・確かめられなかった応手・まだ確かめていない応手）
int rankOf(TsumeReplySurvey::Entry::State state)
{
    using State = TsumeReplySurvey::Entry::State;
    switch (state) {
    case State::NoMate: return 0;
    case State::Mate: return 1;
    case State::Unknown: return 2;
    case State::Checking: return 3;
    }
    return 3;
}
} // namespace

std::optional<TsumeEvaluation> TsumeReplySurvey::Entry::evaluation() const
{
    if (state == State::Mate) return TsumeEvaluation{TsumeEvaluation::Status::Mate, plies, line, {}};
    if (state == State::NoMate) return TsumeEvaluation{TsumeEvaluation::Status::NoMate, 0, {}, {}};
    return std::nullopt;
}

TsumeReplySurvey::TsumeReplySurvey(QObject* parent)
    : TsumeReplySurvey(nullptr, parent)
{
}

TsumeReplySurvey::TsumeReplySurvey(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_evaluator(new TsumeReplyBatchEvaluator(sharedService, this))
{
    connect(m_evaluator, &TsumeReplyBatchEvaluator::itemEvaluated,
            this, &TsumeReplySurvey::onItemEvaluated);
    connect(m_evaluator, &TsumeReplyBatchEvaluator::finished,
            this, &TsumeReplySurvey::onBatchFinished);
}

void TsumeReplySurvey::setSharedService(TsumeAnalysisService* sharedService)
{
    cancel();
    m_evaluator->setSharedService(sharedService);
}

void TsumeReplySurvey::configure(const QString& enginePath, TsumeProgressStore* store)
{
    cancel();
    m_evaluator->configure(enginePath, store);
    m_memory.clear();
    m_sfen.clear();
    m_key.clear();
}

QList<TsumeReplySurvey::Entry> TsumeReplySurvey::listReplies(const QString& sfen)
{
    QList<Entry> entries;
    shogi::Position position;
    if (!position.set_sfen(sfen.toStdString(), true)) return entries;
    for (const auto& move : position.generate_legal_moves()) {
        shogi::MoveUndo undo;
        const QString usi = QString::fromStdString(position.move_to_usi(move));
        position.make_move(move, undo);
        Entry entry;
        entry.move = usi;
        entry.sfen = QString::fromStdString(position.to_sfen());
        position.unmake_move(move, undo);
        entries.append(entry);
    }
    return entries;
}

void TsumeReplySurvey::survey(const QString& sfen, int milliseconds, const QString& knownMove,
                              const std::optional<TsumeEvaluation>& known)
{
    const std::string key = TsumeMateCache::normalizeKey(sfen);
    if (key != m_key) cancel();
    m_sfen = sfen;
    m_key = key;
    m_milliseconds = milliseconds;
    auto it = m_memory.find(m_key);
    if (it == m_memory.end()) {
        CachedSurvey cached;
        cached.entries = listReplies(sfen);
        cached.sortedDirty = true;
        it = m_memory.emplace(m_key, std::move(cached)).first;
    }
    CachedSurvey& surveyData = it->second;
    bool updatedAny = false;
    bool newlyPending = false;
    for (qsizetype idx = 0; idx < surveyData.entries.size(); ++idx) {
        Entry& entry = surveyData.entries[idx];
        if (known && entry.move == knownMove && known->status != TsumeEvaluation::Status::Unknown) {
            // 表示中の手順の応手は、手順の結果を使う（一覧と盤の手順の手数・持ち駒をそろえる）
            if (checking()) {
                const int cur = m_evaluator->currentIndex();
                if (cur >= 0 && cur < m_activeIndices.size() && m_activeIndices.at(cur) == static_cast<int>(idx)) {
                    cancel();
                }
            }
            record(entry, *known, milliseconds);
            updatedAny = true;
        } else if (entry.state == Entry::State::Unknown && entry.triedMs < milliseconds) {
            entry.state = Entry::State::Checking;
            updatedAny = true;
            newlyPending = true;
        }
    }
    if (updatedAny) surveyData.sortedDirty = true;

    if (checking()) {
        m_evaluator->setBudgetMs(m_milliseconds);
    }
    if (!checking() || newlyPending) {
        if (!checking()) startPendingBatch();
    }
    emit changed();
}

void TsumeReplySurvey::cancel()
{
    m_evaluator->stop();
    m_activeIndices.clear();
}

void TsumeReplySurvey::startPendingBatch()
{
    m_activeIndices.clear();
    auto it = m_memory.find(m_key);
    if (it == m_memory.end()) return;
    const QList<Entry>& list = it->second.entries;
    QList<TsumeReplyBatchEvaluator::Item> items;
    for (qsizetype index = 0; index < list.size(); ++index) {
        if (list.at(index).state != Entry::State::Checking) continue;
        m_activeIndices.append(static_cast<int>(index));
        items.append({list.at(index).move, list.at(index).sfen});
    }
    if (items.isEmpty()) return;
    m_evaluator->start(items, m_milliseconds, TsumeReplyBatchEvaluator::BudgetMode::PerItem, true);
}

void TsumeReplySurvey::onItemEvaluated(int batchIndex, const TsumeReplyBatchEvaluator::Item& /*item*/,
                                       const TsumeEvaluation& result, int triedMs)
{
    if (batchIndex < 0 || batchIndex >= m_activeIndices.size()) return;
    const int entryIndex = m_activeIndices.at(batchIndex);
    auto it = m_memory.find(m_key);
    if (it != m_memory.end() && entryIndex >= 0 && entryIndex < it->second.entries.size()) {
        Entry& entry = it->second.entries[entryIndex];
        record(entry, result, triedMs);
        // 問い合わせ中に判定時間が延びていた場合、短い時間での未確認は即座に再確認対象へ戻す
        if (entry.state == Entry::State::Unknown && entry.triedMs < m_milliseconds) {
            entry.state = Entry::State::Checking;
        }
        it->second.sortedDirty = true;
    }
    if (batchIndex + 1 < m_activeIndices.size()) {
        emit changed();
    }
}

void TsumeReplySurvey::onBatchFinished(bool /*timedOut*/)
{
    m_activeIndices.clear();
    // 問い合わせ中に時間延長等で新たに未確認となった応手があれば続けて確かめる
    startPendingBatch();
    if (!checking()) {
        auto it = m_memory.find(m_key);
        if (it != m_memory.end() && it->second.sortedDirty) {
            it->second.sorted = it->second.entries;
            sortEntries(it->second.sorted);
            it->second.sortedDirty = false;
        }
    }
    emit changed();
}

void TsumeReplySurvey::sortEntries(QList<Entry>& entries)
{
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (rankOf(a.state) != rankOf(b.state)) return rankOf(a.state) < rankOf(b.state);
        if (a.state != Entry::State::Mate) return false;
        if (a.plies != b.plies) return a.plies > b.plies;
        return a.surplus < b.surplus;
    });
}

void TsumeReplySurvey::record(Entry& entry, const TsumeEvaluation& result, int milliseconds)
{
    using Status = TsumeEvaluation::Status;
    // TsumeLineReplay が応手の後の結果を受け取るときと同じ確かめ方（1パスで検証・終端局面・駒余りを算出）
    if (result.status == Status::Mate && result.pv.size() == result.plies) {
        const TsumePositionOps::MateLineCheck check = TsumePositionOps::validateMateLine(entry.sfen, result.pv);
        if (check.valid) {
            entry.state = Entry::State::Mate;
            entry.plies = result.plies;
            entry.line = result.pv;
            entry.mateSfen = QString::fromStdString(check.terminalPosition.to_sfen());
            entry.surplus = check.surplusCount;
            entry.detail.clear();
            return;
        }
    }
    entry.plies = 0;
    entry.line.clear();
    entry.mateSfen.clear();
    entry.surplus = 0;
    if (result.status == Status::NoMate) {
        entry.state = Entry::State::NoMate;
        entry.detail.clear();
        return;
    }
    entry.state = Entry::State::Unknown;
    entry.detail = result.detail;
    entry.triedMs = milliseconds;
}

int TsumeReplySurvey::checkedCount() const
{
    const auto it = m_memory.find(m_key);
    if (it == m_memory.end()) return 0;
    const QList<Entry>& list = it->second.entries;
    return static_cast<int>(std::count_if(list.cbegin(), list.cend(), [](const Entry& entry) {
        return entry.state != Entry::State::Checking;
    }));
}

QList<TsumeReplySurvey::Entry> TsumeReplySurvey::entries() const
{
    const auto it = m_memory.find(m_key);
    if (it == m_memory.end()) return {};
    // 確かめている間は並べ替えない（押そうとした行が動かないように）
    if (checking()) return it->second.entries;
    if (it->second.sortedDirty) {
        it->second.sorted = it->second.entries;
        sortEntries(it->second.sorted);
        it->second.sortedDirty = false;
    }
    return it->second.sorted;
}

std::optional<TsumeEvaluation> TsumeReplySurvey::result(const QString& sfen, const QString& move) const
{
    const auto it = m_memory.find(TsumeMateCache::normalizeKey(sfen));
    if (it == m_memory.end()) return std::nullopt;
    for (const Entry& entry : it->second.entries) {
        if (entry.move == move) return entry.evaluation();
    }
    return std::nullopt;
}
