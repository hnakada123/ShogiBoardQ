#include "tsumereplysurvey.h"
#include "piecerules.h"
#include "position.h"
#include "sfenvalidator.h"
#include "shogiposition.h"
#include "tsumecollection.h"
#include "tsumepositionanalyzer.h"
#include <algorithm>

namespace {
/// 詰んだ局面 mateSfen で、攻め方 attacker に残る持ち駒の枚数
int surplusOf(const QString& mateSfen, Turn attacker)
{
    const std::optional<Position> position = Position::fromSfen(mateSfen);
    if (!position) return 0;
    int count = 0;
    for (const PieceKind kind : PieceRules::kHandOrder) count += position->handCount(makePiece(attacker, kind));
    return count;
}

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
    : QObject(parent)
    , m_analyzer(new TsumePositionAnalyzer(this))
{
    connect(m_analyzer, &TsumePositionAnalyzer::finished, this, &TsumeReplySurvey::evaluationFinished);
}

void TsumeReplySurvey::configure(const QString& enginePath, TsumeProgressStore* store)
{
    cancel();
    m_analyzer->configure(enginePath, store);
    m_memory.clear();
    m_sfen.clear();
}

QList<TsumeReplySurvey::Entry> TsumeReplySurvey::listReplies(const QString& sfen)
{
    QList<Entry> entries;
    shogi::Position position;
    if (!position.set_sfen(sfen.toStdString(), true)) return entries;
    for (const auto& move : position.generate_legal_moves()) {
        shogi::Position after = position;
        after.do_move(move);
        Entry entry;
        entry.move = QString::fromStdString(position.move_to_usi(move));
        entry.sfen = QString::fromStdString(after.to_sfen());
        entries.append(entry);
    }
    return entries;
}

void TsumeReplySurvey::survey(const QString& sfen, int milliseconds, const QString& knownMove,
                              const std::optional<TsumeEvaluation>& known)
{
    if (sfen != m_sfen) cancel();
    m_sfen = sfen;
    m_milliseconds = milliseconds;
    auto found = m_memory.find(sfen);
    if (found == m_memory.end()) found = m_memory.insert(sfen, listReplies(sfen));
    for (Entry& entry : *found) {
        if (known && entry.move == knownMove && known->status != TsumeEvaluation::Status::Unknown) {
            // 表示中の手順の応手は、手順の結果を使う（一覧と盤の手順の手数・持ち駒をそろえる）
            if (m_checking >= 0 && found->at(m_checking).move == entry.move) cancel();
            record(entry, *known, milliseconds);
        } else if (entry.state == Entry::State::Unknown && entry.triedMs < milliseconds) {
            entry.state = Entry::State::Checking;
        }
    }
    if (!checking()) checkNext();
    emit changed();
}

void TsumeReplySurvey::cancel()
{
    m_analyzer->cancel();
    m_checking = -1;
}

void TsumeReplySurvey::checkNext()
{
    const QList<Entry>& entries = m_memory.value(m_sfen);
    for (qsizetype index = 0; index < entries.size(); ++index) {
        if (entries.at(index).state != Entry::State::Checking) continue;
        m_checking = static_cast<int>(index);
        m_analyzer->evaluate(entries.at(index).sfen, m_milliseconds, true);
        return;
    }
    m_checking = -1;
}

void TsumeReplySurvey::evaluationFinished(const TsumeEvaluation& result)
{
    if (!checking()) return;
    auto found = m_memory.find(m_sfen);
    if (found != m_memory.end() && m_checking < found->size()) record((*found)[m_checking], result, m_milliseconds);
    m_checking = -1;
    checkNext();
    emit changed();
}

void TsumeReplySurvey::record(Entry& entry, const TsumeEvaluation& result, int milliseconds)
{
    using Status = TsumeEvaluation::Status;
    // TsumeLineReplay が応手の後の結果を受け取るときと同じ確かめ方
    if (result.status == Status::Mate && result.pv.size() == result.plies
        && TsumeCollection::validMateLine(entry.sfen, result.pv)) {
        entry.state = Entry::State::Mate;
        entry.plies = result.plies;
        entry.line = result.pv;
        entry.mateSfen = SfenValidator::applyUsiMoves(entry.sfen, result.pv);
        const std::optional<Position> start = Position::fromSfen(entry.sfen);
        entry.surplus = start ? surplusOf(entry.mateSfen, start->sideToMove()) : 0;
        entry.detail.clear();
        return;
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
    const QList<Entry> entries = m_memory.value(m_sfen);
    return static_cast<int>(std::count_if(entries.cbegin(), entries.cend(), [](const Entry& entry) {
        return entry.state != Entry::State::Checking;
    }));
}

QList<TsumeReplySurvey::Entry> TsumeReplySurvey::entries() const
{
    QList<Entry> entries = m_memory.value(m_sfen);
    // 確かめている間は並べ替えない（押そうとした行が動かないように）
    if (checking()) return entries;
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (rankOf(a.state) != rankOf(b.state)) return rankOf(a.state) < rankOf(b.state);
        if (a.state != Entry::State::Mate) return false;
        if (a.plies != b.plies) return a.plies > b.plies;
        return a.surplus < b.surplus;
    });
    return entries;
}

std::optional<TsumeEvaluation> TsumeReplySurvey::result(const QString& sfen, const QString& move) const
{
    const auto found = m_memory.constFind(sfen);
    if (found == m_memory.cend()) return std::nullopt;
    for (const Entry& entry : *found) {
        if (entry.move == move) return entry.evaluation();
    }
    return std::nullopt;
}
