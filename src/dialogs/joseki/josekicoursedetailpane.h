#ifndef JOSEKICOURSEDETAILPANE_H
#define JOSEKICOURSEDETAILPANE_H

/// @file josekicoursedetailpane.h
/// @brief 定跡学習のコース一覧で選んだコースの説明・レッスンの一覧・完成形の盤

#include "josekicourselibrary.h"

#include <QWidget>

class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class ScaledBoardPreviewWidget;

/// 選んだコースを見せ、始めるレッスンを選ばせる
class JosekiCourseDetailPane : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiCourseDetailPane(QWidget* parent = nullptr);

    void showCourse(const JosekiCourse& course, const JosekiCourseLibrary::CourseState& state);
    /// 選んだコースがない（ボタンを押せなくする）
    void clearCourse();

signals:
    /// 学習を始める（コースの lessonId のレッスンから）
    void startRequested(const QString& lessonId);
    void resetProgressRequested();

private slots:
    void onLessonRowChanged(int row);
    void requestStart();

private:
    QWidget* buildLessonsAndPreview();
    void showGoalPosition(const JosekiLesson& lesson);

    QList<JosekiLesson> m_lessons;
    QLabel* m_title = nullptr;
    QLabel* m_meta = nullptr;
    QLabel* m_summary = nullptr;
    QProgressBar* m_progress = nullptr;
    QListWidget* m_lessonList = nullptr;
    ScaledBoardPreviewWidget* m_preview = nullptr;
    QPushButton* m_start = nullptr;
    QPushButton* m_reset = nullptr;
};

#endif // JOSEKICOURSEDETAILPANE_H
