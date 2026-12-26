#include "tsumemutationpatterns.h"

#include "tsumeeditboard.h"
#include "tsumeeditrandom.h"
#include "tsumepositionops.h"

#include <algorithm>
#include <utility>

namespace {
using shogi::Color;
using shogi::PieceType;
constexpr int kMaxExamples = 2048;
constexpr int kMaxPatterns = 4096;
constexpr int kMaxTrials = 256;
} // namespace

void TsumeMutationPatterns::observe(const QString& sfen, const QStringList& pv)
{
    if (pv.size() < 5 || pv.size() % 2 == 0 || m_patterns.size() >= kMaxPatterns
        || m_seen.size() >= kMaxExamples || m_seen.contains(sfen)) return;
    m_seen.insert(sfen);
    QStringList replies;
    for (qsizetype i = 1; i < pv.size(); i += 2) replies.append(pv.at(i));
    auto& group = m_byReplies[replies.join(QLatin1Char(' '))];
    const Example next{sfen, pv};
    // 新しい作にも枠を残す。異なる段の手順や玉位置の違う初形は混ぜない。
    int pairs = 0;
    for (const Example& old : std::as_const(group)) {
        if (old.pv.size() != pv.size()) continue;
        QList<int> different;
        for (int i = 0; i < pv.size() && different.size() <= 4; i += 2) {
            if (pv.at(i) != old.pv.at(i)) different.append(i);
        }
        if (different.size() < 2 || different.size() > 4) continue;
        learn(old, next, different);
        learn(next, old, different);
        if (++pairs >= 6 || m_patterns.size() >= kMaxPatterns) break;
    }
    group.append(next);
}

void TsumeMutationPatterns::learn(const Example& from, const Example& to, const QList<int>& different)
{
    shogi::Position a, b;
    if (!TsumePositionOps::loadSingleKingProblem(from.sfen, a)
        || !TsumePositionOps::loadSingleKingProblem(to.sfen, b)
        || a.find_king(Color::White) != b.find_king(Color::White)) return;
    Pattern pattern;
    for (int i : different) pattern.moves.append({i, from.pv.at(i)});
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        if (a.piece_at(sq) != b.piece_at(sq)) {
            pattern.squares.append({sq, a.piece_at(sq), b.piece_at(sq)});
        }
    }
    for (int kind = 1; kind < shogi::kHandPieceKinds; ++kind) {
        const auto pt = static_cast<PieceType>(kind);
        const int delta = b.hand_count(Color::Black, pt) - a.hand_count(Color::Black, pt);
        if (delta != 0) pattern.handDeltas.append({kind, delta});
    }
    if (!pattern.squares.isEmpty() || !pattern.handDeltas.isEmpty()) m_patterns.append(std::move(pattern));
}

QStringList TsumeMutationPatterns::propose(const QString& sfen, const QStringList& pv,
                                          const TsumeEditBoard::Limits& limits, int budget,
                                          std::mt19937_64& rng) const
{
    QStringList results;
    const int count = static_cast<int>(m_patterns.size());
    shogi::Position start;
    if (count == 0 || budget <= 0 || !TsumePositionOps::loadSingleKingProblem(sfen, start)) return results;
    const int offset = static_cast<int>(TsumeEditRandom::randBelow(rng, static_cast<std::uint64_t>(count)));
    for (int i = 0; i < std::min(count, kMaxTrials) && results.size() < budget; ++i) {
        const Pattern& pattern = m_patterns.at((i + offset) % count);
        if (!std::all_of(pattern.moves.cbegin(), pattern.moves.cend(), [&pv](const auto& move) {
                return move.first < pv.size() && pv.at(move.first) == move.second;
            })) continue;
        if (!std::all_of(pattern.squares.cbegin(), pattern.squares.cend(), [&start](const Change& change) {
                return start.piece_at(change.square) == change.before;
            })) continue;
        shogi::Position edited = start;
        for (const Change& c : pattern.squares) {
            if (shogi::is_empty(c.after)) edited.set_piece(c.square, Color::Black, PieceType::Empty);
            else edited.set_piece(c.square, shogi::piece_color(c.after), shogi::piece_type(c.after));
        }
        bool valid = true;
        for (const auto& [kind, delta] : pattern.handDeltas) {
            const auto pt = static_cast<PieceType>(kind);
            const int n = start.hand_count(Color::Black, pt) + delta;
            if (n < 0 || !edited.set_hand_count(Color::Black, pt, n)) {
                valid = false;
                break;
            }
        }
        if (!valid || !TsumeEditBoard::finalizeSingleKingPosition(edited, Color::Black, limits)
            || edited.is_in_check(Color::White)) continue;
        const QString result = TsumePositionOps::toSfenMoveOne(edited);
        if (result != sfen && !m_seen.contains(result) && !results.contains(result)) results.append(result);
    }
    return results;
}
