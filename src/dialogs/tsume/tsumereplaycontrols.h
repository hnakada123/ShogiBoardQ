#ifndef TSUMEREPLAYCONTROLS_H
#define TSUMEREPLAYCONTROLS_H

/// @file tsumereplaycontrols.h
/// @brief 詰将棋を解く画面の、手順の再生の操作欄（局面送りと「元の手順に戻る」）

#include "tsumeplaycoordinator.h"

#include <QWidget>

class QPushButton;

/// 手順を1局面ずつ送るボタンの列。押せるかどうかは TsumePlayCoordinator::controlStates() に従う
class TsumeReplayControls : public QWidget
{
    Q_OBJECT
public:
    explicit TsumeReplayControls(TsumePlayCoordinator* coordinator, QWidget* parent = nullptr);

    void applyStates(const TsumePlayCoordinator::ControlStates& states);

private slots:
    void goFirst();
    void goPrevious();
    void goNext();
    void goLast();

private:
    QPushButton* addButton(const QString& text, const QString& name);

    TsumePlayCoordinator* m_coordinator = nullptr;
    QPushButton* m_first = nullptr;
    QPushButton* m_previous = nullptr;
    QPushButton* m_next = nullptr;
    QPushButton* m_last = nullptr;
    QPushButton* m_leaveVariation = nullptr;
};

#endif // TSUMEREPLAYCONTROLS_H
