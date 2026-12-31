/// @file tsumeplaydialog.cpp
/// @brief 詰将棋対局ダイアログの実装

#include "tsumeplaydialog.h"

#include "boardinteractioncontroller.h"
#include "boardviewerwidget.h"
#include "pvmovestrip.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "tsumehintcontrol.h"
#include "tsumekifuexportbar.h"
#include "tsumelinereplay.h"
#include "tsumeplaycoordinator.h"
#include "tsumeplaystatuspresenter.h"
#include "tsumereplaycontrols.h"
#include "tsumereviewwindows.h"
#include "tsumeshogisettings.h"
#include "tsumestatusbar.h"
#include "usimove.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>

namespace {
/// 対局の状態に合う、盤の下の案内の見た目
TsumeStatusBar::Kind statusKind(TsumeGameSession::State state)
{
    switch (state) {
    case TsumeGameSession::State::Solved: return TsumeStatusBar::Kind::Solved;
    case TsumeGameSession::State::Failed: return TsumeStatusBar::Kind::Failed;
    case TsumeGameSession::State::Paused: return TsumeStatusBar::Kind::Notice;
    case TsumeGameSession::State::Empty:
    case TsumeGameSession::State::Ready:
    case TsumeGameSession::State::Thinking: break;
    }
    return TsumeStatusBar::Kind::Guide;
}
} // namespace

TsumePlayDialog::TsumePlayDialog(QWidget* parent)
    : TsumePlayDialog(nullptr, parent)
{
}

TsumePlayDialog::TsumePlayDialog(TsumeAnalysisService* sharedService, QWidget* parent)
    : AppDialog(parent)
    , m_coordinator(new TsumePlayCoordinator(sharedService, this))
    , m_board(new ShogiBoard(this))
{
    setObjectName(QStringLiteral("tsumePlayDialog"));
    setWindowTitle(tr("詰将棋対局"));

    m_board->setSfen(SfenUtils::hirateSfen());
    buildUi();

    const auto preferences = TsumeshogiSettings::playPreferences();
    {
        // 判定時間は問題一覧の値を setProblem で受け取る（ここでは保存も復元もしない）
        const QSignalBlocker blocker(m_problemUi.timeout);
        m_problemUi.timeout->setValue(TsumeshogiSettings::CollectionPreferences{}.timeoutSec);
    }
    m_view->setSquareSize(preferences.squareSize);
    m_boardRotated = preferences.boardRotated;
    m_coordinator->setTimeLimitMs(timeoutMs());

    connect(m_coordinator, &TsumePlayCoordinator::stateChanged, this, &TsumePlayDialog::updateState);
    connect(m_coordinator, &TsumePlayCoordinator::boardPositionChanged,
            this, &TsumePlayDialog::onBoardPositionChanged);
    connect(m_coordinator, &TsumePlayCoordinator::hintHighlightsChanged,
            this, &TsumePlayDialog::onHintHighlightsChanged);
    connect(m_coordinator, &TsumePlayCoordinator::movePlayed, this, &TsumePlayDialog::movePlayed);
    connect(m_hintControl, &TsumeHintControl::requestHint, m_coordinator, &TsumePlayCoordinator::requestHint);
    connect(m_hintControl, &TsumeHintControl::clearHint, m_coordinator, &TsumePlayCoordinator::clearHint);
    updateState();
}

TsumePlayDialog::~TsumePlayDialog()
{
    m_coordinator->cancelAll();
    if (!m_prefsSaved) savePlayPreferences();
    m_interaction->clearAllHighlights();
}

void TsumePlayDialog::done(int result)
{
    m_windows->closeAll();
    m_coordinator->cancelAll();
    savePlayPreferences();
    m_prefsSaved = true;
    QDialog::done(result);
}

void TsumePlayDialog::savePlayPreferences()
{
    auto preferences = TsumeshogiSettings::playPreferences();
    preferences.squareSize = m_view->squareSize();
    preferences.boardRotated = m_boardRotated;
    TsumeshogiSettings::playPreferences.set(preferences);
}

void TsumePlayDialog::setProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                                 TsumeEvaluationCache* cache, TsumeProgressRepository* repository, int timeoutSec)
{
    m_presenter.reset();
    m_infoUi.line->strip()->setLine({}, {});
    {
        const QSignalBlocker blocker(m_problemUi.timeout);
        m_problemUi.timeout->setValue(timeoutSec);
    }
    m_interaction->cancelPendingClick();
    m_interaction->clearAllHighlights();
    m_view->endDrag();
    m_coordinator->configureProblem(problem, number, enginePath, cache, repository, timeoutMs());
    syncBoardChrome();
}

void TsumePlayDialog::setProblemNavigation(bool hasPrevious, bool hasNext)
{
    m_problemUi.previous->setEnabled(hasPrevious);
    m_problemUi.next->setEnabled(hasNext);
    applyControlStates();
}

int TsumePlayDialog::timeoutSec() const
{
    return m_problemUi.timeout->value();
}

int TsumePlayDialog::timeoutMs() const
{
    return m_problemUi.timeout->value() * 1000;
}

void TsumePlayDialog::selectProblem()
{
    m_interaction->cancelPendingClick();
    m_interaction->clearAllHighlights();
    m_view->endDrag();
    m_coordinator->restartProblem();
    syncBoardChrome();
}

void TsumePlayDialog::syncBoardChrome()
{
    applyBoardOrientation();
    m_view->chrome()->card(Turn::Black)->setName(TsumePlayStatusPresenter::playerName(*m_coordinator, Turn::Black));
    m_view->chrome()->card(Turn::White)->setName(TsumePlayStatusPresenter::playerName(*m_coordinator, Turn::White));
}

void TsumePlayDialog::cancelBoardSelection()
{
    m_interaction->cancelInput();
}

void TsumePlayDialog::applyBoardOrientation()
{
    m_viewer->setFlipped(!m_coordinator->session()->attackerIsBlack() != m_boardRotated);
}

void TsumePlayDialog::onFlipToggled(bool flipped)
{
    m_boardRotated = flipped != !m_coordinator->session()->attackerIsBlack();
}

bool TsumePlayDialog::acceptsInput() const
{
    return m_coordinator->acceptsBoardInput();
}

void TsumePlayDialog::submit(const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    m_interaction->onMoveApplied(from, to, move && m_coordinator->submitMove(move->toString()));
}

void TsumePlayDialog::onBoardPositionChanged(const QString& sfen, const QString& move)
{
    m_view->endDrag();
    m_interaction->cancelPendingClick();
    m_board->setSfen(sfen);
    m_interaction->showLastMove(move);
}

void TsumePlayDialog::onHintHighlightsChanged(const QList<BoardLocation>& locations)
{
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Hint, locations);
}

void TsumePlayDialog::updateState()
{
    if (!acceptsInput()) m_interaction->cancelPendingClick();

    const QString header = TsumePlayStatusPresenter::headerText(*m_coordinator);
    if (!header.isEmpty()) m_problemUi.header->setText(header);
    if (m_coordinator->repository() && !m_coordinator->problem().sfen.isEmpty()) {
        m_problemUi.history->setText(TsumePlayStatusPresenter::historyText(*m_coordinator));
    }
    if (!m_coordinator->reviewing()) {
        m_infoUi.status->showMessage(statusKind(m_coordinator->session()->state()),
                              TsumePlayStatusPresenter::gameStatusText(*m_coordinator));
    }
    applyControlStates();
    updateReplayInfo();
    m_windows->refreshReplyList();
}

void TsumePlayDialog::updateTimeLimit()
{
    m_coordinator->setTimeLimitMs(timeoutMs());
    m_windows->refreshReplyList();
}

void TsumePlayDialog::onBoardRightClicked(const BoardLocation& loc)
{
    // つまんだ駒を放す右クリックは、盤の操作（BoardInteractionController）に任せる
    if (m_interaction->hasPendingInput() || !loc.isBoard()) return;
    m_windows->showPieceMenu(loc.square);
}

void TsumePlayDialog::copyLine()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    if (!m_coordinator->reviewing() || !replay->available()) return;
    QApplication::clipboard()->setText(m_presenter.copyLineText(m_coordinator->problem().sfen, *replay));
}

void TsumePlayDialog::showNotice(const QString& text)
{
    m_infoUi.status->setText(text);
}

void TsumePlayDialog::applyControlStates()
{
    const auto controls = m_coordinator->controlStates();
    const bool reviewing = m_coordinator->reviewing();
    m_actionUi.restart->setEnabled(controls.restart);
    m_actionUi.undo->setEnabled(controls.undo);
    m_infoUi.status->setActions(controls.undo, m_problemUi.next->isEnabled());
    m_actionUi.examine->setEnabled(controls.examine);
    m_actionUi.stop->setEnabled(controls.stop);
    m_actionUi.retry->setEnabled(controls.retry);
    const bool showSearchAction = controls.stop || controls.retry;
    m_actionUi.search->setVisible(showSearchAction);
    if (showSearchAction) {
        m_actionUi.search->setCurrentWidget(controls.stop ? m_actionUi.stop : m_actionUi.retry);
    }

    m_replayUi.showSolution->setEnabled(controls.showSolution);
    m_replayUi.controls->applyStates(controls);
    m_replayUi.mateLine->setEnabled(controls.mateLine);
    m_replayUi.replyList->setEnabled(controls.replyList);
    m_replayUi.replyListSlot->setCurrentWidget(
        reviewing ? static_cast<QWidget*>(m_replayUi.replyList) : m_hintControl);
    m_hintControl->setAvailable(controls.hint);
    m_hintControl->setShowingClear(m_coordinator->hintShowingClear());

    m_replayUi.kifu->setExportEnabled(controls.copyKifu);
    m_replayUi.kifu->setVisible(reviewing);
    m_replayUi.mateLine->setVisible(controls.mateLine);
    m_replayUi.returnToGame->setEnabled(controls.returnToGame);

    m_replayUi.modeButton->setCurrentWidget(reviewing ? m_replayUi.returnToGame : m_replayUi.showSolution);
    m_infoUi.stack->setCurrentIndex(reviewing ? 1 : 0);
    m_actionUi.stack->setCurrentWidget(reviewing ? static_cast<QWidget*>(m_replayUi.controls) : m_actionUi.game);
}

void TsumePlayDialog::updateReplayInfo()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    const bool reviewing = m_coordinator->reviewing();
    const bool replaying = reviewing && replay->available();
    if (!replaying) {
        m_infoUi.line->strip()->setLine({}, {});
        m_presenter.reset();
    }
    m_infoUi.copyLine->setEnabled(replaying);
    if (!reviewing) {
        m_infoUi.lineStatus->setText(tr("正解手順:"));
        return;
    }
    if (!replaying) {
        const bool loading = replay->loading();
        m_infoUi.lineStatus->setText(loading ? tr("正解手順を確認中…") : tr("正解手順: 未確認"));
        m_infoUi.status->setText(loading ? tr("正解手順を取得しています。探索中止または対局に戻る操作で中断できます。")
                                         : replay->detail());
        return;
    }
    showReplayLine();
    const bool mainSolution = replay->base() == TsumeLineReplay::Base::Solution && !replay->variation();
    m_infoUi.copyLine->setText(mainSolution ? tr("正解手順をコピー") : tr("表示中の手順をコピー"));
    m_infoUi.lineStatus->setText(m_presenter.replayHeading(*replay));
    m_infoUi.status->setText(m_presenter.replayGuide(
        m_coordinator->problem().sfen, m_coordinator->session()->attackerIsBlack(), *replay));
}

void TsumePlayDialog::showReplayLine()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    PvMoveStrip* strip = m_infoUi.line->strip();
    const TsumeReplayPresenter::LineUpdate update = m_presenter.syncLine(m_coordinator->problem().sfen, *replay);
    if (update.changed) {
        strip->setLine(update.labels, update.ending, update.heading);
    }
    strip->setCurrent(replay->currentPly());
}
