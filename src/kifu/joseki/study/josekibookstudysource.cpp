/// @file josekibookstudysource.cpp
/// @brief 開いている定跡ファイル（JosekiBookView）から定跡学習セッションへ出題する教材ソース実装

#include "josekibookstudysource.h"

#include "enginemovevalidator.h"
#include "sfenutils.h"
#include "usimove.h"

#include <QCoreApplication>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace {

Position resolveStartPosition(const QString& startSfen)
{
    if (!startSfen.isEmpty()) {
        if (const auto parsed = Position::fromSfen(startSfen)) return *parsed;
    }
    return Position::hirate();
}

} // namespace

JosekiBookStudySource::JosekiBookStudySource(JosekiBookView book, Options options)
    : m_book(std::move(book))
    , m_options(std::move(options))
{
    m_options.maxPlies = qBound(4, m_options.maxPlies, 100);
    m_options.minRatioPercent = qBound(0.0, m_options.minRatioPercent, 100.0);
    m_options.minFrequency = qMax(0, m_options.minFrequency);

    const Position startPos = resolveStartPosition(m_options.startSfen);
    m_startSfen = startPos.toSfen();
    m_mainLine = buildMainLine(m_book, startPos, m_options);

    const quint64 keyHash = static_cast<quint64>(qHash(startPos.positionKey()));
    m_lessonId = QStringLiteral("book_%1_%2")
                     .arg(m_options.learnerSide == Turn::Black ? QStringLiteral("b") : QStringLiteral("w"))
                     .arg(keyHash, 0, 16);
}

QString JosekiBookStudySource::courseId() const
{
    return QStringLiteral("book:current");
}

QString JosekiBookStudySource::lessonId() const
{
    return m_lessonId;
}

QString JosekiBookStudySource::courseTitle() const
{
    if (!m_options.bookTitle.isEmpty()) return m_options.bookTitle;
    return QCoreApplication::translate("JosekiBookStudySource", "開いている定跡");
}

QString JosekiBookStudySource::lessonTitle() const
{
    const QString sideText = (m_options.learnerSide == Turn::Black)
        ? QCoreApplication::translate("JosekiBookStudySource", "先手番")
        : QCoreApplication::translate("JosekiBookStudySource", "後手番");
    const QString startName = m_options.startLabel.isEmpty()
        ? QCoreApplication::translate("JosekiBookStudySource", "開始局面")
        : m_options.startLabel;
    return QCoreApplication::translate("JosekiBookStudySource", "%1（%2・最大%3手）")
        .arg(startName, sideText)
        .arg(m_options.maxPlies);
}

QString JosekiBookStudySource::goalText() const
{
    const QString sideText = (m_options.learnerSide == Turn::Black)
        ? QCoreApplication::translate("JosekiBookStudySource", "先手")
        : QCoreApplication::translate("JosekiBookStudySource", "後手");
    return QCoreApplication::translate("JosekiBookStudySource",
                                       "定跡ファイルの登録手を%1番で最大%2手まで正確に指します。")
        .arg(sideText)
        .arg(m_options.maxPlies);
}

QList<JosekiBookStudySource::FilteredMove> JosekiBookStudySource::filterMoves(
    const JosekiBookView& book, const Position& position, const Options& options)
{
    QList<FilteredMove> result;
    if (book.isEmpty()) return result;

    const QList<JosekiMove> rawMoves = book.movesAt(position);
    if (rawMoves.isEmpty()) return result;

    const auto loaded = EngineMoveValidator::load(position);
    QList<JosekiMove> legalMoves;
    legalMoves.reserve(rawMoves.size());
    qint64 totalFrequency = 0;
    for (const JosekiMove& mv : rawMoves) {
        const auto parsed = UsiMove::parse(mv.move);
        if (!parsed || !EngineMoveValidator::isLegal(loaded, *parsed)) continue;
        legalMoves.append(mv);
        if (mv.frequency > 0) totalFrequency += mv.frequency;
    }

    for (const JosekiMove& mv : legalMoves) {
        const double ratio = (totalFrequency > 0)
            ? (static_cast<double>(qMax(0, mv.frequency)) * 100.0 / static_cast<double>(totalFrequency))
            : 0.0;
        // 出現頻度を持たない定跡では頻度・比率で絞らない（JosekiMovePicker / JosekiLines と同一規約）
        if (totalFrequency > 0) {
            if (options.minFrequency > 0 && mv.frequency < options.minFrequency) continue;
            if (options.minRatioPercent > 0.0 && ratio + 1e-9 < options.minRatioPercent) continue;
        }
        if (options.useMinValue && mv.value < options.minValue) continue;
        result.append(FilteredMove{mv, ratio});
    }

    std::stable_sort(result.begin(), result.end(), [](const FilteredMove& a, const FilteredMove& b) {
        if (a.move.frequency != b.move.frequency) return a.move.frequency > b.move.frequency;
        return a.move.value > b.move.value;
    });
    return result;
}

QList<JosekiBookStudySource::FilteredMove> JosekiBookStudySource::filteredMovesAt(const Position& position) const
{
    return filterMoves(m_book, position, m_options);
}

QStringList JosekiBookStudySource::buildMainLine(const JosekiBookView& book, const Position& startPos,
                                                 const Options& options)
{
    QStringList line;
    Position cur = startPos;
    QSet<QString> visited;
    visited.insert(cur.positionKey());

    for (int ply = 0; ply < options.maxPlies; ++ply) {
        const QList<FilteredMove> moves = filterMoves(book, cur, options);
        if (moves.isEmpty()) break;
        const auto parsed = UsiMove::parse(moves.first().move.move);
        if (!parsed) break;
        Position next = cur;
        if (!EngineMoveValidator::applyIfLegal(next, *parsed)) break;
        line.append(moves.first().move.move);
        const QString nextKey = next.positionKey();
        if (visited.contains(nextKey)) break;
        visited.insert(nextKey);
        cur = next;
    }
    return line;
}

QString JosekiBookStudySource::formatMoveNote(const FilteredMove& entry)
{
    QStringList parts;
    if (!entry.move.comment.trimmed().isEmpty()) {
        parts.append(entry.move.comment.trimmed());
    }
    QStringList stats;
    if (entry.move.frequency > 0) {
        stats.append(QCoreApplication::translate("JosekiBookStudySource", "頻度: %1（%2%）")
                         .arg(entry.move.frequency)
                         .arg(QString::number(entry.ratioPercent, 'f', 1)));
    }
    if (entry.move.depth > 0 || entry.move.value != 0) {
        stats.append(QCoreApplication::translate("JosekiBookStudySource", "評価値: %1（深さ %2）")
                         .arg(entry.move.value)
                         .arg(entry.move.depth));
    }
    if (!stats.isEmpty()) {
        parts.append(stats.join(QStringLiteral(" ／ ")));
    }
    return parts.join(QLatin1Char('\n'));
}

std::optional<JosekiPositionNode> JosekiBookStudySource::positionNode(const QString& normalizedSfenKey) const
{
    const auto parsed = Position::fromSfen(normalizedSfenKey + QStringLiteral(" 1"));
    if (!parsed) return std::nullopt;

    const QList<FilteredMove> moves = filteredMovesAt(*parsed);
    if (moves.isEmpty()) return std::nullopt;

    JosekiPositionNode node;
    if (parsed->sideToMove() == m_options.learnerSide) {
        for (int i = 0; i < moves.size(); ++i) {
            const FilteredMove& fm = moves.at(i);
            JosekiAcceptedMove am;
            am.move = fm.move.move;
            am.primary = (i == 0);
            am.noteKey = formatMoveNote(fm);
            if (const auto u = UsiMove::parse(fm.move.move)) {
                JosekiArrowAnnotation arrow;
                if (u->isDrop()) {
                    arrow.dropPiece = u->drop;
                } else {
                    arrow.from = u->from;
                }
                arrow.to = u->to;
                arrow.style = JosekiAnnotationStyle::Point;
                am.arrows.append(arrow);
            }
            node.acceptedMoves.append(am);
        }
    } else {
        for (int i = 0; i < moves.size(); ++i) {
            const FilteredMove& fm = moves.at(i);
            JosekiOpponentReply rep;
            rep.move = fm.move.move;
            rep.weight = qBound(1, fm.move.frequency > 0 ? fm.move.frequency : 10, 1000);
            rep.tag = (i == 0) ? QStringLiteral("main") : QStringLiteral("alt");
            rep.noteKey = formatMoveNote(fm);
            node.opponentReplies.append(rep);
        }
    }
    return node;
}

bool JosekiBookStudySource::isGoal(const QString& normalizedSfenKey) const
{
    const auto parsed = Position::fromSfen(normalizedSfenKey + QStringLiteral(" 1"));
    if (!parsed) return true;
    return filteredMovesAt(*parsed).isEmpty();
}

JosekiBookStudySource::PreviewStats JosekiBookStudySource::preview(const JosekiBookView& book, const Options& options)
{
    Options normalized = options;
    normalized.maxPlies = qBound(4, normalized.maxPlies, 100);
    normalized.minRatioPercent = qBound(0.0, normalized.minRatioPercent, 100.0);
    normalized.minFrequency = qMax(0, normalized.minFrequency);

    const Position startPos = resolveStartPosition(normalized.startSfen);
    PreviewStats stats;
    stats.startCandidates = static_cast<int>(filterMoves(book, startPos, normalized).size());
    stats.mainLinePlies = static_cast<int>(buildMainLine(book, startPos, normalized).size());
    return stats;
}
