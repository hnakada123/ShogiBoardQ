/// @file tst_joseki_course_library.cpp
/// @brief コースの学習の状況（未挑戦・学習中・完了・習得・復習）と絞り込みの単体テスト

#include <QtTest>

#include "josekicourselibrary.h"
#include "josekistudyprogressrepository.h"

#include <QTemporaryDir>

using Library = JosekiCourseLibrary;
using LessonStatus = Library::LessonStatus;
using StatusFilter = Library::StatusFilter;

class TestJosekiCourseLibrary : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_custom.isValid());
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/courses"));
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(m_custom.path());
    }

    void cleanupTestCase()
    {
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride({});
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride({});
    }

    void init()
    {
        m_data = std::make_unique<QTemporaryDir>();
        m_repo = std::make_unique<JosekiStudyProgressRepository>(m_data->path());
        QVERIFY(m_repo->open());
        m_now = QDateTime(QDate(2026, 12, 1), QTime(3, 0), QTimeZone::UTC);
        m_repo->setClockForTesting([this] { return m_now; });
        m_library = std::make_unique<Library>(*m_repo);
        m_library->reload();
        QVERIFY(m_library->find(kId));
    }

    void statusFollowsProgress()
    {
        const JosekiCourse& course = *m_library->find(kId);
        QVERIFY(matches(StatusFilter::NotStarted));
        QCOMPARE(m_library->state(course).lessons.size(), course.lessons.size());

        QVERIFY(m_repo->recordGuidedView(kId, course.lessons.first().id));
        QVERIFY(matches(StatusFilter::NotStarted)); // 数え直すまで変わらない
        m_library->refreshProgress();
        QCOMPARE(m_library->state(course).lessons.first().status, LessonStatus::InProgress);
        QVERIFY(matches(StatusFilter::InProgress));
        QVERIFY(!matches(StatusFilter::NotStarted));

        for (const JosekiLesson& lesson : course.lessons) {
            QVERIFY(m_repo->recordDrillResult(kId, lesson.id, true, 80));
        }
        m_library->refreshProgress();
        const auto state = m_library->state(course);
        QCOMPARE(state.lessons.first().status, LessonStatus::Cleared);
        QCOMPARE(state.lessons.first().bestAccuracy, 80);
        QCOMPARE(state.clearedLessons(), static_cast<int>(course.lessons.size()));
        QVERIFY(matches(StatusFilter::Cleared));
        QVERIFY(!matches(StatusFilter::InProgress));
        QVERIFY(!matches(StatusFilter::Mastered));
    }

    /// 復習だけで解いた局面があれば、レッスンの表示も絞り込みも「学習中」になること
    void positionAttemptAloneCountsAsStarted()
    {
        const JosekiCourse& course = *m_library->find(kId);
        const auto positions = JosekiReview::CoursePositions::of(course);
        QVERIFY(m_repo->recordPositionAttempt(kId, positions.all.first().key, false));
        m_library->refreshProgress();
        const auto state = m_library->state(course);
        QCOMPARE(state.lessons.at(positions.all.first().lessonIndex).status, LessonStatus::InProgress);
        QVERIFY(matches(StatusFilter::InProgress));
        QVERIFY(!matches(StatusFilter::NotStarted));
        QVERIFY(matches(StatusFilter::Due));
        QCOMPARE(m_library->dueCount(), 1);
        QCOMPARE(m_library->dueQuestions(QStringLiteral("ja")).size(), 1);
    }

    void masteredAfterReviewOnAnotherDay()
    {
        const JosekiCourse& course = *m_library->find(kId);
        const auto positions = JosekiReview::CoursePositions::of(course);
        const auto answerAll = [&] {
            for (const auto& position : positions.all) {
                if (!m_repo->recordPositionAttempt(kId, position.key, true)) return false;
            }
            return true;
        };
        QVERIFY(answerAll());
        m_library->refreshProgress();
        QCOMPARE(m_library->dueCount(), 0);
        QVERIFY(m_library->nextReview() > m_now);

        m_now = m_library->nextReview().addDays(1);
        m_library->refreshProgress();
        QCOMPARE(m_library->dueCount(), static_cast<int>(positions.all.size()));
        QVERIFY(answerAll());
        m_library->refreshProgress();
        QCOMPARE(m_library->state(course).lessons.first().status, LessonStatus::Mastered);
        QVERIFY(matches(StatusFilter::Mastered));
        // 習得しても、ドリルを最後まで解いたことにはならない
        QCOMPARE(m_library->state(course).clearedLessons(), 0);
        QVERIFY(!matches(StatusFilter::Cleared));
    }

    void categoryDifficultyAndSourceFilters()
    {
        const JosekiCourse& course = *m_library->find(kId);
        Library::Filter filter;
        QVERIFY(m_library->matches(course, filter));
        filter.category = JosekiCourseCategories::fromId(QStringLiteral("castle"));
        QVERIFY(m_library->matches(course, filter));
        filter.difficulty = course.difficulty;
        QVERIFY(m_library->matches(course, filter));
        filter.difficulty = course.difficulty % 3 + 1;
        QVERIFY(!m_library->matches(course, filter));
        filter = {};
        filter.category = JosekiCourseCategory::Ibisha;
        QVERIFY(!m_library->matches(course, filter));
        filter = {};
        filter.customOnly = true;
        QVERIFY(!m_library->matches(course, filter));
        QVERIFY(!JosekiCourseCategories::fromId(QStringLiteral("custom")));
    }

private:
    bool matches(StatusFilter status) const
    {
        Library::Filter filter;
        filter.status = status;
        return m_library->matches(*m_library->find(kId), filter);
    }

    const QString kId = QStringLiteral("castle_mino");
    QTemporaryDir m_custom;
    std::unique_ptr<QTemporaryDir> m_data;
    std::unique_ptr<JosekiStudyProgressRepository> m_repo;
    std::unique_ptr<Library> m_library;
    QDateTime m_now;
};

QTEST_GUILESS_MAIN(TestJosekiCourseLibrary)
#include "tst_joseki_course_library.moc"
