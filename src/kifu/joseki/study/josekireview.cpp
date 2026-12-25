/// @file josekireview.cpp
/// @brief 定跡学習の復習（1 局面 1 問の出題・期限の来た局面の集め方・出題の順番）の実装

#include "josekireview.h"

#include "enginemovevalidator.h"
#include "josekistudyprogressrepository.h"
#include "usimove.h"

#include <QSet>

namespace JosekiReview {

namespace {

struct Step {
    Position position;
    QString precedingMoveUsi;
};

/// この局面で学習者が手を問われるか（ゴールに着いたらドリルは終わる）
bool isAsked(const JosekiCourse& course, const JosekiLesson& lesson, const Position& position, const QString& key)
{
    if (position.sideToMove() != lesson.learnerSide || lesson.goalPositionKeys.contains(key)) return false;
    const auto node = course.positions.constFind(key);
    return node != course.positions.constEnd() && !node->acceptedMoves.isEmpty();
}

std::optional<Step> played(const Position& from, const QString& usi)
{
    Position next = from;
    const auto move = UsiMove::parse(usi);
    if (!move || !EngineMoveValidator::applyIfLegal(next, *move)) return std::nullopt;
    return Step{next, usi};
}

} // namespace

CoursePositions CoursePositions::of(const JosekiCourse& course)
{
    CoursePositions out;
    QSet<QString> known;
    const auto add = [&out, &known](const QString& key, qsizetype lessonIndex, const Step& step) {
        if (known.contains(key)) return;
        known.insert(key);
        out.all.append({key, lessonIndex, step.position, step.precedingMoveUsi});
    };

    for (qsizetype i = 0; i < course.lessons.size(); ++i) {
        const JosekiLesson& lesson = course.lessons.at(i);
        QStringList keys;
        if (const auto start = Position::fromSfen(lesson.startSfen)) {
            Step step{*start, {}};
            for (const QString& usi : lesson.mainLine) {
                const QString key = step.position.positionKey();
                if (isAsked(course, lesson, step.position, key) && !keys.contains(key)) {
                    keys.append(key);
                    add(key, i, step);
                }
                const auto next = played(step.position, usi);
                if (!next) break;
                step = *next;
            }
        }
        out.mainLineKeys.append(keys);
    }

    // 別解と相手の別の応手の先の局面
    for (qsizetype i = 0; i < course.lessons.size(); ++i) {
        const JosekiLesson& lesson = course.lessons.at(i);
        const auto start = Position::fromSfen(lesson.startSfen);
        if (!start) continue;
        QList<Step> queue{{*start, {}}};
        QSet<QString> visited{start->positionKey()};
        for (qsizetype head = 0; head < queue.size(); ++head) {
            const Step step = queue.at(head);
            const QString key = step.position.positionKey();
            const auto node = course.positions.constFind(key);
            if (node == course.positions.constEnd() || lesson.goalPositionKeys.contains(key)) continue;
            // 手順前後の途中の局面は、コースの局面と同じ知識を問うので出題しない
            if (node->transposed) continue;
            if (isAsked(course, lesson, step.position, key)) add(key, i, step);

            QStringList moves;
            if (step.position.sideToMove() == lesson.learnerSide) {
                for (const JosekiAcceptedMove& move : node->acceptedMoves) moves.append(move.move);
            } else {
                for (const JosekiOpponentReply& reply : node->opponentReplies) moves.append(reply.move);
            }
            for (const QString& usi : std::as_const(moves)) {
                const auto next = played(step.position, usi);
                if (!next) continue;
                const QString nextKey = next->position.positionKey();
                if (visited.contains(nextKey)) continue;
                visited.insert(nextKey);
                queue.append(*next);
            }
        }
    }
    return out;
}

CourseStatus CourseStatus::of(const JosekiCourse& course, const CoursePositions& positions,
                              JosekiStudyProgressRepository& repository)
{
    CourseStatus out;
    const auto mastery = repository.coursePositionMastery(course.storageId);

    QSet<QString> mainLine;
    QSet<QString> mastered;
    for (const QStringList& keys : positions.mainLineKeys) {
        Tally tally;
        tally.positions = static_cast<int>(keys.size());
        for (const QString& key : keys) {
            mainLine.insert(key);
            if (!JosekiStudyProgressRepository::isMastered(mastery.value(key))) continue;
            ++tally.mastered;
            mastered.insert(key);
        }
        out.lessons.append(tally);
    }
    out.total.positions = static_cast<int>(mainLine.size());
    out.total.mastered = static_cast<int>(mastered.size());

    // 教材の改訂で無くなった局面の記録は数えない（出題できない）
    for (const CoursePosition& position : positions.all) {
        const auto found = mastery.constFind(position.key);
        if (found == mastery.constEnd()) continue;
        if (repository.isDue(*found)) {
            out.duePositions.append(position);
            ++out.total.due;
            ++out.lessons[position.lessonIndex].due;
            continue;
        }
        const QDateTime next = QDateTime::fromString(found->nextReviewAt, Qt::ISODate);
        if (next.isValid() && (!out.nextReview.isValid() || next < out.nextReview)) out.nextReview = next;
    }
    return out;
}

QList<Item> items(const JosekiCourse& course, const QList<CoursePosition>& positions, const QString& localeCode)
{
    QHash<qsizetype, std::shared_ptr<const JosekiStudySource>> lessons;
    QList<Item> out;
    for (const CoursePosition& position : positions) {
        auto& lesson = lessons[position.lessonIndex];
        if (!lesson) {
            lesson = std::make_shared<CoursePackStudySource>(
                course, course.lessons.at(position.lessonIndex).id, localeCode);
        }
        out.append({lesson, position.position, position.precedingMoveUsi});
    }
    return out;
}

Queue::Queue(const QList<Item>& items)
    : m_total(static_cast<int>(items.size()))
{
    for (const Item& item : items) m_pending.append({item, false});
}

void Queue::answer(bool clean)
{
    if (m_answered || m_pending.isEmpty()) return;
    m_answered = true;
    Entry entry = m_pending.takeFirst();
    if (clean) {
        if (!entry.repeated) ++m_firstTryCorrect;
        return;
    }
    entry.repeated = true;
    m_pending.append(entry);
}

} // namespace JosekiReview
