#ifndef COACHBOARD_H
#define COACHBOARD_H

/// @file coachboard.h
/// @brief 本譜から独立した指導盤。開始局面でのみ試し手を受け付ける。

#include "boardinputroute.h"
#include "boardviewerwidget.h"
#include "movelesson.h"

class BoardInteractionController;

class CoachBoard : public BoardViewerWidget, private BoardInputRoute
{
    Q_OBJECT
public:
    explicit CoachBoard(QWidget* parent);
    void present(const QString& sfen, const MoveLesson* lesson, int level);
    void setTrialEnabled(bool enabled);

signals:
    void trialRequested(const QString& move);

private:
    bool acceptsInput() const override;
    void submit(const BoardLocation& from, const BoardLocation& to) override;
    void annotate();
    void saveZoom();

    BoardInteractionController* m_input;
    bool m_trial = false;
    int m_level = 0;
    std::optional<MoveLesson> m_lesson;
};

#endif // COACHBOARD_H
