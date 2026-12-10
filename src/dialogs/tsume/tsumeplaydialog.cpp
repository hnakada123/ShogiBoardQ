/// @file tsumeplaydialog.cpp
/// @brief 詰将棋対局ダイアログの実装

#include "tsumeplaydialog.h"

#include "boardinteractioncontroller.h"
#include "boardviewerwidget.h"
#include "dialogutils.h"
#include "kifusavedialogs.h"
#include "pvboarddialog.h"
#include "pvmovestrip.h"
#include "pvtext.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "tsumehintcontrol.h"
#include "tsumekifuexport.h"
#include "tsumelinereplay.h"
#include "tsumepiecerolewindow.h"
#include "tsumeplaycoordinator.h"
#include "tsumeplaystatuspresenter.h"
#include "tsumereplylistwindow.h"
#include "tsumereplysurvey.h"
#include "tsumeshogisettings.h"
#include "usimove.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDir>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <algorithm>
#include <limits>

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
    m_outcomeTimer.setSingleShot(true);
    m_outcomeTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_outcomeTimer, &QTimer::timeout, this, &TsumePlayDialog::showPendingOutcome);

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
    connect(m_coordinator, &TsumePlayCoordinator::outcomeReady, this, &TsumePlayDialog::showOutcome);
    connect(m_coordinator, &TsumePlayCoordinator::reviewWindowsShouldClose,
            this, &TsumePlayDialog::closeReviewWindows);
    connect(m_hintControl, &TsumeHintControl::requestHint, m_coordinator, &TsumePlayCoordinator::requestHint);
    connect(m_hintControl, &TsumeHintControl::clearHint, m_coordinator, &TsumePlayCoordinator::clearHint);
    updateState();
}

TsumePlayDialog::~TsumePlayDialog()
{
    cancelPendingOutcome();
    closeNoticeBox();
    m_coordinator->cancelAll();
    if (!m_prefsSaved) savePlayPreferences();
    m_interaction->clearAllHighlights();
}

void TsumePlayDialog::done(int result)
{
    cancelPendingOutcome();
    closeNoticeBox();
    closeReviewWindows();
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

void TsumePlayDialog::cancelPendingOutcome()
{
    m_outcomeTimer.stop();
    m_pendingOutcome.clear();
}

void TsumePlayDialog::closeNoticeBox()
{
    if (m_noticeBox) m_noticeBox->close();
}

void TsumePlayDialog::setProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                                 TsumeEvaluationCache* cache, TsumeProgressRepository* repository, int timeoutSec)
{
    cancelPendingOutcome();
    closeNoticeBox();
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
    cancelPendingOutcome();
    closeNoticeBox();
    m_interaction->cancelPendingClick();
    m_interaction->clearAllHighlights();
    m_view->endDrag();
    m_coordinator->restartProblem();
    syncBoardChrome();
}

void TsumePlayDialog::syncBoardChrome()
{
    applyBoardOrientation();
    m_view->chrome()->card(Turn::Black)->setName(playerName(Turn::Black));
    m_view->chrome()->card(Turn::White)->setName(playerName(Turn::White));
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

QString TsumePlayDialog::playerName(Turn side) const
{
    const bool attacker = (side == Turn::Black) == m_coordinator->session()->attackerIsBlack();
    return attacker ? tr("あなた") : tr("コンピューター");
}

bool TsumePlayDialog::acceptsInput() const
{
    return m_coordinator->acceptsBoardInput();
}

void TsumePlayDialog::submit(const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    bool accepted = false;
    if (move) {
        const bool wasReviewing = m_coordinator->reviewing();
        accepted = m_coordinator->submitMove(move->toString());
        if (wasReviewing && accepted) emit movePlayed();
    }
    m_interaction->onMoveApplied(from, to, accepted);
}

void TsumePlayDialog::onBoardPositionChanged(const QString& sfen, const QString& move, bool playSound)
{
    cancelPendingOutcome();
    m_view->endDrag();
    m_interaction->cancelPendingClick();
    m_board->setSfen(sfen);
    m_interaction->showLastMove(move);
    if (playSound) emit movePlayed();
}

void TsumePlayDialog::onHintHighlightsChanged(const QList<BoardLocation>& locations)
{
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Hint, locations);
}

void TsumePlayDialog::updateState()
{
    cancelPendingOutcome();
    if (!acceptsInput()) m_interaction->cancelPendingClick();

    const QString header = TsumePlayStatusPresenter::headerText(*m_coordinator);
    if (!header.isEmpty()) m_problemUi.header->setText(header);
    if (m_coordinator->repository() && !m_coordinator->problem().sfen.isEmpty()) {
        m_problemUi.history->setText(TsumePlayStatusPresenter::historyText(*m_coordinator));
    }
    if (!m_coordinator->reviewing()) {
        m_infoUi.status->setText(TsumePlayStatusPresenter::gameStatusText(*m_coordinator));
    }
    applyControlStates();
    updateReplayInfo();
    surveyReplies();
}

void TsumePlayDialog::showOutcome(TsumeGameSession::Outcome outcome, int remaining)
{
    cancelPendingOutcome();
    const QString message = TsumePlayStatusPresenter::formatOutcomeMessage(*m_coordinator, outcome, remaining);
    m_infoUi.status->setText(message);
    if (outcome == TsumeGameSession::Outcome::NoMate || outcome == TsumeGameSession::Outcome::TooLong) {
        // 玉方の応手を描いた盤面を1秒間確認できるようにしてから通知する
        m_pendingOutcome = message;
        m_outcomeTimer.start(1000);
        return;
    }
    if (outcome == TsumeGameSession::Outcome::Solved) {
        // 正解確定時は同期クリック完了直後にモーダル通知する（進行中の非同期探索はない）
        DialogUtils::information(this, windowTitle(), message);
        return;
    }
    showAsyncNotice(message);
}

void TsumePlayDialog::showPendingOutcome()
{
    const QString message = m_pendingOutcome;
    m_pendingOutcome.clear();
    if (message.isEmpty() || !isVisible()) return;
    showAsyncNotice(message);
}

void TsumePlayDialog::showAsyncNotice(const QString& message)
{
    closeNoticeBox();
    QMessageBox* box = DialogUtils::createNoticeBox(this, QMessageBox::Information, windowTitle(), message);
    if (!box) return;
    box->setWindowModality(Qt::ApplicationModal);
    m_noticeBox = box;
    box->show();
}

void TsumePlayDialog::updateTimeLimit()
{
    m_coordinator->setTimeLimitMs(timeoutMs());
    surveyReplies();
}

void TsumePlayDialog::openSolution()
{
    cancelPendingOutcome();
    m_coordinator->enterSolutionReview();
}

void TsumePlayDialog::examineReplies()
{
    cancelPendingOutcome();
    m_coordinator->enterGameReview();
}

void TsumePlayDialog::seekReplay(int ply)
{
    if (!m_coordinator->reviewing()) return;
    cancelPendingOutcome();
    m_coordinator->seekReplay(ply);
}

void TsumePlayDialog::replayFirst() { seekReplay(0); }
void TsumePlayDialog::replayPrevious() { seekReplay(m_coordinator->replay()->currentPly() - 1); }
void TsumePlayDialog::replayNext() { seekReplay(m_coordinator->replay()->currentPly() + 1); }
void TsumePlayDialog::replayLast() { seekReplay(std::numeric_limits<int>::max()); }

void TsumePlayDialog::leaveVariation()
{
    m_coordinator->leaveVariation();
}

void TsumePlayDialog::openMateLine()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    const std::optional<TsumeLineReplay::ReplyMate> mate = replay->replyMate();
    if (!m_coordinator->reviewing() || !mate) return;

    const std::optional<UsiMove> reply = UsiMove::parse(mate->reply);
    auto* window = new PvBoardDialog(PvText::play(mate->sfen, mate->moves, reply ? reply->to : BoardSquare{}), this);
    window->setObjectName(QStringLiteral("tsumeMateLineWindow"));
    window->setWindowTitle(
        tr("%1 の後の詰み手順").arg(m_presenter.lineLabels().value(replay->variation()->replyPly + 1)));
    window->setPlayerNames(playerName(Turn::Black), playerName(Turn::White));
    window->setLastMove(mate->reply);
    window->setFlipMode(m_viewer->isFlipped());
    window->setSquareSize(m_view->squareSize());
    window->setAttribute(Qt::WA_DeleteOnClose);
    if (m_mateLineWindow) {
        window->move(m_mateLineWindow->pos());
        m_mateLineWindow->close();
    }
    m_mateLineWindow = window;
    DialogUtils::showWindow(window);
}

void TsumePlayDialog::openReplyList()
{
    if (!m_coordinator->reviewing()) return;
    if (!m_replyListWindow) {
        auto* window = new TsumeReplyListWindow(m_coordinator->replay(), m_coordinator->survey(), this);
        window->setAttribute(Qt::WA_DeleteOnClose);
        connect(window, &TsumeReplyListWindow::replyChosen, this, &TsumePlayDialog::chooseReply);
        connect(window, &QDialog::finished, this, &TsumePlayDialog::replyListClosed);
        placeBesideDialog(window);
        m_replyListWindow = window;
    }
    surveyReplies();
    DialogUtils::showWindow(m_replyListWindow);
    m_replyListWindow->raise();
    m_replyListWindow->activateWindow();
}

void TsumePlayDialog::placeBesideDialog(QWidget* window) const
{
    const QScreen* currentScreen = this->screen();
    if (!currentScreen) return;
    const QRect frame = frameGeometry();
    const QRect screenRect = currentScreen->availableGeometry();
    const int width = window->width() + frame.width() - this->width();
    int x = frame.right() + 1;
    if (x + width > screenRect.right()) x = frame.left() - width;
    if (x >= screenRect.left()) window->move(x, frame.top());
}

void TsumePlayDialog::replyListClosed()
{
    // 閉じた窓は削除されるまで残るので、ここで手放す。残すと、その間に局面が替わったとき、
    // 見せる先の無い応手の調査を始めて、共有の判定器を占めてしまう
    m_coordinator->survey()->cancel();
    m_replyListWindow = nullptr;
}

void TsumePlayDialog::chooseReply(int ply, const QString& move)
{
    m_coordinator->chooseReply(ply, move);
}

void TsumePlayDialog::onBoardRightClicked(const BoardLocation& loc)
{
    // つまんだ駒を放す右クリックは、盤の操作（BoardInteractionController）に任せる
    if (m_interaction->hasPendingInput() || !loc.isBoard()) return;
    const BoardSquare target = loc.square;
    using Check = TsumePlayCoordinator::PieceRoleCheck;
    const Check check = m_coordinator->pieceRoleCheck(target);
    if (check == Check::NoPiece) return;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("tsumePieceMenu"));
    QAction* examine = menu.addAction(tr("この駒の働きを調べる"));
    examine->setObjectName(QStringLiteral("tsumeExaminePiece"));
    QString reason;
    switch (check) {
    case Check::NotOnSolution: reason = tr("「正解手順」で手順を再生している間に調べられます"); break;
    case Check::Loading: reason = tr("正解手順を確かめ終えてから調べられます"); break;
    case Check::NotInStart: reason = tr("問題の局面に無い駒（打った駒）は調べられません"); break;
    case Check::DefenderKing: reason = tr("玉方の玉は調べられません"); break;
    case Check::Available:
    case Check::NoPiece: break;
    }
    if (!reason.isEmpty()) {
        examine->setEnabled(false);
        menu.addAction(reason)->setEnabled(false);
    }
    // メニューを開いている間に局面が替わることがあるので、調べるときに確かめ直す（openPieceRole）
    if (menu.exec(QCursor::pos()) != examine) return;
    openPieceRole(target);
}

void TsumePlayDialog::openPieceRole(BoardSquare square)
{
    if (!m_coordinator->examinePiece(square)) return;
    if (!m_pieceRoleWindow) {
        auto* window = new TsumePieceRoleWindow(m_coordinator->pieceRole(), this);
        window->setAttribute(Qt::WA_DeleteOnClose);
        connect(window, &TsumePieceRoleWindow::findingChosen, this, &TsumePlayDialog::choosePieceRoleFinding);
        connect(window, &QDialog::finished, this, &TsumePlayDialog::pieceRoleClosed);
        placeBesideDialog(window);
        m_pieceRoleWindow = window;
    }
    m_pieceRoleWindow->refresh();
    DialogUtils::showWindow(m_pieceRoleWindow);
    m_pieceRoleWindow->raise();
    m_pieceRoleWindow->activateWindow();
}

void TsumePlayDialog::pieceRoleClosed()
{
    // 見せる先の無い調査で、共有の判定器を占めない
    m_coordinator->cancelPieceRole();
    m_pieceRoleWindow = nullptr;
}

void TsumePlayDialog::choosePieceRoleFinding(int ply, const QString& move)
{
    m_coordinator->choosePieceRoleFinding(ply, move);
}

void TsumePlayDialog::surveyReplies()
{
    if (!m_replyListWindow) return;
    if (m_coordinator->reviewing() && m_coordinator->replay()->choicePly() >= 0) {
        // TsumeReplySurvey::survey() が changed() を1回発火し、TsumeReplyListWindow::refresh() が呼ばれる
        m_coordinator->surveyCurrentReplies(true);
        return;
    }
    m_coordinator->survey()->cancel();
    m_replyListWindow->refresh();
}

void TsumePlayDialog::closeReviewWindows()
{
    if (m_mateLineWindow) m_mateLineWindow->close();
    if (m_replyListWindow) m_replyListWindow->close();
    if (m_pieceRoleWindow) m_pieceRoleWindow->close();
}

void TsumePlayDialog::copyLine()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    if (!m_coordinator->reviewing() || !replay->available()) return;
    QApplication::clipboard()->setText(m_presenter.copyLineText(m_coordinator->problem().sfen, *replay));
}

void TsumePlayDialog::copyKifu()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    if (!m_coordinator->reviewing() || !replay->available()) return;
    const TsumeKifuExport::Record record = m_presenter.buildExaminedRecord(
        m_coordinator->problem().sfen, m_coordinator->problemNumber(), m_coordinator->totalPlies(),
        m_coordinator->session()->attackerIsBlack(), *replay);
    QApplication::clipboard()->setText(record.lines(KifuFormat::Kif).join(QLatin1Char('\n')));
    m_infoUi.status->setText(tr("棋譜をコピーしました（調べた変化: %1）。詰将棋の画面と問題一覧を閉じてから、"
                                "本体の「編集」→「棋譜貼り付け…」で開けます。")
                                 .arg(replay->examinedLines().size()));
}

void TsumePlayDialog::saveKifu()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    if (!m_coordinator->reviewing() || !replay->available()) return;
    const TsumeKifuExport::Record record = m_presenter.buildExaminedRecord(
        m_coordinator->problem().sfen, m_coordinator->problemNumber(), m_coordinator->totalPlies(),
        m_coordinator->session()->attackerIsBlack(), *replay);
    const qsizetype examined = replay->examinedLines().size();
    QString error;
    const QString path = KifuSaveDialogs::saveViaDialog(
        this, std::bind(&TsumeKifuExport::Record::lines, &record, std::placeholders::_1, std::placeholders::_2),
        tr("詰将棋_第%1問_%2手詰").arg(m_coordinator->problemNumber()).arg(m_coordinator->totalPlies())
            + QStringLiteral(".kifu"),
        std::bind(&TsumeKifuExport::Record::lossIn, &record, std::placeholders::_1), &error);
    if (!error.isEmpty()) DialogUtils::warning(this, tr("棋譜の保存"), error);
    if (path.isEmpty()) return;
    m_infoUi.status->setText(
        tr("棋譜を保存しました（調べた変化: %1）: %2").arg(examined).arg(QDir::toNativeSeparators(path)));
}

void TsumePlayDialog::returnToGame()
{
    m_coordinator->returnToGame();
}

void TsumePlayDialog::stopSearch()
{
    m_coordinator->stopSearch();
}

void TsumePlayDialog::retrySearch()
{
    m_coordinator->retrySearch();
}

void TsumePlayDialog::applyControlStates()
{
    const auto controls = m_coordinator->controlStates();
    const bool reviewing = m_coordinator->reviewing();
    m_actionUi.restart->setEnabled(controls.restart);
    m_actionUi.undo->setEnabled(controls.undo);
    m_actionUi.examine->setEnabled(controls.examine);
    m_actionUi.stop->setEnabled(controls.stop);
    m_actionUi.retry->setEnabled(controls.retry);
    const bool showSearchAction = controls.stop || controls.retry;
    m_actionUi.search->setVisible(showSearchAction);
    if (showSearchAction) {
        m_actionUi.search->setCurrentWidget(controls.stop ? m_actionUi.stop : m_actionUi.retry);
    }

    m_replayUi.showSolution->setEnabled(controls.showSolution);
    m_replayUi.first->setEnabled(controls.replayBack);
    m_replayUi.previous->setEnabled(controls.replayBack);
    m_replayUi.next->setEnabled(controls.replayForward);
    m_replayUi.last->setEnabled(controls.replayForward);
    m_replayUi.leaveVariation->setEnabled(controls.leaveVariation);
    m_replayUi.mateLine->setEnabled(controls.mateLine);
    m_replayUi.replyList->setEnabled(controls.replyList);
    m_replayUi.replyListSlot->setCurrentWidget(
        reviewing ? static_cast<QWidget*>(m_replayUi.replyList) : m_hintControl);
    m_hintControl->setAvailable(controls.hint);
    m_hintControl->setShowingClear(m_coordinator->hintShowingClear());

    m_replayUi.copyKifu->setEnabled(controls.copyKifu);
    m_replayUi.copyKifu->setVisible(reviewing);
    m_replayUi.saveKifu->setEnabled(controls.copyKifu);
    m_replayUi.saveKifu->setVisible(reviewing);
    m_replayUi.mateLine->setVisible(controls.mateLine);
    m_replayUi.returnToGame->setEnabled(controls.returnToGame);

    m_replayUi.modeButton->setCurrentWidget(reviewing ? m_replayUi.returnToGame : m_replayUi.showSolution);
    m_infoUi.stack->setCurrentIndex(reviewing ? 1 : 0);
    m_actionUi.stack->setCurrentWidget(reviewing ? m_replayUi.row : m_actionUi.game);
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
