#ifndef COACHDIALOG_H
#define COACHDIALOG_H

/// @file coachdialog.h
/// @brief 指導盤での試し手・段階ヒントと、解析済みの手の解説

#include "josekideviationanalyzer.h"
#include "movelesson.h"

#include <QDialog>

class CoachBoard;
class CoachChatPanel;
class QTabWidget;
class QLabel;
class QPushButton;
class QTimer;
class QTextBrowser;

class CoachDialog : public QDialog
{
    Q_OBJECT
public:
    explicit CoachDialog(QWidget* parent = nullptr);
    /// sfen の局面での練習を始めから表示する（出していたヒントや解説は消える）
    void follow(const QString& sfen, bool playing, bool waiting, bool canStart);
    /// follow で、いまこの局面・この状態の練習を表示しているか（解説の表示中は false）
    bool isFollowing(const QString& sfen, bool playing, bool waiting) const;
    /// 「この局面から対局…」を出すか
    void setCanStart(bool canStart);
    void explain(const MoveLesson& candidate, const std::optional<MoveLesson>& other = {});
    void reset();
    QString position() const { return m_sfen; }
    /// 開いている指導盤の現在状態を値型スナップショットで返す（ヒント段階では未開示の答えを含めない）
    CoachSnapshot snapshot() const;

signals:
    void startRequested(Turn human);

protected:
    void hideEvent(QHideEvent* event) override;

private:
    void startGame();
    void nextHint();
    void showAnswer();
    void tryMove(const QString& move);
    void search();
    void onResult(const JosekiDeviationAnalyzer::Result& result);
    void onFailure(const QString& message);
    void selectCandidate();
    void selectTrial();
    void showExample();
    void toggleReplay();
    void advance();
    void stopReplay();
    void updatePage();
    void present(const MoveLesson& lesson);
    void setBusy(bool busy);

    CoachBoard* m_board;
    QTabWidget* m_tabs;
    CoachChatPanel* m_chat;
    JosekiDeviationAnalyzer* m_analyzer;
    QTimer* m_timer;
    QLabel* m_status;
    QLabel* m_title;
    QTextBrowser* m_notes;
    QPushButton* m_hint;
    QPushButton* m_answer;
    QPushButton* m_best;
    QPushButton* m_other;
    QPushButton* m_example;
    QPushButton* m_play;
    QPushButton* m_start;
    QString m_sfen;
    QString m_trial;
    QString m_score;
    int m_level = 0;
    bool m_waiting = false;
    bool m_review = false;
    bool m_playing = false;
    std::optional<MoveLesson> m_candidate;
    std::optional<MoveLesson> m_alternative;
};

#endif // COACHDIALOG_H
