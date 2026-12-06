/// @file tsumeplaydialog.cpp
/// @brief 詰将棋対局ダイアログの実装

#include "tsumeplaydialog.h"

#include "applicationfonts.h"
#include "boardinteractioncontroller.h"
#include "boardviewerwidget.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "fontsizehelper.h"
#include "kifupresentation.h"
#include "kifusavedialogs.h"
#include "promotedialog.h"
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
#include "tsumeplaycoordinator.h"
#include "tsumereplylistwindow.h"
#include "tsumereplysurvey.h"
#include "tsumeshogisettings.h"
#include "usimove.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <limits>

namespace {
constexpr int kLineSpacing = 4;
constexpr int kLineRows = 3;
} // namespace

TsumePlayDialog::TsumePlayDialog(QWidget* parent)
    : TsumePlayDialog(nullptr, parent)
{
}

TsumePlayDialog::TsumePlayDialog(TsumeAnalysisService* sharedService, QWidget* parent)
    : QDialog(parent)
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

void TsumePlayDialog::buildUi()
{
    auto* layout = new QVBoxLayout(this);
    buildProblemBar(layout);
    buildInfoPanel(layout);
    buildBoardControls(layout);

    m_infoUi.status = new QLabel(this);
    m_infoUi.status->setObjectName(QStringLiteral("tsumeStatus"));
    m_infoUi.status->setWordWrap(true);
    m_infoUi.status->setMinimumHeight(45);
    layout->addWidget(m_infoUi.status);

    buildActionControls(layout);
    buildBottomBar(layout);
    fitInfoToFont();
}

void TsumePlayDialog::buildProblemBar(QVBoxLayout* layout)
{
    auto* controls = new QHBoxLayout;
    m_problemUi.header = new QLabel(this);
    m_problemUi.header->setObjectName(QStringLiteral("tsumeHeader"));
    m_problemUi.header->setWordWrap(true);
    controls->addWidget(m_problemUi.header, 1);

    m_problemUi.previous = new QPushButton(tr("前の問題"), this);
    m_problemUi.next = new QPushButton(tr("次の問題"), this);
    m_problemUi.previous->setObjectName(QStringLiteral("tsumePreviousProblem"));
    m_problemUi.next->setObjectName(QStringLiteral("tsumeNextProblem"));
    connect(m_problemUi.previous, &QPushButton::clicked, this, &TsumePlayDialog::previousProblemRequested);
    connect(m_problemUi.next, &QPushButton::clicked, this, &TsumePlayDialog::nextProblemRequested);
    for (auto* button : {m_problemUi.previous, m_problemUi.next}) {
        button->setAutoDefault(false);
        button->setEnabled(false);
        controls->addWidget(button);
    }

    controls->addSpacing(12);
    controls->addWidget(new QLabel(tr("判定時間:"), this));
    m_problemUi.timeout = new QSpinBox(this);
    m_problemUi.timeout->setObjectName(QStringLiteral("tsumeTimeLimit"));
    m_problemUi.timeout->setRange(TsumeshogiSettings::CollectionPreferences::kMinTimeoutSec,
                                  TsumeshogiSettings::CollectionPreferences::kMaxTimeoutSec);
    m_problemUi.timeout->setSuffix(tr(" 秒"));
    connect(m_problemUi.timeout, &QSpinBox::valueChanged, this, &TsumePlayDialog::updateTimeLimit);
    controls->addWidget(m_problemUi.timeout);
    layout->addLayout(controls);

    m_problemUi.history = new QLabel(this);
    m_problemUi.history->setTextFormat(Qt::PlainText);  // データベースのエラー文が入る
    m_problemUi.history->setWordWrap(true);
    layout->addWidget(m_problemUi.history);
}

void TsumePlayDialog::buildInfoPanel(QVBoxLayout* layout)
{
    auto* instructions = new QLabel(tr("王手を続け、表示された手数以内に詰ませてください。別解も判定します。"), this);
    instructions->setWordWrap(true);
    m_infoUi.stack = new QStackedWidget(this);
    m_infoUi.stack->setObjectName(QStringLiteral("tsumeInformation"));
    m_infoUi.stack->addWidget(instructions);

    auto* linePage = new QWidget(this);
    auto* lineLayout = new QVBoxLayout(linePage);
    lineLayout->setContentsMargins(0, 0, 0, 0);
    lineLayout->setSpacing(kLineSpacing);

    m_infoUi.lineStatus = new QLabel(tr("正解手順:"), this);
    m_infoUi.lineStatus->setObjectName(QStringLiteral("tsumeSolutionStatus"));
    lineLayout->addWidget(m_infoUi.lineStatus);

    m_infoUi.line = new PvMoveStripArea(this);
    m_infoUi.line->setObjectName(QStringLiteral("tsumeSolutionMoves"));
    m_infoUi.line->setAccessibleName(tr("手順"));
    PvMoveStrip* strip = m_infoUi.line->strip();
    ApplicationFonts::useJapaneseFont(strip,
                                      KifuPresentation::options().notation == KifuPresentation::Notation::Japanese);
    connect(strip, &PvMoveStrip::positionRequested, this, &TsumePlayDialog::seekReplay);

    m_infoUi.copyLine = new QAction(tr("正解手順をコピー"), this);
    m_infoUi.copyLine->setObjectName(QStringLiteral("tsumeCopySolution"));
    connect(m_infoUi.copyLine, &QAction::triggered, this, &TsumePlayDialog::copyLine);
    strip->addAction(m_infoUi.copyLine);
    strip->setContextMenuPolicy(Qt::ActionsContextMenu);

    lineLayout->addWidget(m_infoUi.line, 1);
    m_infoUi.stack->addWidget(linePage);
    layout->addWidget(m_infoUi.stack);
}

void TsumePlayDialog::buildBoardControls(QVBoxLayout* layout)
{
    m_viewer = new BoardViewerWidget(BoardViewerWidget::ZoomToolbar | BoardViewerWidget::FitWindowOnZoom,
                                     BoardViewerWidget::ButtonLabels::Symbols, m_board, this);
    m_view = m_viewer->view();
    m_view->setObjectName(QStringLiteral("tsumeBoard"));

    m_viewer->reduceButton()->setObjectName(QStringLiteral("tsumeReduceBoard"));
    m_viewer->enlargeButton()->setObjectName(QStringLiteral("tsumeEnlargeBoard"));
    m_viewer->flipButton()->setObjectName(QStringLiteral("tsumeFlipBoard"));
    connect(m_viewer, &BoardViewerWidget::boardTransformed, this, &TsumePlayDialog::cancelBoardSelection);
    connect(m_viewer, &BoardViewerWidget::flipToggled, this, &TsumePlayDialog::onFlipToggled);

    m_interaction = new BoardInteractionController(m_view, m_board, std::bind(&PromoteDialog::ask, this), this);
    connect(m_view, &ShogiView::clicked, m_interaction, &BoardInteractionController::onLeftClick);
    connect(m_view, &ShogiView::rightClicked, m_interaction, &BoardInteractionController::onRightClick);
    m_interaction->setInputRoute(this);

    m_replayUi.mateLine = new QPushButton(tr("詰み手順を見る"), this);
    m_replayUi.mateLine->setObjectName(QStringLiteral("tsumeShowMateLine"));
    m_replayUi.mateLine->setToolTip(tr("この応手の後の詰みまでの手順を、別のウィンドウの盤で1手ずつ確かめます。"));
    connect(m_replayUi.mateLine, &QPushButton::clicked, this, &TsumePlayDialog::openMateLine);
    m_replayUi.mateLineSlot = addReviewSlot(m_replayUi.mateLine, &m_replayUi.mateLineIdle, m_viewer->toolbarLayout());

    m_replayUi.replyList = new QPushButton(tr("応手の一覧"), this);
    m_replayUi.replyList->setObjectName(QStringLiteral("tsumeReplyList"));
    m_replayUi.replyList->setToolTip(tr("玉方が指せる応手をすべて並べ、それぞれの後の詰みまでの手数を別のウィンドウに出します。"));
    m_replayUi.replyList->setAutoDefault(false);
    connect(m_replayUi.replyList, &QPushButton::clicked, this, &TsumePlayDialog::openReplyList);

    // 再生中は「応手の一覧」、対局中は同じ場所で「ヒント」「ヒント解除」を切り替える
    m_replayUi.replyListSlot = new QStackedWidget(this);
    m_replayUi.replyListSlot->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_replayUi.replyListSlot->addWidget(m_replayUi.replyList);
    m_hintControl = new TsumeHintControl(this);
    m_replayUi.replyListSlot->addWidget(m_hintControl);
    m_viewer->toolbarLayout()->addWidget(m_replayUi.replyListSlot);

    m_replayUi.modeButton = new QStackedWidget(this);
    m_replayUi.modeButton->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_replayUi.showSolution = new QPushButton(tr("正解手順"), this);
    m_replayUi.showSolution->setObjectName(QStringLiteral("tsumeShowSolution"));
    m_replayUi.showSolution->setAutoDefault(false);
    connect(m_replayUi.showSolution, &QPushButton::clicked, this, &TsumePlayDialog::openSolution);
    m_replayUi.modeButton->addWidget(m_replayUi.showSolution);

    m_replayUi.returnToGame = new QPushButton(tr("対局に戻る"), this);
    m_replayUi.returnToGame->setObjectName(QStringLiteral("tsumeReturnToGame"));
    m_replayUi.returnToGame->setAutoDefault(false);
    connect(m_replayUi.returnToGame, &QPushButton::clicked, this, &TsumePlayDialog::returnToGame);
    m_replayUi.modeButton->addWidget(m_replayUi.returnToGame);

    m_viewer->toolbarLayout()->addWidget(m_replayUi.modeButton);
    layout->addWidget(m_viewer, 1);
}

void TsumePlayDialog::buildActionControls(QVBoxLayout* layout)
{
    auto* actions = new QHBoxLayout;
    m_actionUi.stack = new QStackedWidget(this);
    m_actionUi.stack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_actionUi.game = new QWidget(this);
    m_actionUi.game->setObjectName(QStringLiteral("tsumeGameControls"));
    m_actionUi.game->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* gameRow = new QHBoxLayout(m_actionUi.game);
    gameRow->setContentsMargins(0, 0, 0, 0);

    m_actionUi.restart = new QPushButton(tr("最初から解き直す"), this);
    m_actionUi.undo = new QPushButton(tr("一手戻す"), this);
    m_actionUi.examine = new QPushButton(tr("応手を調べる"), this);
    m_actionUi.restart->setObjectName(QStringLiteral("tsumeRestart"));
    m_actionUi.undo->setObjectName(QStringLiteral("tsumeUndo"));
    m_actionUi.examine->setObjectName(QStringLiteral("tsumeExamineReplies"));
    m_actionUi.examine->setToolTip(tr("対局で指した手順を表示します。玉方の手番の局面で、盤で別の応手を指すと、その後の詰み手順を確かめられます。"));
    connect(m_actionUi.restart, &QPushButton::clicked, this, &TsumePlayDialog::selectProblem);
    connect(m_actionUi.undo, &QPushButton::clicked, m_coordinator->session(), &TsumeGameSession::undo);
    connect(m_actionUi.examine, &QPushButton::clicked, this, &TsumePlayDialog::examineReplies);
    for (auto* button : {m_actionUi.restart, m_actionUi.undo, m_actionUi.examine}) {
        button->setAutoDefault(false);
        gameRow->addWidget(button);
    }
    gameRow->addStretch();
    m_actionUi.stack->addWidget(m_actionUi.game);
    buildReplayUi();
    actions->addWidget(m_actionUi.stack, 1);

    m_actionUi.stop = new QPushButton(tr("探索中止"), this);
    m_actionUi.retry = new QPushButton(tr("再判定"), this);
    m_actionUi.stop->setObjectName(QStringLiteral("tsumeStop"));
    m_actionUi.retry->setObjectName(QStringLiteral("tsumeRetry"));
    connect(m_actionUi.stop, &QPushButton::clicked, this, &TsumePlayDialog::stopSearch);
    connect(m_actionUi.retry, &QPushButton::clicked, this, &TsumePlayDialog::retrySearch);

    m_actionUi.search = new QStackedWidget(this);
    m_actionUi.search->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_actionUi.searchIdle = new QWidget(this);
    m_actionUi.search->addWidget(m_actionUi.searchIdle);
    for (auto* button : {m_actionUi.stop, m_actionUi.retry}) {
        button->setAutoDefault(false);
        m_actionUi.search->addWidget(button);
    }
    actions->addWidget(m_actionUi.search);
    layout->addLayout(actions);
}

void TsumePlayDialog::buildReplayUi()
{
    m_replayUi.row = new QWidget(this);
    m_replayUi.row->setObjectName(QStringLiteral("tsumeReplayControls"));
    m_replayUi.row->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* row = new QHBoxLayout(m_replayUi.row);
    row->setContentsMargins(0, 0, 0, 0);

    m_replayUi.first = new QPushButton(tr("開始局面へ"), this);
    m_replayUi.previous = new QPushButton(tr("1手戻る"), this);
    m_replayUi.next = new QPushButton(tr("1手進む"), this);
    m_replayUi.last = new QPushButton(tr("詰み局面へ"), this);
    m_replayUi.first->setObjectName(QStringLiteral("tsumeSolutionFirst"));
    m_replayUi.previous->setObjectName(QStringLiteral("tsumeSolutionPrevious"));
    m_replayUi.next->setObjectName(QStringLiteral("tsumeSolutionNext"));
    m_replayUi.last->setObjectName(QStringLiteral("tsumeSolutionLast"));
    m_replayUi.leaveVariation = new QPushButton(tr("元の手順に戻る"), this);
    m_replayUi.leaveVariation->setObjectName(QStringLiteral("tsumeLeaveVariation"));
    m_replayUi.leaveVariation->setToolTip(tr("別の応手の手順をやめて、分かれる前の局面に戻ります。"));

    connect(m_replayUi.first, &QPushButton::clicked, this, &TsumePlayDialog::replayFirst);
    connect(m_replayUi.previous, &QPushButton::clicked, this, &TsumePlayDialog::replayPrevious);
    connect(m_replayUi.next, &QPushButton::clicked, this, &TsumePlayDialog::replayNext);
    connect(m_replayUi.last, &QPushButton::clicked, this, &TsumePlayDialog::replayLast);
    connect(m_replayUi.leaveVariation, &QPushButton::clicked, this, &TsumePlayDialog::leaveVariation);
    for (auto* button : {m_replayUi.first, m_replayUi.previous, m_replayUi.next, m_replayUi.last,
                         m_replayUi.leaveVariation}) {
        button->setAutoDefault(false);
        row->addWidget(button);
    }
    row->addStretch();
    m_actionUi.stack->addWidget(m_replayUi.row);
}

void TsumePlayDialog::buildBottomBar(QVBoxLayout* layout)
{
    auto* buttons = new QHBoxLayout;
    auto* fontDecrease = new QToolButton(this);
    fontDecrease->setObjectName(QStringLiteral("tsumePlayFontDecrease"));
    auto* fontIncrease = new QToolButton(this);
    fontIncrease->setObjectName(QStringLiteral("tsumePlayFontIncrease"));
    buttons->addWidget(fontDecrease);
    buttons->addWidget(fontIncrease);
    buttons->addStretch();

    m_replayUi.copyKifu = new QPushButton(tr("棋譜をコピー"), this);
    m_replayUi.copyKifu->setObjectName(QStringLiteral("tsumeCopyKifu"));
    m_replayUi.copyKifu->setToolTip(
        tr("表示している手順と、この問題で調べた変化を、変化付きの棋譜（KIF 形式）としてコピーします。"
           "本体の「棋譜貼り付け…」で開くと、変化をたどったり検討したりできます。"));
    connect(m_replayUi.copyKifu, &QPushButton::clicked, this, &TsumePlayDialog::copyKifu);
    m_replayUi.copyKifuSlot = addReviewSlot(m_replayUi.copyKifu, &m_replayUi.copyKifuIdle, buttons);

    m_replayUi.saveKifu = new QPushButton(tr("棋譜を保存…"), this);
    m_replayUi.saveKifu->setObjectName(QStringLiteral("tsumeSaveKifu"));
    m_replayUi.saveKifu->setToolTip(
        tr("同じ棋譜を、詰将棋の画面を閉じずにファイルに保存します。形式は本体の「名前を付けて保存」と同じく、"
           "ファイルの種類（拡張子）で選べます。"));
    connect(m_replayUi.saveKifu, &QPushButton::clicked, this, &TsumePlayDialog::saveKifu);
    m_replayUi.saveKifuSlot = addReviewSlot(m_replayUi.saveKifu, &m_replayUi.saveKifuIdle, buttons);

    auto* close = new QPushButton(tr("一覧に戻る"), this);
    close->setObjectName(QStringLiteral("tsumeBackToCollection"));
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    // 盤上の文字・対局者名は ShogiView がマスの大きさに合わせて調整するので対象外にする
    m_view->setProperty("dialogFontScaleExcluded", true);
    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = &TsumeshogiSettings::playDialogSize;
    auto* fontScale = DialogFontScale::install(this, TsumeshogiSettings::tsumePlayFontSize, fontOptions);
    connect(fontScale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &TsumePlayDialog::fitInfoToFont);
}

QStackedWidget* TsumePlayDialog::addReviewSlot(QPushButton* button, QWidget** idle, QHBoxLayout* row)
{
    auto* slot = new QStackedWidget(this);
    slot->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    *idle = new QWidget(this);
    slot->addWidget(*idle);
    button->setAutoDefault(false);
    slot->addWidget(button);
    row->addWidget(slot);
    return slot;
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

void TsumePlayDialog::fitInfoToFont()
{
    const QFontMetrics metrics(font());
    m_infoUi.stack->setFixedHeight(m_infoUi.lineStatus->sizeHint().height() + kLineSpacing
                                   + m_infoUi.line->heightForRows(kLineRows));
    m_infoUi.status->setMinimumHeight(std::max(45, metrics.lineSpacing() * 3));
}

QString TsumePlayDialog::playerName(Turn side) const
{
    const bool attacker = (side == Turn::Black) == m_coordinator->session()->attackerIsBlack();
    return attacker ? tr("あなた") : QStringLiteral("Hayanagi");
}

bool TsumePlayDialog::acceptsInput() const
{
    return m_coordinator->acceptsBoardInput();
}

void TsumePlayDialog::submit(const QPoint& from, const QPoint& to)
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

void TsumePlayDialog::onHintHighlightsChanged(const QList<QPoint>& squares)
{
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Hint, squares);
}

void TsumePlayDialog::updateState()
{
    cancelPendingOutcome();
    if (!acceptsInput()) m_interaction->cancelPendingClick();

    const QString header = m_coordinator->headerText();
    if (!header.isEmpty()) m_problemUi.header->setText(header);
    if (m_coordinator->repository() && !m_coordinator->problem().sfen.isEmpty()) {
        m_problemUi.history->setText(m_coordinator->historyText());
    }
    if (!m_coordinator->reviewing()) {
        m_infoUi.status->setText(m_coordinator->gameStatusText());
    }
    applyControlStates();
    updateReplayInfo();
    surveyReplies();
}

void TsumePlayDialog::showOutcome(TsumeGameSession::Outcome outcome, int /*remaining*/, const QString& message)
{
    cancelPendingOutcome();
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
        if (const QScreen* currentScreen = this->screen()) {
            const QRect frame = frameGeometry();
            const QRect screenRect = currentScreen->availableGeometry();
            const int width = window->width() + frame.width() - this->width();
            int x = frame.right() + 1;
            if (x + width > screenRect.right()) x = frame.left() - width;
            if (x >= screenRect.left()) window->move(x, frame.top());
        }
        m_replyListWindow = window;
    }
    surveyReplies();
    DialogUtils::showWindow(m_replyListWindow);
    m_replyListWindow->raise();
    m_replyListWindow->activateWindow();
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
    m_actionUi.search->setCurrentWidget(controls.stop ? m_actionUi.stop
                                        : controls.retry ? m_actionUi.retry : m_actionUi.searchIdle);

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
    m_replayUi.copyKifuSlot->setCurrentWidget(reviewing ? m_replayUi.copyKifu : m_replayUi.copyKifuIdle);
    m_replayUi.saveKifu->setEnabled(controls.copyKifu);
    m_replayUi.saveKifuSlot->setCurrentWidget(reviewing ? m_replayUi.saveKifu : m_replayUi.saveKifuIdle);
    m_replayUi.mateLineSlot->setCurrentWidget(controls.mateLine ? m_replayUi.mateLine : m_replayUi.mateLineIdle);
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
