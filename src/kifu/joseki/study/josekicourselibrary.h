#ifndef JOSEKICOURSELIBRARY_H
#define JOSEKICOURSELIBRARY_H

/// @file josekicourselibrary.h
/// @brief 定跡コースの一覧と、学習の状況（未挑戦・学習中・完了・習得・復習の数）・絞り込みの規則

#include "josekicoursecatalog.h"
#include "josekireview.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <optional>

class JosekiStudyProgressRepository;

/**
 * @brief コースのカタログと進捗の記録を合わせて、コースごとの学習の状況を出す
 *
 * 状況は refreshProgress() のときにまとめて数える。一覧・絞り込み・詳細・復習は同じ値を使う。
 */
class JosekiCourseLibrary
{
public:
    enum class LessonStatus {
        NotStarted, ///< 未挑戦
        InProgress, ///< 学習中
        Cleared,    ///< ドリルを最後まで解いた
        Mastered,   ///< 本筋の局面をすべて習得した
    };

    struct LessonState {
        LessonStatus status = LessonStatus::NotStarted;
        bool cleared = false; ///< ドリルを最後まで解いたことがあるか（習得していても、解いていないことがある）
        int bestAccuracy = 0; ///< 0..100 (%)
        int due = 0;          ///< 復習の期限が来た局面の数
    };

    struct CourseState {
        QList<LessonState> lessons; ///< course.lessons と同じ順
        JosekiReview::Tally review;

        int clearedLessons() const;
        bool isStarted() const;
        bool isCleared() const { return !lessons.isEmpty() && clearedLessons() == lessons.size(); }
    };

    /// 学習の状況での絞り込み。Cleared は習得したコースも、Due はほかの状況のコースも含む
    enum class StatusFilter { All, NotStarted, InProgress, Cleared, Mastered, Due };

    struct Filter {
        std::optional<JosekiCourseCategory> category; ///< なければすべて
        bool customOnly = false;                      ///< 利用者が足したコースだけ
        int difficulty = 0;                           ///< 0 はすべて
        StatusFilter status = StatusFilter::All;
    };

    /// progress は所有しない
    explicit JosekiCourseLibrary(JosekiStudyProgressRepository& progress) : m_progress(progress) {}

    /// 教材を読み直し、状況も数え直す
    void reload();
    /// 状況だけを数え直す
    void refreshProgress();

    const QList<JosekiCourse>& courses() const { return m_catalog.courses(); }
    const JosekiCourse* find(const QString& storageId) const { return m_catalog.findByStorageId(storageId); }
    /// 読めずに飛ばした教材の数
    qsizetype skippedCount() const { return m_catalog.warnings().size(); }

    CourseState state(const JosekiCourse& course) const { return m_states.value(course.storageId); }
    bool matches(const JosekiCourse& course, const Filter& filter) const;

    /// 復習の期限が来た局面の数（全コース）
    int dueCount() const { return static_cast<int>(m_due.size()); }
    /// 期限の来ていない局面のうち、いちばん早い復習の日時（なければ無効）
    QDateTime nextReview() const { return m_nextReview; }
    /// 今日の復習の問題（全コースの期限の来た局面を、順不同で）
    QList<JosekiReview::Item> dueQuestions(const QString& localeCode) const;

private:
    struct DuePosition {
        QString storageId;
        JosekiReview::CoursePosition position;
    };

    static LessonStatus lessonStatus(bool attempted, bool cleared, const JosekiReview::Tally& tally);

    JosekiStudyProgressRepository& m_progress;
    JosekiCourseCatalog m_catalog;
    QHash<QString, JosekiReview::CoursePositions> m_positions; ///< storageId → 手を問われる局面（教材を読み直すまで変わらない）
    QHash<QString, CourseState> m_states;
    QList<DuePosition> m_due;
    QDateTime m_nextReview;
};

#endif // JOSEKICOURSELIBRARY_H
