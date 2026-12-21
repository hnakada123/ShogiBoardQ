/// @file localgameuicontroller.cpp
/// @brief ローカル対局の画面操作コントローラの実装

#include "localgameuicontroller.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QMessageBox>

#include "consecutivegameseries.h"
#include "handicaps.h"
#include "josekibooksession.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "kifunavigationstate.h"
#include "livegamesession.h"
#include "logcategories.h"
#include "mainwindowappearancecontroller.h"
#include "matchrecordsession.h"
#include "notificationpresenter.h"
#include "sessionresetcoordinator.h"
#include "shogiview.h"
#include "startgamedialog.h"
#include "timedisplaypresenter.h"

namespace {

bool isEditedStart(const QString& raw)
{
    return !raw.trimmed().isEmpty() && !Handicaps::isHirate(raw);
}

} // namespace

LocalGameUiController::LocalGameUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.match && m_deps.recordSession && m_deps.consecutive && m_deps.reset
             && m_deps.navState && m_deps.liveSession && m_deps.document
             && m_deps.timePresenter && m_deps.kifuFileController && m_deps.shogiView && m_deps.appearance);

    // 棋譜を変えたら、中断した対局は再開できない
    KifuBranchTree* tree = m_deps.navState->tree();
    connect(tree, &KifuBranchTree::nodeAppended, this, &LocalGameUiController::discardInterruptedGame);
    connect(tree, &KifuBranchTree::childrenReordered, this, &LocalGameUiController::discardInterruptedGame);
    connect(tree, &KifuBranchTree::subtreeRemoved, this, &LocalGameUiController::discardInterruptedGame);
    connect(tree, &KifuBranchTree::reset, this, &LocalGameUiController::discardInterruptedGame);
}

LocalGameUiController::~LocalGameUiController() = default;

QString LocalGameUiController::recordStartSfen() const
{
    return m_deps.document->startSfen();
}

// ============================================================
// 対局の開始
// ============================================================

void LocalGameUiController::startGameFromDialog()
{
    openStartGameDialog(std::nullopt);
}

void LocalGameUiController::startGameFromCurrentPositionWithShidare(Turn humanSide)
{
    openStartGameDialog(humanSide);
}

void LocalGameUiController::openStartGameDialog(std::optional<Turn> presetShidareHumanSide)
{
    const bool hasEditedStart = isEditedStart(recordStartSfen());

    StartGameDialog dlg(m_deps.shogiView ? m_deps.shogiView->window() : nullptr);
    if (presetShidareHumanSide) {
        dlg.presetHumanVsBuiltinShidare(*presetShidareHumanSide);
    } else if (hasEditedStart) {
        dlg.forceCurrentPositionSelection();
    }
    dlg.setJosekiBookName(josekiBookName());
    if (dlg.exec() != QDialog::Accepted) return;

    GameStartRequest request;
    request.dialogData = dlg.data();
    if (!request.dialogData.startsFromCurrentPosition() && !m_deps.kifuFileController->confirmDiscardUnsaved()) return;

    request.recordLine = m_deps.navState->currentRecordLine();
    request.startNodeId = m_deps.navState->currentNode() ? m_deps.navState->currentNode()->nodeId() : -1;
    request.bottomSide = m_deps.shogiView->flipMode() ? Turn::White : Turn::Black;

    QString error;
    std::optional<GameStartPlan> plan = GameStartOptionsBuilder::plan(request, &error);
    if (!plan) {
        if (!error.isEmpty()) {
            NotificationPresenter::warning(m_deps.shogiView ? m_deps.shogiView->window() : nullptr,
                                           QCoreApplication::translate("GameSession", "対局開始"), error);
        }
        return;
    }
    if (m_deps.josekiBook && plan->options.usesJoseki()) {
        plan->options.josekiBook = m_deps.josekiBook->snapshot();
    }
    startGame(*plan, /*beginSeries=*/true);
}

QString LocalGameUiController::josekiBookName() const
{
    if (!m_deps.josekiBook || m_deps.josekiBook->isEmpty()) return QString();
    const QString path = m_deps.josekiBook->filePath();
    return path.isEmpty() ? QCoreApplication::translate("GameSession", "保存していない定跡")
                          : QFileInfo(path).fileName();
}

bool LocalGameUiController::startGame(const GameStartPlan& plan, bool beginSeries)
{
    if (!m_deps.reset->prepareGameStart(plan.preparation)) {
        qCWarning(lcApp) << "startGame: the start node no longer exists";
        return false;
    }
    if (plan.flipBoard) m_deps.appearance->flipBoard();
    if (beginSeries) m_deps.consecutive->beginSeries(plan);

    const bool continuesRecord = m_deps.liveSession->isActive() && m_deps.liveSession->anchorPly() > 0;
    m_deps.recordSession->beginMatchRecord(plan.options.players, plan.options.time.rules,
                                           continuesRecord, plan.options.autoSave);

    m_deps.match->start(plan.options);
    m_deps.timePresenter->showClock();
    discardInterruptedGame();

    m_deps.match->beginPlay();
    return true;
}

void LocalGameUiController::startNextGame(const GameStartPlan& plan)
{
    startGame(plan, /*beginSeries=*/false);
}

// ============================================================
// 待った・新規・終局・中断と再開
// ============================================================

void LocalGameUiController::undoTwoMoves()
{
    (void)m_deps.match->undoTwoPlies();
}

void LocalGameUiController::abandonLocalGame()
{
    m_deps.consecutive->reset();
    discardInterruptedGame();
}

void LocalGameUiController::onGameEnded(const MatchCoordinator::GameEndInfo& info)
{
    qCDebug(lcApp).nospace() << "onGameEnded cause=" << static_cast<int>(info.cause) << " loser=" << info.loser;
    if (info.cause == MatchCoordinator::Cause::BreakOff) m_deps.consecutive->reset();
}

bool LocalGameUiController::seriesContinues() const
{
    return m_deps.match->players().engineVsEngine() && m_deps.consecutive->shouldStartNextGame();
}

void LocalGameUiController::showGameOverMessage(const QString& title, const QString& message)
{
    QWidget* parent = m_deps.shogiView ? m_deps.shogiView->window() : nullptr;
    NotificationPresenter::replaceInformation(
        m_gameOverNotice, parent, title, message,
        seriesContinues() ? NotificationPresenter::Wait::No : NotificationPresenter::Wait::UntilClosed);
}

void LocalGameUiController::onGameEndProcessed(const MatchCoordinator::GameEndInfo& info)
{
    if (info.cause == MatchCoordinator::Cause::BreakOff) return;
    if (seriesContinues()) {
        qCDebug(lcApp) << "EvE game ended, starting next consecutive game...";
        m_deps.consecutive->startNextGame();
    }
}

void LocalGameUiController::onGameInterrupted()
{
    const KifuBranchNode* node = m_deps.navState->currentNode();
    if (!m_deps.match->interruptedGame() || !node || !node->isTerminal()) return;
    m_deps.match->attachInterruptedRecord(node->nodeId());
}

void LocalGameUiController::discardInterruptedGame()
{
    if (!m_deps.match->canResumeInterruptedGame()) return;
    m_deps.match->discardInterruptedGame();
}

void LocalGameUiController::resumeInterruptedGame()
{
    if (!m_deps.match->canResumeInterruptedGame()) return;
    KifuBranchTree* tree = m_deps.navState->tree();
    KifuBranchNode* terminal = tree->nodeAt(m_deps.match->interruptedGame()->terminalNodeId);
    if (!terminal || !terminal->isTerminal() || !terminal->parent()) {
        discardInterruptedGame();
        return;
    }
    KifuBranchNode* node = terminal->parent();
    m_deps.match->attachInterruptedRecord(-1);

    m_deps.navState->resetToNode(node);
    m_deps.liveSession->discard();
    tree->removeLeaf(terminal);
    m_deps.liveSession->startFromNode(node);

    m_deps.document->clearMatchEnd();
    if (!m_deps.match->resumeInterruptedGame()) {
        m_deps.liveSession->discard();
        return;
    }
    m_deps.match->beginPlay();
}
