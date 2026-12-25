/// @file josekicourselibrary.cpp
/// @brief 定跡コースの一覧と学習の状況の実装

#include "josekicourselibrary.h"

#include "josekistudyprogressrepository.h"

#include <QRandomGenerator>
#include <algorithm>

int JosekiCourseLibrary::CourseState::clearedLessons() const
{
    return static_cast<int>(std::count_if(lessons.cbegin(), lessons.cend(),
                                          [](const LessonState& lesson) { return lesson.cleared; }));
}

bool JosekiCourseLibrary::CourseState::isStarted() const
{
    return std::any_of(lessons.cbegin(), lessons.cend(),
                       [](const LessonState& lesson) { return lesson.status != LessonStatus::NotStarted; });
}

void JosekiCourseLibrary::reload()
{
    m_catalog.reload();
    m_positions.clear();
    for (const JosekiCourse& course : m_catalog.courses()) {
        m_positions.insert(course.storageId, JosekiReview::CoursePositions::of(course));
    }
    refreshProgress();
}

JosekiCourseLibrary::LessonStatus JosekiCourseLibrary::lessonStatus(bool attempted, bool cleared,
                                                                    const JosekiReview::Tally& tally)
{
    if (tally.isMastered()) return LessonStatus::Mastered;
    if (cleared) return LessonStatus::Cleared;
    // 同じ局面をほかのレッスンや復習で解いていれば、このレッスンを開いていなくても学習中とする
    return attempted || tally.due > 0 || tally.mastered > 0 ? LessonStatus::InProgress : LessonStatus::NotStarted;
}

void JosekiCourseLibrary::refreshProgress()
{
    m_states.clear();
    m_due.clear();
    m_nextReview = {};
    for (const JosekiCourse& course : m_catalog.courses()) {
        const auto progress = m_progress.courseLessonProgress(course.storageId);
        const auto review = JosekiReview::CourseStatus::of(course, m_positions.value(course.storageId), m_progress);

        CourseState state;
        state.review = review.total;
        for (qsizetype i = 0; i < course.lessons.size(); ++i) {
            const auto lesson = progress.value(course.lessons.at(i).id);
            const JosekiReview::Tally tally = review.lessons.value(i);
            const bool cleared = lesson.drillClears > 0;
            state.lessons.append({lessonStatus(lesson.guidedViews > 0 || lesson.drillAttempts > 0, cleared, tally),
                                  cleared, lesson.bestAccuracy, tally.due});
        }
        m_states.insert(course.storageId, state);

        for (const JosekiReview::CoursePosition& position : review.duePositions) {
            m_due.append({course.storageId, position});
        }
        if (review.nextReview.isValid() && (!m_nextReview.isValid() || review.nextReview < m_nextReview)) {
            m_nextReview = review.nextReview;
        }
    }
}

bool JosekiCourseLibrary::matches(const JosekiCourse& course, const Filter& filter) const
{
    if (filter.customOnly && course.sourceKind != JosekiCourseSourceKind::Custom) return false;
    if (filter.category && course.category != *filter.category) return false;
    if (filter.difficulty > 0 && course.difficulty != filter.difficulty) return false;

    const CourseState courseState = state(course);
    switch (filter.status) {
    case StatusFilter::All:        return true;
    case StatusFilter::NotStarted: return !courseState.isStarted();
    case StatusFilter::InProgress: return courseState.isStarted() && !courseState.isCleared();
    case StatusFilter::Cleared:    return courseState.isCleared();
    case StatusFilter::Mastered:   return courseState.review.isMastered();
    case StatusFilter::Due:        return courseState.review.due > 0;
    }
    return true;
}

QList<JosekiReview::Item> JosekiCourseLibrary::dueQuestions(const QString& localeCode) const
{
    QHash<QString, QList<JosekiReview::CoursePosition>> byCourse;
    for (const DuePosition& due : m_due) byCourse[due.storageId].append(due.position);

    QList<JosekiReview::Item> questions;
    for (const JosekiCourse& course : m_catalog.courses()) {
        questions.append(JosekiReview::items(course, byCourse.value(course.storageId), localeCode));
    }
    // 手順どおりに並べると、前の問題の答えが次の問題の局面から分かってしまう
    std::shuffle(questions.begin(), questions.end(), *QRandomGenerator::global());
    return questions;
}
