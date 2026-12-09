/// @file josekilines.cpp
/// @brief 定跡と棋譜の手順の処理の実装

#include "josekilines.h"

#include "enginemovevalidator.h"
#include "josekibook.h"
#include "moverecord.h"
#include "recordtime.h"
#include "sfenutils.h"
#include "shogiposition.h"

#include <QSet>
#include <algorithm>

namespace JosekiLines {

namespace {

/// 深さ優先でたどり、1手あたり1回の MoveRecord::play でコンパクト部分木を直接組み立てる
class Expander
{
public:
    Expander(const JosekiBookView &book, const Position &start, int startPly, std::optional<UsiMove> previous,
             const ExpandOptions &options)
        : m_book(book)
        , m_start(start)
        , m_previousTo(previous ? previous->to : BoardSquare{})
        , m_options(options)
    {
        m_result.startSfen = start.toSfen();
        m_result.startPly = startPly;
        m_visited.insert(start.positionKey());
    }

    ExpandResult run()
    {
        visit(m_start, 0, -1, m_previousTo);
        return std::move(m_result);
    }

private:
    /// 展開する定跡手（表の順。指せない手・比率の低い手を除き、上限の数まで）
    QList<UsiMove> movesAt(const Position &position) const
    {
        QList<UsiMove> chosen;
        const QList<JosekiMove> moves = m_book.movesAt(position);
        const qint64 total = frequencyTotal(moves);
        const EngineMoveValidator::Context context = EngineMoveValidator::load(position);
        for (const JosekiMove &move : moves) {
            if (chosen.size() >= m_options.maxMovesPerPosition) break;
            const std::optional<UsiMove> usi = UsiMove::parse(move.move);
            if (!usi || !EngineMoveValidator::isLegal(context, *usi)) continue;
            if (!meetsMinRatio(move, total, m_options.minRatioPercent)) continue;
            chosen.append(*usi);
        }
        return chosen;
    }

    void visit(const Position &position, int depth, int parentIndex, BoardSquare prevTo)
    {
        if (depth >= m_options.maxPlies) return;
        const QList<UsiMove> moves = movesAt(position);
        for (const UsiMove &move : moves) {
            if (m_result.moveCount >= m_options.maxMoves) {
                m_result.truncated = true;
                break;
            }
            Position next = position;
            std::optional<RecordEntry> played =
                MoveRecord::play(next, move, prevTo, RecordTime::fromMilliseconds(0, 0));
            if (!played) continue;
            const int nodeIndex = static_cast<int>(m_result.subtree.size());
            m_result.subtree.append(KifuBranchTree::SubtreeEntry{parentIndex, std::move(*played)});
            ++m_result.moveCount;
            const QString key = next.positionKey();
            if (m_visited.contains(key)) {
                // 別の手順で着いた局面から先は、先に着いた手順で展開している
                ++m_result.transpositions;
            } else {
                m_visited.insert(key);
                visit(next, depth + 1, nodeIndex, move.to);
            }
        }
    }

    const JosekiBookView &m_book;
    Position m_start;
    BoardSquare m_previousTo;
    ExpandOptions m_options;
    QSet<QString> m_visited;   ///< たどった局面（手数を除いた SFEN）
    ExpandResult m_result;
};

} // namespace

QList<RecordLine> ExpandResult::toLines() const
{
    QList<RecordLine> lines;
    if (subtree.isEmpty()) return lines;

    QList<bool> hasChild(subtree.size(), false);
    for (const auto &node : subtree) {
        if (node.parentIndex >= 0 && node.parentIndex < hasChild.size()) hasChild[node.parentIndex] = true;
    }
    for (qsizetype i = 0; i < subtree.size(); ++i) {
        if (hasChild.at(i)) continue;
        RecordLine line;
        line.startSfen = startSfen;
        line.startPly = startPly;
        for (qsizetype cur = i; cur >= 0; cur = subtree.at(cur).parentIndex)
            line.entries.append(subtree.at(cur).entry);
        std::reverse(line.entries.begin(), line.entries.end());
        lines.append(std::move(line));
    }
    return lines;
}

ExpandResult expand(const JosekiBookView &book, const QString &startSfen, int startPly, std::optional<UsiMove> previous,
                    const ExpandOptions &options)
{
    const std::optional<Position> start = SfenUtils::positionFromSfenLike(startSfen);
    if (!start) return {};
    return Expander(book, *start, startPly, previous, options).run();
}

std::optional<int> firstDeviation(const JosekiBookView &book, const QStringList &sfens, const QStringList &usiMoves)
{
    for (int i = 0; i < usiMoves.size() && i < sfens.size(); ++i) {
        if (!book.hasMove(sfens.at(i), usiMoves.at(i))) return i;
    }
    return std::nullopt;
}

} // namespace JosekiLines
