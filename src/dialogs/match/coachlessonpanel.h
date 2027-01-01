#ifndef COACHLESSONPANEL_H
#define COACHLESSONPANEL_H

/// @file coachlessonpanel.h
/// @brief 指導盤の「解説」タブ（ヒント・答えのボタンと、見出し・解説・手順の再生）

#include <QWidget>

class CoachSession;
class QLabel;
class QPushButton;
class QTextBrowser;

/// 進行（CoachSession）の状態を表示し、押されたボタンを知らせるだけ
class CoachLessonPanel : public QWidget
{
    Q_OBJECT

public:
    explicit CoachLessonPanel(QWidget* parent);
    void refresh(const CoachSession& session);
    /// 手順を自動で進めているか（再生のボタンの文）
    void setReplaying(bool replaying);

signals:
    void hintRequested();
    void answerRequested();
    void candidateRequested();
    void alternativeRequested();
    void exampleRequested();
    void replayRequested();

private:
    QLabel* m_status;
    QLabel* m_title;
    QTextBrowser* m_notes;
    QPushButton* m_hint;
    QPushButton* m_answer;
    QPushButton* m_candidate;
    QPushButton* m_alternative;
    QPushButton* m_example;
    QPushButton* m_replay;
};

#endif // COACHLESSONPANEL_H
