/// @file localgameuicontroller.cpp
/// @brief ローカル対局の画面操作コントローラの実装

#include "localgameuicontroller.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QMessageBox>

#include "consecutivegameseries.h"
#include "dialogutils.h"
#include "enginestrengthpreset.h"
#include "gameresultpanel.h"
#include "gameresultpresenter.h"
#include "gamesettings.h"
#include "handicaps.h"
#include "josekibooksession.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "kifunavigationstate.h"
#include "localgameresulttext.h"
#include "logcategories.h"
#include "matchending.h"
#include "mainwindowappearancecontroller.h"
#include "matchrecordsession.h"
#include "notificationpresenter.h"
#include "shogiview.h"
#include "startgamedialog.h"
#include "strengthadvisor.h"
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
    Q_ASSERT(m_deps.match && m_deps.recordSession && m_deps.consecutive && m_deps.navState
             && m_deps.document && m_deps.timePresenter && m_deps.kifuFileController && m_deps.shogiView && m_deps.appearance
             && m_deps.result);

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

void LocalGameUiController::startGameFromCurrentPositionWithShidare(Turn humanSide, QWidget* dialogParent)
{
    openStartGameDialog(humanSide, dialogParent);
}

void LocalGameUiController::openStartGameDialog(std::optional<Turn> presetShidareHumanSide, QWidget* dialogParent)
{
    QWidget* const mainWindow = m_deps.shogiView ? m_deps.shogiView->window() : nullptr;
    const bool hasEditedStart = isEditedStart(recordStartSfen());

    StartGameDialog dlg(dialogParent ? dialogParent : mainWindow);
    if (presetShidareHumanSide) {
        dlg.presetHumanVsBuiltinShidare(*presetShidareHumanSide);
    } else if (hasEditedStart) {
        dlg.forceCurrentPositionSelection();
    }
    dlg.setJosekiBookName(josekiBookName());
    if (dlg.exec() != QDialog::Accepted) return;
    // この後の確認・知らせは本体に出て、対局は本体の盤で指す。別のウィンドウから始めたら、本体を手前に出す
    if (dialogParent) DialogUtils::bringToFront(mainWindow);

    GameStartRequest request;
    request.dialogData = dlg.data();
    request.recordLine = m_deps.navState->currentRecordLine();
    request.startNodeId = m_deps.navState->currentNode() ? m_deps.navState->currentNode()->nodeId() : -1;
    (void)startRequested(std::move(request));
}

bool LocalGameUiController::startRequested(GameStartRequest request)
{
    if (!request.dialogData.startsFromCurrentPosition() && !m_deps.kifuFileController->confirmDiscardUnsaved())
        return false;
    request.bottomSide = m_deps.shogiView->flipMode() ? Turn::White : Turn::Black;

    QString error;
    std::optional<GameStartPlan> plan = GameStartOptionsBuilder::plan(request, &error);
    if (!plan) {
        if (!error.isEmpty()) {
            NotificationPresenter::warning(m_deps.shogiView ? m_deps.shogiView->window() : nullptr,
                                           QCoreApplication::translate("LocalGameUiController", "対局開始"), error);
        }
        return false;
    }
    if (m_deps.josekiBook && plan->options.usesJoseki()) {
        plan->options.josekiBook = m_deps.josekiBook->snapshot();
    }
    if (!startGame(*plan, /*beginSeries=*/true)) return false;
    m_lastRequest = std::move(request);
    return true;
}

void LocalGameUiController::rematch()
{
    if (!m_lastRequest || !m_deps.match->isGameOver()) return;
    (void)startRequested(*m_lastRequest);
}

void LocalGameUiController::playSuggestedStrength()
{
    const int engine = soleEngineIndex();
    if (engine < 0 || m_suggestedStrength.isEmpty() || !m_deps.match->isGameOver()) return;
    GameStartRequest request = *m_lastRequest;
    request.dialogData.players.at(static_cast<size_t>(engine)).strengthPreset = m_suggestedStrength;
    if (!startRequested(std::move(request))) return;
    // 次の対局開始画面も、この強さから始める
    (engine == 0 ? GameSettings::StartGame::player1 : GameSettings::StartGame::player2)
        .strengthPreset.set(m_lastRequest->dialogData.players.at(static_cast<size_t>(engine)).strengthPreset);
}

int LocalGameUiController::soleEngineIndex() const
{
    if (!m_lastRequest) return -1;
    const auto& players = m_lastRequest->dialogData.players;
    if (players[0].isEngine() == players[1].isEngine()) return -1;
    return players[0].isEngine() ? 0 : 1;
}

QString LocalGameUiController::josekiBookName() const
{
    if (!m_deps.josekiBook || m_deps.josekiBook->isEmpty()) return QString();
    const QString path = m_deps.josekiBook->filePath();
    return path.isEmpty() ? QCoreApplication::translate("LocalGameUiController", "保存していない定跡")
                          : QFileInfo(path).fileName();
}

bool LocalGameUiController::startGame(const GameStartPlan& plan, bool beginSeries)
{
    MatchRecordStart record;
    record.players = plan.options.players;
    record.timeControl = plan.options.time.rules;
    record.autoSave = plan.options.autoSave;
    if (!m_deps.recordSession->beginRecordFrom(plan.preparation, record)) {
        qCWarning(lcApp) << "startGame: the start node no longer exists";
        return false;
    }
    m_deps.result->clear();
    if (plan.flipBoard) m_deps.appearance->flipBoard();
    if (beginSeries) m_deps.consecutive->beginSeries(plan);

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

void LocalGameUiController::updateStrengthSuggestion(const MatchCoordinator::GameEndInfo& info)
{
    m_suggestedStrength.clear();
    const int engine = soleEngineIndex();
    if (engine < 0 || MatchEnding::isDraw(info.cause)) return;
    const StartGameDialogData& data = m_lastRequest->dialogData;
    const PlayerChoice& choice = data.players.at(static_cast<size_t>(engine));
    const EngineStrengthPreset::Capability cap = EngineStrengthPreset::inspectEngine(choice.engine.name);
    if (!EngineStrengthPreset::parseDanKyuValue(choice.strengthPreset, cap)) return;

    const bool humanWon = (info.loser == Turn::Black) == (engine == 0);
    const bool counted = data.startingHandicap == &Handicaps::kAll[0]
        && m_deps.navState->currentRecordLine().moveCount() >= StrengthAdvisor::kMinimumPlies;
    m_suggestedStrength = StrengthAdvisor::adviseAfterGame(choice.strengthPreset, humanWon, counted, cap);
}

void LocalGameUiController::presentResult(const MatchCoordinator::GameEndInfo& info)
{
    GameResultContent content = LocalGameResultText::content(
        info, m_deps.match->players(), m_deps.navState->currentRecordLine(), m_deps.document->usesHandicapNames());
    content.canRematch = m_lastRequest.has_value() && !seriesContinues();
    if (const int engine = soleEngineIndex(); engine >= 0 && !m_suggestedStrength.isEmpty()) {
        content.suggestion = tr("%1と指す").arg(EngineStrengthPreset::shortLabelForEngine(
            m_suggestedStrength, m_lastRequest->dialogData.players.at(static_cast<size_t>(engine)).engine.name));
    }
    if (m_deps.result->present(content)) return;
    showGameOverMessage(tr("対局終了"), m_deps.match->resultMessage(info));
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
    updateStrengthSuggestion(info);
    presentResult(info);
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
    const int terminalNodeId = m_deps.match->interruptedGame()->terminalNodeId;
    // 中断の行を消す知らせ（discardInterruptedGame）で捨てられないように、先に棋譜との結び付けを外す
    m_deps.match->attachInterruptedRecord(-1);
    if (!m_deps.recordSession->resumeRecord(terminalNodeId)) {
        m_deps.match->discardInterruptedGame();
        return;
    }
    if (!m_deps.match->resumeInterruptedGame()) {
        m_deps.recordSession->abandonRecord();
        return;
    }
    m_deps.match->beginPlay();
}
