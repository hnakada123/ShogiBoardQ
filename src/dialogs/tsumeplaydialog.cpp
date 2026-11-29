#include "tsumeplaydialog.h"
#include "dialogutils.h"
#include "boardinteractioncontroller.h"
#include "dialogfontscale.h"
#include "fontsizehelper.h"
#include "shogiboard.h"
#include "sfenutils.h"
#include "shogiview.h"
#include "boardviewerwidget.h"
#include "tsumeshogisettings.h"
#include "tsumeprogressstore.h"
#include "tsumelinereplay.h"
#include "tsumekifuexport.h"
#include "tsumereplylistwindow.h"
#include "tsumereplysurvey.h"
#include "tsumehintcontrol.h"
#include "pvboarddialog.h"
#include "pvmovestrip.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include "promotedialog.h"
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "applicationfonts.h"
#include "gameinfokeys.h"
#include "kifupresentation.h"
#include "kifusavedialogs.h"
#include "pvtext.h"
#include "sfenvalidator.h"
#include "shogiposition.h"
#include <limits>

namespace {
/// 手順の見出しと手の帯の間
constexpr int kLineSpacing = 4;
/// 手順の手の帯に見せる行数（収まらない行はスクロールする）
constexpr int kLineRows = 3;
} // namespace

TsumePlayDialog::TsumePlayDialog(QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("tsumePlayDialog"));
    setWindowTitle(tr("詰将棋対局"));
    m_outcomeTimer.setSingleShot(true);
    m_outcomeTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_outcomeTimer, &QTimer::timeout, this, &TsumePlayDialog::showPendingOutcome);
    m_session = new TsumeGameSession(this);
    m_replay = new TsumeLineReplay(this);
    m_survey = new TsumeReplySurvey(this);
    m_board = new ShogiBoard(this);
    m_board->setSfen(SfenUtils::hirateSfen());
    buildUi();
    const auto preferences = TsumeshogiSettings::playPreferences();
    // 判定時間は問題一覧の値を setProblem で受け取る（ここでは保存も復元もしない）
    m_problemUi.timeout->setValue(TsumeshogiSettings::CollectionPreferences{}.timeoutSec);
    m_view->setSquareSize(preferences.squareSize);
    m_boardRotated = preferences.boardRotated;
    updateTimeLimit();
    connect(m_session, &TsumeGameSession::positionChanged, this, &TsumePlayDialog::onSessionPositionChanged);
    connect(m_session, &TsumeGameSession::stateChanged, this, &TsumePlayDialog::updateState);
    connect(m_session, &TsumeGameSession::finished, this, &TsumePlayDialog::showOutcome);
    connect(m_session, &TsumeGameSession::moveRejected, this, &TsumePlayDialog::rejectMove);
    connect(m_replay, &TsumeLineReplay::positionChanged, this, &TsumePlayDialog::updatePosition);
    connect(m_replay, &TsumeLineReplay::stateChanged, this, &TsumePlayDialog::updateState);
    connect(m_hintControl, &TsumeHintControl::changed, this, &TsumePlayDialog::updateState);
    updateState();
}

TsumePlayDialog::~TsumePlayDialog()
{
    m_replay->cancel();
    m_survey->cancel();
    m_hintControl->clear();
    m_session->cancel();
    auto preferences = TsumeshogiSettings::playPreferences();
    preferences.squareSize = m_view->squareSize();
    preferences.boardRotated = m_boardRotated;
    TsumeshogiSettings::playPreferences.set(preferences);
    m_interaction->clearAllHighlights();
}

void TsumePlayDialog::done(int result)
{
    cancelPendingOutcome();
    closeReviewWindows();
    m_replay->cancel();
    m_hintControl->clear();
    m_session->cancel();
    QDialog::done(result);
}

void TsumePlayDialog::cancelPendingOutcome()
{
    m_outcomeTimer.stop();
    m_pendingOutcome.clear();
}

void TsumePlayDialog::buildUi()
{
    auto* layout = new QVBoxLayout(this);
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
    m_problemUi.history->setWordWrap(true);
    layout->addWidget(m_problemUi.history);

    auto* instructions = new QLabel(tr("王手を続け、表示された手数以内に詰ませてください。別解も判定します。"), this);
    instructions->setWordWrap(true);
    m_infoUi.stack = new QStackedWidget(this);
    m_infoUi.stack->setObjectName(QStringLiteral("tsumeInformation"));
    m_infoUi.stack->addWidget(instructions);
    // 手順（正解手順・対局の手順・変化）の欄。部品の名前は、正解手順だけを出していたときのまま
    auto* linePage = new QWidget(this);
    auto* lineLayout = new QVBoxLayout(linePage);
    lineLayout->setContentsMargins(0, 0, 0, 0);
    lineLayout->setSpacing(kLineSpacing);
    m_infoUi.lineStatus = new QLabel(tr("正解手順:"), this);
    m_infoUi.lineStatus->setObjectName(QStringLiteral("tsumeSolutionStatus"));
    lineLayout->addWidget(m_infoUi.lineStatus);
    // 手順の手の帯（読み筋盤と同じ）。今の局面の手を塗り、押した手の局面へ移る
    m_infoUi.line = new PvMoveStripArea(this);
    m_infoUi.line->setObjectName(QStringLiteral("tsumeSolutionMoves"));
    m_infoUi.line->setAccessibleName(tr("手順"));
    PvMoveStrip* strip = m_infoUi.line->strip();
    ApplicationFonts::useJapaneseFont(strip, KifuPresentation::options().notation == KifuPresentation::Notation::Japanese);
    connect(strip, &PvMoveStrip::positionRequested, this, &TsumePlayDialog::seekReplay);
    // 語は押す部品で、文字を選べない。手順の文字は右クリックのメニューでコピーする
    m_infoUi.copyLine = new QAction(tr("正解手順をコピー"), this);
    m_infoUi.copyLine->setObjectName(QStringLiteral("tsumeCopySolution"));
    connect(m_infoUi.copyLine, &QAction::triggered, this, &TsumePlayDialog::copyLine);
    strip->addAction(m_infoUi.copyLine);
    strip->setContextMenuPolicy(Qt::ActionsContextMenu);
    lineLayout->addWidget(m_infoUi.line, 1);
    m_infoUi.stack->addWidget(linePage);
    layout->addWidget(m_infoUi.stack);
    buildBoardControls(layout);

    m_infoUi.status = new QLabel(this);
    m_infoUi.status->setObjectName(QStringLiteral("tsumeStatus"));
    m_infoUi.status->setWordWrap(true);
    m_infoUi.status->setMinimumHeight(45);
    layout->addWidget(m_infoUi.status);
    buildActionControls(layout);
    auto* buttons = new QHBoxLayout;
    auto* fontDecrease = new QToolButton(this);
    fontDecrease->setObjectName(QStringLiteral("tsumePlayFontDecrease"));
    auto* fontIncrease = new QToolButton(this);
    fontIncrease->setObjectName(QStringLiteral("tsumePlayFontIncrease"));
    buttons->addWidget(fontDecrease);
    buttons->addWidget(fontIncrease);
    buttons->addStretch();
    // 「棋譜をコピー」は手順を再生している間だけ置く（対局中は手順を見せない）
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

    // 文字の大きさ。盤上の文字・対局者名は ShogiView がマスの大きさに合わせて調整するので対象外にする
    m_view->setProperty("dialogFontScaleExcluded", true);
    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = &TsumeshogiSettings::playDialogSize;
    auto* fontScale = DialogFontScale::install(this, TsumeshogiSettings::tsumePlayFontSize, fontOptions);
    connect(fontScale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &TsumePlayDialog::fitInfoToFont);
    fitInfoToFont();
}

void TsumePlayDialog::setProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                                TsumeProgressStore* store, int timeoutSec)
{
    m_mode = Mode::Playing;
    m_replay->configure(problem.sfen, enginePath, store);
    m_survey->configure(enginePath, store);
    m_hintControl->configure(enginePath, store);
    m_infoUi.line->strip()->setLine({}, {});   // 前の問題の手順
    m_stripRevision = -1;
    m_session->cancel();
    m_problem = problem;
    m_number = number;
    m_store = store;
    m_problemUi.timeout->setValue(timeoutSec);
    m_session->configureEngine(enginePath, store);
    selectProblem();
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

void TsumePlayDialog::buildBoardControls(QVBoxLayout* layout)
{
    // 盤と、縮小・拡大・回転の操作列
    m_viewer = new BoardViewerWidget(BoardViewerWidget::ZoomToolbar | BoardViewerWidget::FitWindowOnZoom,
                                     BoardViewerWidget::ButtonLabels::Symbols, m_board, this);
    m_view = m_viewer->view();
    m_view->setObjectName(QStringLiteral("tsumeBoard"));

    m_viewer->reduceButton()->setObjectName(QStringLiteral("tsumeReduceBoard"));
    m_viewer->enlargeButton()->setObjectName(QStringLiteral("tsumeEnlargeBoard"));
    m_viewer->flipButton()->setObjectName(QStringLiteral("tsumeFlipBoard"));
    connect(m_viewer, &BoardViewerWidget::boardTransformed, this, &TsumePlayDialog::cancelBoardSelection);
    connect(m_viewer, &BoardViewerWidget::flipToggled, this, &TsumePlayDialog::onFlipToggled);
    // 成り・不成の両方が指せる手は、主画面と同じダイアログで尋ねる
    m_interaction = new BoardInteractionController(m_view, m_board, std::bind(&PromoteDialog::ask, this), this);
    connect(m_view, &ShogiView::clicked, m_interaction, &BoardInteractionController::onLeftClick);
    connect(m_view, &ShogiView::rightClicked, m_interaction, &BoardInteractionController::onRightClick);
    m_interaction->setInputRoute(this);

    // 「詰み手順を見る」は別の応手の後に詰む変化を出している間だけ、「応手の一覧」は手順を再生している間だけ置く。
    // 再生の操作欄に置くと英語の画面の最小の幅が広がるので、余白のある盤の上の操作列に置く
    m_replayUi.mateLine = new QPushButton(tr("詰み手順を見る"), this);
    m_replayUi.mateLine->setObjectName(QStringLiteral("tsumeShowMateLine"));
    m_replayUi.mateLine->setToolTip(tr("この応手の後の詰みまでの手順を、別のウィンドウの盤で1手ずつ確かめます。"));
    connect(m_replayUi.mateLine, &QPushButton::clicked, this, &TsumePlayDialog::openMateLine);
    m_replayUi.mateLineSlot = addReviewSlot(m_replayUi.mateLine, &m_replayUi.mateLineIdle, m_viewer->toolbarLayout());
    m_replayUi.replyList = new QPushButton(tr("応手の一覧"), this);
    m_replayUi.replyList->setObjectName(QStringLiteral("tsumeReplyList"));
    m_replayUi.replyList->setToolTip(tr("玉方が指せる応手をすべて並べ、それぞれの後の詰みまでの手数を別のウィンドウに出します。"));
    connect(m_replayUi.replyList, &QPushButton::clicked, this, &TsumePlayDialog::openReplyList);
    m_replayUi.replyListSlot = addReviewSlot(m_replayUi.replyList, &m_replayUi.replyListIdle, m_viewer->toolbarLayout());
    // 対局中は同じ場所（「正解手順」の左）に「ヒント」を置き、駒を光らせている間は「ヒント解除」にする
    m_hintControl = new TsumeHintControl(m_session, m_view, this);
    m_replayUi.replyListSlot->addWidget(m_hintControl);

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

QStackedWidget* TsumePlayDialog::addReviewSlot(QPushButton* button, QWidget** idle, QHBoxLayout* row)
{
    // 出さないときも幅を取っておき、切り替えで操作列の配置を変えない（「探索中止」「再判定」の場所と同じ）
    auto* slot = new QStackedWidget(this);
    slot->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    *idle = new QWidget(this);
    slot->addWidget(*idle);
    button->setAutoDefault(false);
    slot->addWidget(button);
    row->addWidget(slot);
    return slot;
}

void TsumePlayDialog::cancelBoardSelection()
{
    m_interaction->cancelInput();
}

void TsumePlayDialog::applyBoardOrientation()
{
    m_viewer->setFlipped(!m_session->attackerIsBlack() != m_boardRotated);
}

void TsumePlayDialog::onFlipToggled(bool flipped)
{
    // 回転ボタンで変えた向きを、攻め方から見た向きとの違いとして覚える
    m_boardRotated = flipped != !m_session->attackerIsBlack();
}

void TsumePlayDialog::fitInfoToFont()
{
    const QFontMetrics metrics(font());
    // 案内文と手順は同じ領域で切り替える。手順の行数やモードで盤面を動かさない。
    // 高さは、手順の見出しと、手の帯の kLineRows 行
    m_infoUi.stack->setFixedHeight(m_infoUi.lineStatus->sizeHint().height() + kLineSpacing
                                   + m_infoUi.line->heightForRows(kLineRows));
    // 大きい文字でも案内の折返しで盤下の領域が伸縮しないように余裕を確保する。
    m_infoUi.status->setMinimumHeight(std::max(45, metrics.lineSpacing() * 3));
}

void TsumePlayDialog::selectProblem()
{
    if (m_problem.sfen.isEmpty()) return;
    cancelPendingOutcome();
    m_mode = Mode::Playing;
    m_replay->cancel();
    // 前の問題（解き直す前の対局）の変化の詰み手順・応手の一覧は残さない
    closeReviewWindows();
    m_totalPlies = 0;
    m_problemUi.header->setText(tr("第%1問 — 詰み手数を確認しています…").arg(m_number));
    m_interaction->cancelPendingClick();
    m_interaction->clearAllHighlights();
    m_view->endDrag();
    m_session->start(m_problem.sfen);
    applyBoardOrientation();
    m_view->chrome()->card(Turn::Black)->setName(playerName(Turn::Black));
    m_view->chrome()->card(Turn::White)->setName(playerName(Turn::White));
}

QString TsumePlayDialog::playerName(Turn side) const
{
    const bool attacker = (side == Turn::Black) == m_session->attackerIsBlack();
    return attacker ? tr("あなた") : QStringLiteral("Hayanagi");
}

bool TsumePlayDialog::acceptsInput() const
{
    // 対局中は攻め方（自分）の手番、手順の再生中は玉方が応手を選べる局面でだけ盤で指せる
    return reviewing() ? m_replay->canBranch() : m_session->state() == TsumeGameSession::State::Ready;
}

void TsumePlayDialog::submit(const QPoint& from, const QPoint& to)
{
    // ドラッグの表示は盤の操作が終える（成りを尋ねている間は保つ）。
    // クリックを手にする規則と成りの尋ね方は主画面と同じ（BoardInteractionController::moveFromClick）
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    bool accepted = false;
    if (move && reviewing()) {
        // 手順の再生中に指した玉方の応手: 手順の応手なら1手進み、別の応手なら、その後の詰みを確かめる
        // 「応手の一覧」で確かめた応手は、確かめ直さずにその結果を使う
        const QString usi = move->toString();
        const auto known = m_survey->result(m_replay->positionAt(m_replay->currentPly()), usi);
        accepted = m_replay->playReply(usi, timeoutMs(), known) != TsumeLineReplay::Reply::Rejected;
        if (accepted) emit movePlayed();
    } else if (move) {
        accepted = m_session->play(move->toString());
    }
    m_interaction->onMoveApplied(from, to, accepted);
}

void TsumePlayDialog::updatePosition(const QString& sfen, const QString& move)
{
    cancelPendingOutcome();
    m_view->endDrag();
    m_interaction->cancelPendingClick();
    m_board->setSfen(sfen);
    m_interaction->showLastMove(move);
    // 局面・手番・ハイライトは、盤がそれぞれ変わった所だけを描き直すので、全体の描き直しは頼まない
}

void TsumePlayDialog::onSessionPositionChanged(const QString& sfen, const QString& move)
{
    // 指した・応手が来た・戻した・解き直した: ヒントは前の局面のものなので光るのをやめる
    m_hintControl->clear();
    updatePosition(sfen, move);
    // 指し手のない通知は開始・待ったなどの局面の置き換えなので鳴らさない
    if (!move.isEmpty()) emit movePlayed();
}

void TsumePlayDialog::updateState()
{
    cancelPendingOutcome();
    using State = TsumeGameSession::State;
    const auto state = m_session->state();
    if (!acceptsInput()) m_interaction->cancelPendingClick();
    if (!reviewing() && state == State::Ready) {
        if (!m_totalPlies) m_totalPlies = m_session->remainingPlies();
        m_problemUi.header->setText(tr("第%1問 — %2手詰 ／ 玉方: Hayanagi").arg(m_number).arg(m_totalPlies));
        m_infoUi.status->setText(tr("あなたの手番です。残り%1手以内で詰ませてください。").arg(m_session->remainingPlies())
                                 + m_hintControl->statusText());
    }
    else if (state == State::Thinking) m_infoUi.status->setText(tr("詰みと玉方の応手を確認しています…"));
    else if (state == State::Paused) m_infoUi.status->setText(tr("判定を中断しました。判定時間を増やして「再判定」するか、一手戻してください。"));
    if (m_store && !m_problem.sfen.isEmpty()) {
        const auto progress = m_store->progress(TsumeCollection::positionId(m_problem.sfen));
        m_problemUi.history->setText(progress.text());
        if (!m_store->error().isEmpty()) m_problemUi.history->setText(tr("履歴を保存できません: %1").arg(m_store->error()));
    }
    applyControlStates();
    updateReplayInfo();
    surveyReplies();
}

void TsumePlayDialog::showOutcome(TsumeGameSession::Outcome outcome, int remaining)
{
    cancelPendingOutcome();
    QString message;
    using Outcome = TsumeGameSession::Outcome;
    switch (outcome) {
    case Outcome::Solved:
        message = tr("正解です。玉方を詰ませました！");
        updateState();
        break;
    case Outcome::NoMate: message = tr("この応手で詰みを防がれました。王手を続けても詰みません。"); break;
    case Outcome::TooLong: message = tr("この応手により、残り%1手以内では詰みません。一手戻して考え直してください。").arg(remaining); break;
    case Outcome::Inconclusive:
        message = tr("判定が完了していません。不正解とは判定していません。時間を増やして再判定してください。");
        if (!m_session->detail().isEmpty()) message += QLatin1Char('\n') + m_session->detail();
        break;
    case Outcome::InvalidProblem: message = tr("この局面は王手の連続で詰ませられません。別の問題を選んでください。"); break;
    }
    m_infoUi.status->setText(message);
    if (outcome == Outcome::NoMate || outcome == Outcome::TooLong) {
        // 玉方の応手を描いた盤面を1秒間確認できるようにしてから通知する（応手の描き直しは
        // 予約済みで、タイマーが鳴る前にイベントループが描くので、ここで同期描画はしない）。
        m_pendingOutcome = message;
        m_outcomeTimer.start(1000);
        return;
    }
    DialogUtils::information(this, windowTitle(), message);
}

void TsumePlayDialog::showPendingOutcome()
{
    const QString message = m_pendingOutcome;
    m_pendingOutcome.clear();
    if (message.isEmpty() || !isVisible()) return;
    DialogUtils::information(this, windowTitle(), message);
}

void TsumePlayDialog::rejectMove()
{
    m_infoUi.status->setText(tr("王手になる合法手を指してください。二歩・打ち歩詰め・自玉の王手放置はできません。"));
}

void TsumePlayDialog::updateTimeLimit()
{
    m_session->setTimeLimit(timeoutMs());
    m_hintControl->setTimeLimit(timeoutMs());
    // 判定時間を延ばしたら、「応手の一覧」で確かめられなかった応手を確かめ直す
    surveyReplies();
}

// ============================================================
// 手順の再生（正解手順・対局の手順）と、玉方の別の応手
// ============================================================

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
    connect(m_actionUi.undo, &QPushButton::clicked, m_session, &TsumeGameSession::undo);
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
    // 「探索中止」と「再判定」は同時には出ないので、同じ場所で切り替える（どちらも出さないときは空のページ）。
    // 表示切替で操作欄の制約が変わると、余った高さが再配分されて盤面が上下するので、非表示のページも
    // 大きさの計算に含める。2つを横に並べるより狭く済み、再生の操作欄にボタンを足しても幅が収まる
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

bool TsumePlayDialog::canReview() const
{
    return m_totalPlies > 0 && m_session->state() != TsumeGameSession::State::Thinking;
}

void TsumePlayDialog::enterReview()
{
    // 手順の再生ではヒントを出さない（対局に戻っても、前のヒントは出さない）
    m_hintControl->clear();
    if (!reviewing()) m_savedStatus = m_infoUi.status->text();
    m_mode = Mode::Reviewing;
    cancelPendingOutcome();
}

void TsumePlayDialog::openSolution()
{
    if (!canReview()) return;
    enterReview();
    m_replay->showSolution(0, timeoutMs());
    updateState();
}

void TsumePlayDialog::examineReplies()
{
    if (reviewing() || !controlStates().examine) return;
    enterReview();
    m_replay->showGame(m_session->moves());
    updateState();
}

void TsumePlayDialog::seekReplay(int ply)
{
    if (!reviewing()) return;
    cancelPendingOutcome();
    m_replay->seek(ply);
    updateState();
}

void TsumePlayDialog::replayFirst() { seekReplay(0); }
void TsumePlayDialog::replayPrevious() { seekReplay(m_replay->currentPly() - 1); }
void TsumePlayDialog::replayNext() { seekReplay(m_replay->currentPly() + 1); }
void TsumePlayDialog::replayLast() { seekReplay(std::numeric_limits<int>::max()); }

void TsumePlayDialog::leaveVariation()
{
    if (!reviewing()) return;
    m_replay->leaveVariation();
}

void TsumePlayDialog::openMateLine()
{
    const std::optional<TsumeLineReplay::ReplyMate> mate = m_replay->replyMate();
    if (!reviewing() || !mate) return;
    // 応手の後の局面から詰みまでを出し、応手を直前の手として示す（応手の移動先へ指す手は「同」と書く）
    const std::optional<UsiMove> reply = UsiMove::parse(mate->reply);
    auto* window = new PvBoardDialog(PvText::play(mate->sfen, mate->moves, reply ? reply->to : BoardSquare{}), this);
    window->setObjectName(QStringLiteral("tsumeMateLineWindow"));
    window->setWindowTitle(tr("%1 の後の詰み手順").arg(m_lineLabels.value(m_replay->variation()->replyPly + 1)));
    window->setPlayerNames(playerName(Turn::Black), playerName(Turn::White));
    window->setLastMove(mate->reply);
    // 解いている盤と同じ向きと大きさで出す
    window->setFlipMode(m_viewer->isFlipped());
    window->setSquareSize(m_view->squareSize());
    window->setAttribute(Qt::WA_DeleteOnClose);
    // 開くのは1つだけ。前の応手のウィンドウは閉じ、その場所に開く
    if (m_mateLineWindow) {
        window->move(m_mateLineWindow->pos());
        m_mateLineWindow->close();
    }
    m_mateLineWindow = window;
    DialogUtils::showWindow(window);
}

void TsumePlayDialog::openReplyList()
{
    if (!reviewing()) return;
    if (!m_replyListWindow) {
        auto* window = new TsumeReplyListWindow(m_replay, m_survey, this);
        window->setAttribute(Qt::WA_DeleteOnClose);
        connect(window, &TsumeReplyListWindow::replyChosen, this, &TsumePlayDialog::chooseReply);
        // 閉じたら確かめるのをやめる（確かめた結果は覚えておく）
        connect(window, &QDialog::finished, m_survey, &TsumeReplySurvey::cancel);
        // 盤を隠さないよう、解く画面の右（入らなければ左）に置く
        const QRect frame = frameGeometry();
        const QRect screen = this->screen()->availableGeometry();
        const int width = window->width() + frame.width() - this->width();
        int x = frame.right() + 1;
        if (x + width > screen.right()) x = frame.left() - width;
        if (x >= screen.left()) window->move(x, frame.top());
        m_replyListWindow = window;
    }
    surveyReplies();
    DialogUtils::showWindow(m_replyListWindow);
    m_replyListWindow->raise();
    m_replyListWindow->activateWindow();
}

void TsumePlayDialog::chooseReply(int ply, const QString& move)
{
    if (!reviewing()) return;
    // 盤に出している応手の後の局面なら、そのまま（クリックと activated の両方で届いても1回だけ）
    if (m_replay->currentPly() == ply + 1 && m_replay->moves().value(ply) == move) return;
    m_replay->playReplyAt(ply, move, timeoutMs(), m_survey->result(m_replay->positionAt(ply), move));
}

void TsumePlayDialog::surveyReplies()
{
    if (!m_replyListWindow) return;
    const int ply = reviewing() ? m_replay->choicePly() : -1;
    if (ply < 0) m_survey->cancel();
    else m_survey->survey(m_replay->positionAt(ply), timeoutMs(), m_replay->moves().value(ply), m_replay->lineResult(ply));
    m_replyListWindow->refresh();
}

void TsumePlayDialog::closeReviewWindows()
{
    if (m_mateLineWindow) m_mateLineWindow->close();
    if (m_replyListWindow) m_replyListWindow->close();
}

QString TsumePlayDialog::attackerHand(const QString& mateSfen) const
{
    const std::optional<Position> position = Position::fromSfen(mateSfen);
    if (!position) return {};
    return KifuPresentation::hand(*position, m_session->attackerIsBlack() ? Turn::Black : Turn::White);
}

void TsumePlayDialog::copyLine()
{
    if (!reviewing() || !m_replay->available()) return;
    QApplication::clipboard()->setText(KifuPresentation::pv(PvText::play(m_problem.sfen, m_replay->moves())));
}

TsumeKifuExport::Record TsumePlayDialog::examinedRecord() const
{
    // 本譜は表示している元の手順（正解手順か対局の手順）。調べた変化は、応手に結果のコメントを付ける
    QList<TsumeKifuExport::Line> lines{{m_replay->baseMoves(), -1, {}}};
    const QList<TsumeLineReplay::ExaminedLine>& examined = m_replay->examinedLines();
    for (const TsumeLineReplay::ExaminedLine& line : examined) {
        const TsumeLineReplay::Variation& variation = line.variation;
        lines.append({line.moves, variation.replyPly,
                      variation.mate ? tr("この応手の後、あと%1手で詰み").arg(variation.plies) : tr("この応手の後は詰まない")});
    }
    const bool attackerIsBlack = m_session->attackerIsBlack();
    const QList<KifGameInfoItem> info{
        {GameInfoKeys::kTitle, tr("詰将棋 第%1問（%2手詰）").arg(m_number).arg(m_totalPlies)},
        {GameInfoKeys::kBlackPlayer, attackerIsBlack ? tr("攻め方") : tr("玉方")},
        {GameInfoKeys::kWhitePlayer, attackerIsBlack ? tr("玉方") : tr("攻め方")},
    };
    return TsumeKifuExport::Record(m_problem.sfen, lines, info);
}

void TsumePlayDialog::copyKifu()
{
    if (!reviewing() || !m_replay->available()) return;
    QApplication::clipboard()->setText(examinedRecord().lines(KifuFormat::Kif).join(QLatin1Char('\n')));
    m_infoUi.status->setText(tr("棋譜をコピーしました（調べた変化: %1）。詰将棋の画面と問題一覧を閉じてから、"
                                "本体の「編集」→「棋譜貼り付け…」で開けます。").arg(m_replay->examinedLines().size()));
}

void TsumePlayDialog::saveKifu()
{
    if (!reviewing() || !m_replay->available()) return;
    // 保存のダイアログを開いている間に手順の確認が終わって表示が変わっても、押したときの棋譜を保存する
    const TsumeKifuExport::Record record = examinedRecord();
    const qsizetype examined = m_replay->examinedLines().size();
    QString error;
    const QString path = KifuSaveDialogs::saveViaDialog(
        this, std::bind(&TsumeKifuExport::Record::lines, &record, std::placeholders::_1, std::placeholders::_2),
        tr("詰将棋_第%1問_%2手詰").arg(m_number).arg(m_totalPlies) + QStringLiteral(".kifu"),
        std::bind(&TsumeKifuExport::Record::lossIn, &record, std::placeholders::_1), &error);
    if (!error.isEmpty()) DialogUtils::warning(this, tr("棋譜の保存"), error);
    if (path.isEmpty()) return;
    m_infoUi.status->setText(tr("棋譜を保存しました（調べた変化: %1）: %2").arg(examined).arg(QDir::toNativeSeparators(path)));
}

void TsumePlayDialog::returnToGame()
{
    if (!reviewing()) return;
    m_mode = Mode::Playing;
    m_replay->cancel();
    // 対局中は手順を見せない（手順の帯と同じ）
    closeReviewWindows();
    updatePosition(m_session->sfen(), {});
    updateState();
    m_infoUi.status->setText(m_savedStatus);
}

void TsumePlayDialog::stopSearch()
{
    if (reviewing()) m_replay->cancel();
    else m_session->cancel();
}

void TsumePlayDialog::retrySearch()
{
    if (reviewing()) m_replay->retry(timeoutMs());
    else m_session->retry();
}

TsumePlayDialog::ControlStates TsumePlayDialog::controlStates() const
{
    using State = TsumeGameSession::State;
    const State state = m_session->state();
    // 手順を出せるのは、詰み手数が分かり、応手の探索も、正解手順の取得・別の応手の確認もしていないとき
    const bool replayable = canReview() && !m_replay->loading();
    ControlStates controls;
    switch (m_mode) {
    case Mode::Playing: {
        const qsizetype played = m_session->moves().size();
        controls.restart = !m_problem.sfen.isEmpty();
        controls.undo = m_session->canUndo();
        controls.stop = state == State::Thinking;
        controls.retry = state == State::Paused;
        controls.showSolution = replayable;
        // 玉方が応手を選んだ局面が対局の手順にあるとき（1手目の後で判定を保留したときは、その局面で調べられる）
        controls.examine = replayable && (played >= 2 || (played == 1 && state == State::Paused));
        controls.hint = state == State::Ready && m_totalPlies > 0;
        break;
    }
    case Mode::Reviewing: {
        const bool available = replayable && m_replay->available();
        const int ply = m_replay->currentPly();
        controls.stop = m_replay->loading();
        controls.retry = m_replay->canRetry();
        controls.replayBack = available && ply > 0;
        controls.replayForward = available && ply < m_replay->totalPlies();
        controls.leaveVariation = available && m_replay->variation().has_value();
        controls.mateLine = available && m_replay->replyMate().has_value();
        controls.replyList = available;
        controls.copyKifu = available;
        controls.returnToGame = true;
        break;
    }
    }
    return controls;
}

void TsumePlayDialog::applyControlStates()
{
    const ControlStates controls = controlStates();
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
    m_replayUi.replyListSlot->setCurrentWidget(reviewing() ? static_cast<QWidget*>(m_replayUi.replyList) : m_hintControl);
    m_hintControl->setAvailable(controls.hint);
    m_replayUi.copyKifu->setEnabled(controls.copyKifu);
    m_replayUi.copyKifuSlot->setCurrentWidget(reviewing() ? m_replayUi.copyKifu : m_replayUi.copyKifuIdle);
    m_replayUi.saveKifu->setEnabled(controls.copyKifu);
    m_replayUi.saveKifuSlot->setCurrentWidget(reviewing() ? m_replayUi.saveKifu : m_replayUi.saveKifuIdle);
    m_replayUi.mateLineSlot->setCurrentWidget(controls.mateLine ? m_replayUi.mateLine : m_replayUi.mateLineIdle);
    m_replayUi.returnToGame->setEnabled(controls.returnToGame);

    // 非表示ページもサイズ計算に含め、切替前後で操作欄の幅と高さを共有する。
    m_replayUi.modeButton->setCurrentWidget(reviewing() ? m_replayUi.returnToGame : m_replayUi.showSolution);
    m_infoUi.stack->setCurrentIndex(reviewing() ? 1 : 0);
    m_actionUi.stack->setCurrentWidget(reviewing() ? m_replayUi.row : m_actionUi.game);
}

void TsumePlayDialog::updateReplayInfo()
{
    // 手順の帯は、手順を再生している間だけ手を出す（対局中は、画面にない帯からも手順を読めないようにする）
    const bool replaying = reviewing() && m_replay->available();
    if (!replaying) {
        m_infoUi.line->strip()->setLine({}, {});
        m_stripRevision = -1;
        m_lineLabels.clear();
    }
    m_infoUi.copyLine->setEnabled(replaying);
    if (!reviewing()) {
        m_infoUi.lineStatus->setText(tr("正解手順:"));
        return;
    }
    if (!replaying) {
        // 正解手順を取得しているか、取得できなかった
        const bool loading = m_replay->loading();
        m_infoUi.lineStatus->setText(loading ? tr("正解手順を確認中…") : tr("正解手順: 未確認"));
        m_infoUi.status->setText(loading ? tr("正解手順を取得しています。探索中止または対局に戻る操作で中断できます。")
                                         : m_replay->detail());
        return;
    }
    showReplayLine();
    const bool mainSolution = m_replay->base() == TsumeLineReplay::Base::Solution && !m_replay->variation();
    m_infoUi.copyLine->setText(mainSolution ? tr("正解手順をコピー") : tr("表示中の手順をコピー"));
    m_infoUi.lineStatus->setText(replayHeading());
    m_infoUi.status->setText(replayGuide());
}

void TsumePlayDialog::showReplayLine()
{
    PvMoveStrip* strip = m_infoUi.line->strip();
    // 語は、表示中の手順が入れ替わったとき（再生の開始・別の応手・元の手順に戻る）だけ作り直す
    if (m_stripRevision != m_replay->lineRevision()) {
        const PvText line = PvText::play(m_problem.sfen, m_replay->moves());
        m_lineLabels = {tr("開始局面")};
        for (int ply = 1; ply <= line.moveCount(); ++ply) m_lineLabels.append(KifuPresentation::pvMove(line, ply));
        // 元の手順と分かれた手（別の応手）の前に見出しを置く。詰まない応手の手順は、その応手で終わる
        PvMoveStrip::Heading heading;
        QString ending;
        if (const auto& variation = m_replay->variation()) {
            heading = {variation->firstPly + 1, tr("変化")};
            if (!variation->mate) ending = tr("詰みません");
        }
        strip->setLine(m_lineLabels, ending, heading);
        m_stripRevision = m_replay->lineRevision();
    }
    strip->setCurrent(m_replay->currentPly());
}

QString TsumePlayDialog::replayHeading() const
{
    const int ply = m_replay->currentPly();
    const int total = m_replay->totalPlies();
    if (const auto& variation = m_replay->variation()) {
        return tr("変化（%1手目 %2）: %3 / %4手")
            .arg(variation->replyPly + 1).arg(m_lineLabels.value(variation->replyPly + 1)).arg(ply).arg(total);
    }
    return m_replay->base() == TsumeLineReplay::Base::Solution ? tr("正解手順: %1 / %2手").arg(ply).arg(total)
                                                               : tr("対局の手順: %1 / %2手").arg(ply).arg(total);
}

QString TsumePlayDialog::replayGuide() const
{
    if (m_replay->pending() == TsumeLineReplay::Pending::Reply)
        return tr("この応手の後の詰みを確認しています。探索中止または対局に戻る操作で中断できます。");
    // 確かめられなかった応手の知らせ
    if (!m_replay->detail().isEmpty()) return m_replay->detail();
    const bool solution = m_replay->base() == TsumeLineReplay::Base::Solution;
    if (const auto& variation = m_replay->variation()) {
        const QString reply = m_lineLabels.value(variation->replyPly + 1);
        if (!variation->mate) return tr("%1 と応じると詰みません。").arg(reply);
        // 正解手順から分かれた応手は、正解手順の応手（いちばん長く粘る応手）の残りの手数と並べる
        const QStringList& base = m_replay->baseMoves();
        if (solution && variation->replyPly == variation->firstPly && variation->firstPly < base.size()) {
            const PvText baseLine = PvText::play(m_problem.sfen, base);
            const QString baseReply = KifuPresentation::pvMove(baseLine, variation->firstPly + 1);
            const int basePlies = static_cast<int>(base.size()) - variation->firstPly - 1;
            if (basePlies == variation->plies) {
                // 同じ手数で詰む応手は、詰んだときに攻め方に残る持ち駒を並べる（正解手順の応手との違いの手がかり）
                const QString hand = attackerHand(m_replay->positionAt(m_replay->totalPlies()));
                const QString baseHand = attackerHand(SfenValidator::applyUsiMoves(m_problem.sfen, base));
                if (hand == baseHand) {
                    return tr("%1 と応じても、正解手順の %2 と同じく、あと%3手で詰みます。"
                              "詰んだときに攻め方に残る持ち駒も同じ（%4）です。")
                        .arg(reply, baseReply).arg(variation->plies).arg(hand);
                }
                return tr("%1 と応じても、正解手順の %2 と同じく、あと%3手で詰みます。"
                          "詰んだときに攻め方に残る持ち駒は、この変化が %4、正解手順が %5 です。")
                    .arg(reply, baseReply).arg(variation->plies).arg(hand, baseHand);
            }
            return tr("%1 と応じると、あと%2手で詰みます（正解手順の %3 は、あと%4手）。")
                .arg(reply).arg(variation->plies).arg(baseReply).arg(basePlies);
        }
        return tr("%1 と応じると、あと%2手で詰みます。").arg(reply).arg(variation->plies);
    }
    if (m_replay->canBranch())
        return tr("玉方の手番です。盤で別の応手を指すか「応手の一覧」から選ぶと、その後の詰み手順を表示します。");
    return solution ? tr("正解手順の一例を再生中です。「対局に戻る」で元の局面から続けられます。")
                    : tr("対局で指した手順を表示しています。玉方の手番の局面では、盤で別の応手を指せます。");
}
