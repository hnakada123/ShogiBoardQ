#ifndef COACHDIALOG_H
#define COACHDIALOG_H

/// @file coachdialog.h
/// @brief 指導盤での試し手・段階ヒントと、解析済みの手の解説のウィンドウ

#include "coachsnapshot.h"
#include "movelesson.h"
#include "shogitypes.h"

#include <QDialog>
#include <optional>

class CoachBoard;
class CoachChatPanel;
class CoachLessonPanel;
class CoachSession;
class QPushButton;
class QTabWidget;

/**
 * @brief 指導盤のウィンドウ
 *
 * 部品（盤 CoachBoard・「解説」CoachLessonPanel・「AI に質問」CoachChatPanel）を並べ、進行 CoachSession に
 * つなぐだけ。ヒントの段階・候補手・解析の状態は CoachSession、画面に出す文は CoachStatusPresenter が持つ。
 */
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
    QString position() const;
    /// 開いている指導盤の現在状態（ヒント段階では未開示の答えの文を含めない）
    CoachSnapshot snapshot() const;
    /// 本体と前後を入れ替えられる、独立したウィンドウとして出す（開いたまま、本体の盤と行き来して使う）
    void setVisible(bool visible) override;

signals:
    void startRequested(Turn human);

protected:
    void hideEvent(QHideEvent* event) override;

private:
    void connectParts();
    void startGame();
    void showExample();
    void onRestarted();
    void refresh();

    CoachSession* m_session;
    CoachBoard* m_board;
    QTabWidget* m_tabs;
    CoachChatPanel* m_chat;
    CoachLessonPanel* m_lesson;
    QPushButton* m_start;
};

#endif // COACHDIALOG_H
