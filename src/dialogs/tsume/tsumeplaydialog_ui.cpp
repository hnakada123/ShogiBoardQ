/// @file tsumeplaydialog_ui.cpp
/// @brief 詰将棋対局ダイアログの UI 構築

#include "tsumeplaydialog.h"

#include "applicationfonts.h"
#include "boardicon.h"
#include "boardinteractioncontroller.h"
#include "boardviewerwidget.h"
#include "dialogfontscale.h"
#include "fontsizehelper.h"
#include "movefont.h"
#include "promotedialog.h"
#include "pvmovestrip.h"
#include "shogiview.h"
#include "tsumehintcontrol.h"
#include "tsumeplaycoordinator.h"
#include "tsumeshogisettings.h"

#include <QAction>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {
constexpr int kLineSpacing = 4;
constexpr int kLineRows = 3;

void retainSpaceWhenHidden(QWidget* widget)
{
    QSizePolicy policy = widget->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    widget->setSizePolicy(policy);
}
} // namespace

void TsumePlayDialog::buildUi()
{
    auto* layout = new QVBoxLayout(this);
    buildProblemBar(layout);
    buildInfoPanel(layout);
    buildBoardControls(layout);

    m_infoUi.status = new QLabel(this);
    m_infoUi.status->setObjectName(QStringLiteral("tsumeStatus"));
    m_infoUi.status->setTextFormat(Qt::PlainText);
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
    m_problemUi.header->setTextFormat(Qt::PlainText);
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
    ApplicationFonts::useJapaneseFont(strip, MoveFont::usesJapaneseFont());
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
    // 駒の右クリックのメニュー（「この駒の働きを調べる」）は、つまんだ駒を放す右クリックと分けるため、
    // 盤の操作が右クリックを受ける前に見る
    connect(m_view, &ShogiView::rightClicked, this, &TsumePlayDialog::onBoardRightClicked);
    connect(m_view, &ShogiView::rightClicked, m_interaction, &BoardInteractionController::onRightClick);
    m_interaction->setInputRoute(this);

    m_replayUi.mateLine = new QPushButton(tr("詰み手順を見る"), this);
    // 読み筋盤を開くボタンなので、ほかの画面と同じ盤の印を付ける
    m_replayUi.mateLine->setIcon(BoardIcon::forDialogButton());
    m_replayUi.mateLine->setObjectName(QStringLiteral("tsumeShowMateLine"));
    m_replayUi.mateLine->setToolTip(tr("この応手の後の詰みまでの手順を、別のウィンドウの盤で1手ずつ確かめます。"));
    connect(m_replayUi.mateLine, &QPushButton::clicked, this, &TsumePlayDialog::openMateLine);
    addReviewButton(m_replayUi.mateLine, m_viewer->toolbarLayout());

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
    retainSpaceWhenHidden(m_actionUi.search);
    for (auto* button : {m_actionUi.stop, m_actionUi.retry}) {
        button->setAutoDefault(false);
        m_actionUi.search->addWidget(button);
    }
    m_actionUi.search->setVisible(false);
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
    addReviewButton(m_replayUi.copyKifu, buttons);

    m_replayUi.saveKifu = new QPushButton(tr("棋譜を保存…"), this);
    m_replayUi.saveKifu->setObjectName(QStringLiteral("tsumeSaveKifu"));
    m_replayUi.saveKifu->setToolTip(
        tr("同じ棋譜を、詰将棋の画面を閉じずにファイルに保存します。形式は本体の「名前を付けて保存」と同じく、"
           "ファイルの種類（拡張子）で選べます。"));
    connect(m_replayUi.saveKifu, &QPushButton::clicked, this, &TsumePlayDialog::saveKifu);
    addReviewButton(m_replayUi.saveKifu, buttons);

    auto* close = new QPushButton(tr("一覧に戻る"), this);
    close->setObjectName(QStringLiteral("tsumeBackToCollection"));
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    // 盤上の文字・対局者名は ShogiView がマスの大きさに合わせて調整するので対象外にする
    DialogFontScale::exclude(m_view);
    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = TsumeshogiSettings::playDialogSize;
    auto* fontScale = setupFontScale(TsumeshogiSettings::tsumePlayFontSize, fontOptions);
    connect(fontScale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &TsumePlayDialog::fitInfoToFont);
}

void TsumePlayDialog::addReviewButton(QPushButton* button, QHBoxLayout* row)
{
    button->setAutoDefault(false);
    button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    retainSpaceWhenHidden(button);
    button->setVisible(false);
    row->addWidget(button);
}

void TsumePlayDialog::fitInfoToFont()
{
    const QFontMetrics metrics(font());
    m_infoUi.stack->setFixedHeight(m_infoUi.lineStatus->sizeHint().height() + kLineSpacing
                                   + m_infoUi.line->heightForRows(kLineRows));
    m_infoUi.status->setMinimumHeight(std::max(45, metrics.lineSpacing() * 3));
}
