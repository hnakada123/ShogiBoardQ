#ifndef JOSEKISTUDYTOPBAR_H
#define JOSEKISTUDYTOPBAR_H

/// @file josekistudytopbar.h
/// @brief 定跡学習の画面の上段の帯（教材名・レッスンの一覧・解説とドリルの切り替え・相手の応手の選び方）

#include <QString>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
struct JosekiCourse;

/// 上段の帯。表示するだけで、利用者の操作だけをシグナルで知らせる（教材に合わせて変えた値は知らせない）
class JosekiStudyTopBar : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiStudyTopBar(int replyMode, QWidget* parent = nullptr);

    void setCourseTitle(const QString& title);

    /// コースのレッスンを選べるようにする
    void setLessons(const JosekiCourse& course, const QString& localeCode);
    /// 1つの教材だけを出し、選べないようにする（手持ちの定跡・復習の問題）
    void setOnlyLesson(const QString& title, const QString& lessonId);
    /// 復習の問題の出どころ（コースをまたぐので、コースの名前も添える）を出す
    void setReviewLesson(const QString& courseTitle, const QString& lessonTitle);
    void setCurrentLesson(int index);
    QString lessonTitle(int index) const;

    /// モードのボタンと、そのモードで使う欄を出し分ける（復習ではどちらも出さない）
    void showMode(bool guided, bool reviewing);

    /// 相手の応手の選び方（JosekiStudySession::ReplySelectionMode の値）
    int replyMode() const;
    /// 応手の選び方を変える（一覧に無い値なら変えず、false を返す）
    bool setReplyMode(int mode);

signals:
    void lessonSelected(int index);
    void guidedModeRequested();
    void drillModeRequested();
    void replyModeSelected(int mode);

private:
    QLabel* m_courseLabel = nullptr;
    QComboBox* m_lessonCombo = nullptr;
    QPushButton* m_guidedBtn = nullptr;
    QPushButton* m_drillBtn = nullptr;
    QComboBox* m_replyModeCombo = nullptr;
};

#endif // JOSEKISTUDYTOPBAR_H
