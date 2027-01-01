/// @file coachcontroller.cpp
/// @brief 局面の切り替えで指導用の解析を破棄する（局面が変わらなければ残す）

#include "coachcontroller.h"

#include "appactivitystate.h"
#include "coachdialog.h"
#include "dialogutils.h"
#include "kifunavigationstate.h"
#include "localgameuicontroller.h"
#include "operationpolicy.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "shogienginethinkingmodel.h"
#include "shogiinforecord.h"

#include <QMenu>

using Activity = AppActivityState::Activity;

CoachController::CoachController(const Deps& deps)
    : m_deps(deps)
{
    connect(deps.activity, &AppActivityState::changed, this, &CoachController::activityChanged);
    connect(deps.nav, &KifuNavigationState::changed, this, &CoachController::refresh);
}

CoachDialog* CoachController::dialog()
{
    if (!m_dialog) {
        m_dialog = new CoachDialog(m_deps.window);
        connect(m_dialog, &CoachDialog::startRequested, this, &CoachController::startGame);
    }
    return m_dialog;
}

void CoachController::startGame(Turn human)
{
    m_deps.local->startGameFromCurrentPositionWithShidare(human, m_dialog);
    // ダイアログや未保存の確認で取りやめた・始められなかったら、指導盤に戻る
    if (!m_deps.activity->is(Activity::DuringGame) && m_dialog && m_dialog->isVisible())
        DialogUtils::bringToFront(m_dialog);
}

void CoachController::open()
{
    if (!m_deps.policy->capabilities().canCoach) return;
    m_snapshot = false;
    DialogUtils::bringToFront(dialog());
    refresh();
}

void CoachController::close()
{
    if (m_dialog) m_dialog->close();
}

void CoachController::activityChanged()
{
    if (!m_deps.policy->capabilities().canCoach) {
        close();
        return;
    }
    // 検討・棋譜解析が始まった・終わっただけなら、読んでいる解説は残す
    if (m_deps.activity->is(Activity::DuringGame)) m_snapshot = false;
    refresh();
}

void CoachController::refresh()
{
    if (!m_dialog || !m_dialog->isVisible() || m_snapshot) return;
    const auto caps = m_deps.policy->capabilities();
    const auto position = m_deps.nav->currentUsiPosition();
    if (!caps.canCoach || !position) {
        close();
        return;
    }
    const bool playing = m_deps.activity->is(Activity::DuringGame);
    const bool waiting = playing && !m_deps.policy->isHumanTurnNow();
    // 分岐が足された・検討が終わったなど、局面の変わらない知らせでは、出しているヒントや解説を消さない
    if (m_dialog->isFollowing(position->sfen(), playing, waiting)) {
        m_dialog->setCanStart(caps.canStartLocalGame);
        return;
    }
    m_dialog->follow(position->sfen(), playing, waiting, caps.canStartLocalGame);
}

void CoachController::considerationMenu(ShogiEngineThinkingModel* model, int row, QMenu* menu)
{
    const auto* record = model ? model->recordAt(row) : nullptr;
    if (!record || !menu || !m_deps.policy->capabilities().canCoach) return;
    // 検討中は表の行が次々更新されるため、右クリックした瞬間の手順を使う。
    m_candidate = MoveLesson::make(record->pv().baseSfen(), record->pv().usiMoves());
    m_played.reset();
    addExplanation(menu);
}

void CoachController::analysisMenu(int row, QMenu* menu)
{
    const auto* item = m_deps.analysis->row(row);
    if (!item || !menu || !m_deps.policy->capabilities().canCoach) return;
    const auto* best = m_deps.analysis->row(m_deps.analysis->bestLineRow(row));
    m_played = MoveLesson::make(item->beforeSfen, QStringList{item->lastUsiMove} + item->pv.usiMoves());
    if (best && item->hasComparableCandidate()) {
        m_candidate = MoveLesson::make(item->beforeSfen, best->pv.usiMoves());
        if (item->matchesCandidate()) m_played.reset();
    } else {
        m_candidate = item->ply == 0 ? MoveLesson::make(item->sfen, item->pv.usiMoves()) : m_played;
        m_played.reset();
    }
    addExplanation(menu);
}

void CoachController::addExplanation(QMenu* menu)
{
    if (!m_candidate || m_deps.activity->is(Activity::DuringGame)) return;
    auto* action = menu->addAction(tr("この手の意味を盤で見る…"));
    action->setObjectName(QStringLiteral("explainMove"));
    connect(action, &QAction::triggered, this, &CoachController::showExplanation);
}

void CoachController::showExplanation()
{
    if (!m_candidate || !m_deps.policy->capabilities().canCoach || m_deps.activity->is(Activity::DuringGame)) return;
    m_snapshot = true;
    dialog()->explain(*m_candidate, m_played);
    DialogUtils::bringToFront(m_dialog);
}

CoachSnapshot CoachController::coachingSnapshot() const
{
    CoachSnapshot snap;
    const auto caps = m_deps.policy->capabilities();
    if (!caps.canCoach) {
        snap.canCoach = false;
        snap.open = false;
        snap.state = CoachSnapshot::State::Unavailable;
        return snap;
    }
    if (!m_dialog || !m_dialog->isVisible()) {
        snap.canCoach = true;
        snap.open = false;
        snap.state = CoachSnapshot::State::Closed;
        if (const auto position = m_deps.nav->currentUsiPosition()) {
            snap.mainSfen = position->sfen();
        }
        return snap;
    }
    return m_dialog->snapshot();
}
