#ifndef COACHCONTROLLER_H
#define COACHCONTROLLER_H

/// @file coachcontroller.h
/// @brief 指導盤の起動・局面追従と助言を出せる状態の監視

#include <QObject>
#include <QPointer>
#include "coachsnapshot.h"
#include "movelesson.h"
#include "shogitypes.h"

class AppActivityState;
class CoachDialog;
class KifuAnalysisListModel;
class KifuNavigationState;
class LocalGameUiController;
class OperationPolicy;
class QWidget;
class QMenu;
class ShogiEngineThinkingModel;

class CoachController : public QObject
{
    Q_OBJECT
public:
    struct Deps {
        QWidget* window;
        AppActivityState* activity;
        const OperationPolicy* policy;
        const KifuNavigationState* nav;
        LocalGameUiController* local;
        const KifuAnalysisListModel* analysis;
    };
    explicit CoachController(const Deps& deps);
    void open();
    void close();
    void considerationMenu(ShogiEngineThinkingModel* model, int row, QMenu* menu);
    void analysisMenu(int row, QMenu* menu);
    /// 自動化 API（coach.context）向けの指導盤スナップショット（対局秘匿ポリシーに従う）
    CoachSnapshot coachingSnapshot() const;

private:
    CoachDialog* dialog();
    /// 指導盤を手前に出す（閉じた・最小化した・本体の後ろに回したときも）
    void present();
    void startGame(Turn human);
    void refresh();
    void activityChanged();
    void addExplanation(QMenu* menu);
    void showExplanation();
    std::optional<MoveLesson> m_candidate;
    std::optional<MoveLesson> m_played;

    const Deps m_deps;
    QPointer<CoachDialog> m_dialog;
    bool m_snapshot = false;
};

#endif // COACHCONTROLLER_H
