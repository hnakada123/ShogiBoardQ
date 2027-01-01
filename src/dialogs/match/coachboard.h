#ifndef COACHBOARD_H
#define COACHBOARD_H

/// @file coachboard.h
/// @brief 本譜から独立した指導盤。開始局面でのみ試し手を受け付け、解説の手順を自動で進める。

#include "boardinputroute.h"
#include "boardviewerwidget.h"
#include "movelesson.h"

class BoardInteractionController;
class QTimer;

class CoachBoard : public BoardViewerWidget, private BoardInputRoute
{
    Q_OBJECT
public:
    explicit CoachBoard(QWidget* parent);
    /// sfen の局面に、level（CoachSnapshot）の段階まで lesson を見せる。自動で進めていたら止める
    void present(const QString& sfen, const MoveLesson* lesson, int level);
    void setTrialEnabled(bool enabled);
    /// 手順を自動で進める（最後まで進んでいたら始めから）
    void startReplay();
    void stopReplay();
    void toggleReplay();

signals:
    void trialRequested(const QString& move);
    void replayingChanged(bool replaying);

private:
    bool acceptsInput() const override;
    void submit(const BoardLocation& from, const BoardLocation& to) override;
    void annotate();
    void saveZoom();
    void advance();

    BoardInteractionController* m_input;
    QTimer* m_replay;
    bool m_trial = false;
    int m_level = 0;
    std::optional<MoveLesson> m_lesson;
};

#endif // COACHBOARD_H
