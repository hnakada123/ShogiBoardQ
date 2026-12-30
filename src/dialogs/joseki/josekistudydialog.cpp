/// @file josekistudydialog.cpp
/// @brief 定跡学習の画面の実装

#include "josekistudydialog.h"

#include "apptheme.h"
#include "dialogfontscale.h"
#include "fontsizehelper.h"
#include "josekisettings.h"
#include "josekistudyboard.h"
#include "josekistudysidepanel.h"
#include "josekistudytopbar.h"
#include "shogiview.h"

#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QPushButton>
#include <QShortcut>
#include <QShowEvent>
#include <QVBoxLayout>
#include <utility>

JosekiStudyDialog::JosekiStudyDialog(QWidget* parent)
    : AppDialog(parent)
    , m_study(new JosekiStudyCoordinator(this))
{
    setObjectName(QStringLiteral("josekiStudyDialog"));
    setWindowTitle(tr("定跡学習"));

    using ReplyMode = JosekiStudySession::ReplySelectionMode;
    m_study->session()->setReplySelectionMode(static_cast<ReplyMode>(JosekiSettings::josekiStudyReplyMode()));
    m_study->setAutoAnalyze(JosekiSettings::josekiStudyAutoAnalyzeDeviation());

    buildUi();
    connectStudy();
    connectParts();
    updateControls();
}

JosekiStudyDialog::~JosekiStudyDialog()
{
    // 進行役は部品より後に破棄されるので、破棄の途中の部品へ知らせないようにする
    m_study->disconnect();
    m_study->stopBackgroundWork();
    if (!m_prefsSaved) savePreferences();
}

// ---- 画面の組み立て ----

void JosekiStudyDialog::buildUi()
{
    m_topBar = new JosekiStudyTopBar(JosekiSettings::josekiStudyReplyMode(), this);
    m_board = new JosekiStudyBoard(m_study, this);
    m_sidePanel = new JosekiStudySidePanel(m_study, this);

    QVBoxLayout* root = contentLayout();
    root->addWidget(m_topBar);
    auto* body = new QHBoxLayout();
    body->setSpacing(12);
    body->addWidget(m_board, 1);
    body->addWidget(m_sidePanel, 0);
    root->addLayout(body, 1);
    buildFooter(root);
    buildShortcuts();
    standardizeAppearance();
    m_sidePanel->fitMetrics(QFontMetrics(font()));
}

void JosekiStudyDialog::buildFooter(QVBoxLayout* root)
{
    auto* footer = new QHBoxLayout();
    auto* btnDecrease = new QPushButton(QStringLiteral("A-"), this);
    auto* btnIncrease = new QPushButton(QStringLiteral("A+"), this);
    btnDecrease->setObjectName(QStringLiteral("josekiStudyFontDecrease"));
    btnIncrease->setObjectName(QStringLiteral("josekiStudyFontIncrease"));

    m_playFromHereBtn = new QPushButton(tr("この局面から対局…"), this);
    m_playFromHereBtn->setObjectName(QStringLiteral("josekiStudyPlayFromHereBtn"));
    m_playFromHereBtn->setToolTip(tr("現在の局面をメイン画面へ移し、対局開始ダイアログを開きます。"));
    AppTheme::setRole(m_playFromHereBtn, AppTheme::Role::SecondaryAction);
    connect(m_playFromHereBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onPlayFromHereClicked);
    m_playFromHereBtn->hide();

    m_considerFromHereBtn = new QPushButton(tr("メイン画面で検討"), this);
    m_considerFromHereBtn->setObjectName(QStringLiteral("josekiStudyConsiderFromHereBtn"));
    m_considerFromHereBtn->setToolTip(tr("現在の局面をメイン画面へ移し、検討タブを表示します。"));
    AppTheme::setRole(m_considerFromHereBtn, AppTheme::Role::SecondaryAction);
    connect(m_considerFromHereBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onConsiderFromHereClicked);
    m_considerFromHereBtn->hide();

    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    footer->addWidget(btnDecrease);
    footer->addWidget(btnIncrease);
    footer->addSpacing(8);
    footer->addWidget(m_playFromHereBtn);
    footer->addWidget(m_considerFromHereBtn);
    footer->addStretch();
    footer->addWidget(buttonBox);
    root->addLayout(footer);

    // ウィンドウは開くたびに盤（保存したマスの大きさ）に合わせるので、ウィンドウの大きさは保存しない
    DialogFontScale::exclude(m_board);
    DialogFontScale::Options fontOpts;
    fontOpts.decrease = btnDecrease;
    fontOpts.increase = btnIncrease;
    if (DialogFontScale* scale = setupFontScale(JosekiSettings::josekiStudyFontSize, fontOpts)) {
        connect(scale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &JosekiStudyDialog::onFontSizeChanged);
    }
}

void JosekiStudyDialog::buildShortcuts()
{
    // 一覧やボタンにフォーカスがあっても手順を送れるように、部品のキー処理より先に受ける
    m_firstKey = new QShortcut(QKeySequence(Qt::Key_Home), this);
    m_prevKey = new QShortcut(QKeySequence(Qt::Key_Left), this);
    m_nextKey = new QShortcut(QKeySequence(Qt::Key_Right), this);
    m_lastKey = new QShortcut(QKeySequence(Qt::Key_End), this);
    connect(m_firstKey, &QShortcut::activated, m_study, &JosekiStudyCoordinator::goFirst);
    connect(m_prevKey, &QShortcut::activated, m_study, &JosekiStudyCoordinator::stepBack);
    connect(m_nextKey, &QShortcut::activated, m_study, &JosekiStudyCoordinator::stepForward);
    connect(m_lastKey, &QShortcut::activated, m_study, &JosekiStudyCoordinator::goLast);
}

void JosekiStudyDialog::connectStudy()
{
    using Study = JosekiStudyCoordinator;
    // 局面・解説・変化の一覧は、盤と右側の部品が進行役の知らせを直接受ける
    connect(m_study, &Study::sourceChanged, this, &JosekiStudyDialog::onSourceChanged);
    connect(m_study, &Study::stateChanged, this, &JosekiStudyDialog::updateControls);
    connect(m_study, &Study::lessonCompleted, this, &JosekiStudyDialog::onLessonCompleted);
}

void JosekiStudyDialog::connectParts()
{
    connect(m_topBar, &JosekiStudyTopBar::lessonSelected, m_study, &JosekiStudyCoordinator::selectLesson);
    connect(m_topBar, &JosekiStudyTopBar::guidedModeRequested, this, &JosekiStudyDialog::onGuidedModeRequested);
    connect(m_topBar, &JosekiStudyTopBar::drillModeRequested, this, &JosekiStudyDialog::onDrillModeRequested);
    connect(m_topBar, &JosekiStudyTopBar::replyModeSelected, this, &JosekiStudyDialog::onReplyModeSelected);

    connect(m_board, &JosekiStudyBoard::movePlayed, this, &JosekiStudyDialog::movePlayed);
    connect(m_board->view(), &ShogiView::fieldSizeChanged, this, &JosekiStudyDialog::savePreferences);

    connect(m_sidePanel, &JosekiStudySidePanel::drillModeRequested, this, &JosekiStudyDialog::onDrillModeRequested);
    connect(m_sidePanel, &JosekiStudySidePanel::nextLessonRequested, this, &JosekiStudyDialog::onNextLessonRequested);
}

// ---- 開始と終了 ----

void JosekiStudyDialog::setCourse(const JosekiCourse& course, const QString& lessonId,
                                  JosekiStudyProgressRepository* progressRepo, const QString& localeCode)
{
    showCourseTitle(course.translate(course.titleKey, localeCode));
    m_topBar->setLessons(course, localeCode);
    m_study->startCourse(course, lessonId, progressRepo, localeCode);
    // レッスンの一覧にフォーカスがあると、↑↓ キーでレッスンが替わってしまう
    m_sidePanel->focusNext();
}

void JosekiStudyDialog::setCustomSource(std::unique_ptr<JosekiStudySource> source,
                                        JosekiStudyProgressRepository* progressRepo,
                                        JosekiStudySession::Mode initialMode, int replyMode)
{
    if (!source) return;
    showCourseTitle(source->courseTitle());
    m_topBar->setOnlyLesson(source->lessonTitle(), source->lessonId());
    if (m_topBar->setReplyMode(replyMode)) {
        m_study->session()->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(replyMode));
    }
    m_study->startBook(std::move(source), progressRepo, initialMode);
}

void JosekiStudyDialog::setReview(const QList<JosekiReview::Item>& items, JosekiStudyProgressRepository* progressRepo)
{
    if (items.isEmpty()) return;
    showCourseTitle(tr("今日の復習"));
    m_study->startDueReview(items, progressRepo);
}

void JosekiStudyDialog::setPracticalDrill(const QList<JosekiReview::Item>& items, const QString& title,
                                          JosekiStudyProgressRepository* progressRepo)
{
    if (items.isEmpty()) return;
    setWindowTitle(tr("実戦やり直しドリル - %1").arg(title));
    m_topBar->setCourseTitle(title);
    m_study->startPracticalDrill(items, progressRepo);
}

void JosekiStudyDialog::showCourseTitle(const QString& title)
{
    setWindowTitle(tr("定跡学習 - %1").arg(title));
    m_topBar->setCourseTitle(title);
}

void JosekiStudyDialog::setMainWindowHandoff(MainWindowHandoff handoff)
{
    m_handoff = std::move(handoff);
    m_playFromHereBtn->setVisible(static_cast<bool>(m_handoff.playFromPosition));
    m_considerFromHereBtn->setVisible(static_cast<bool>(m_handoff.considerPosition));
}

void JosekiStudyDialog::setDeviationEngineOverrideForTesting(const QString& enginePath, int thinkMs)
{
    m_study->setAnalyzerEngine(enginePath, thinkMs);
}

void JosekiStudyDialog::showEvent(QShowEvent* event)
{
    AppDialog::showEvent(event);
    if (!event->spontaneous()) {
        // DialogFontScale による折り返し再計算の後やダイアログ再利用時にも盤全体が収まるよう合わせ直す
        m_board->fitToBoardLater();
    }
}

void JosekiStudyDialog::done(int result)
{
    m_study->stopBackgroundWork();
    savePreferences();
    m_prefsSaved = true;
    QDialog::done(result);
}

void JosekiStudyDialog::savePreferences()
{
    JosekiSettings::josekiStudyBoardSquareSize.set(m_board->view()->squareSize());
    JosekiSettings::josekiStudyReplyMode.set(m_topBar->replyMode());
}

void JosekiStudyDialog::onFontSizeChanged()
{
    m_sidePanel->fitMetrics(QFontMetrics(font()));
    m_board->fitToBoardLater();
}

// ---- 進行の知らせ ----

void JosekiStudyDialog::onSourceChanged()
{
    if (m_study->origin() == JosekiStudyCoordinator::Origin::Course) {
        m_topBar->setCurrentLesson(m_study->lessonIndex());
    } else if (m_study->origin() == JosekiStudyCoordinator::Origin::DueReview
               || m_study->origin() == JosekiStudyCoordinator::Origin::PracticalDrill) {
        // コース・手数をまたいで出題するので、どの局面かを一覧の欄に出す
        const JosekiStudySource& lesson = *m_study->review()->current().lesson;
        m_topBar->setReviewLesson(lesson.courseTitle(), lesson.lessonTitle());
    }
    m_board->faceLearner();
    m_sidePanel->showSource();
    updateControls();
    if (isVisible()) m_board->fitToBoardLater();
}

void JosekiStudyDialog::onLessonCompleted()
{
    m_sidePanel->updateBanner();
    updateControls();
    if (m_study->controlStates().nextQuestion) m_sidePanel->focusNextQuestion();
}

void JosekiStudyDialog::updateControls()
{
    const JosekiStudySession& session = *m_study->session();
    const JosekiStudyCoordinator::ControlStates states = m_study->controlStates();

    m_topBar->showMode(session.mode() == JosekiStudySession::Mode::Guided, m_study->review() != nullptr);
    m_sidePanel->refresh(states.nextLesson ? m_topBar->lessonTitle(m_study->lessonIndex() + 1) : QString());

    m_firstKey->setEnabled(states.first);
    m_lastKey->setEnabled(states.last);
    m_prevKey->setEnabled(states.stepBackKey);
    m_nextKey->setEnabled(states.stepForwardKey);
    m_playFromHereBtn->setEnabled(session.hasSource());
    m_considerFromHereBtn->setEnabled(session.hasSource());
}

// ---- 操作 ----

void JosekiStudyDialog::switchMode(JosekiStudySession::Mode mode)
{
    m_study->setMode(mode);
    updateControls(); // 選んであるモードを押したときも、ボタンの押された状態を戻す
    if (isVisible()) m_board->fitToBoardLater();
}

void JosekiStudyDialog::onGuidedModeRequested() { switchMode(JosekiStudySession::Mode::Guided); }
void JosekiStudyDialog::onDrillModeRequested() { switchMode(JosekiStudySession::Mode::Drill); }

void JosekiStudyDialog::onReplyModeSelected(int mode)
{
    JosekiSettings::josekiStudyReplyMode.set(mode);
    m_study->session()->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(mode));
}

void JosekiStudyDialog::onNextLessonRequested()
{
    m_study->goToNextLesson();
    m_sidePanel->focusNext();
}

void JosekiStudyDialog::onPlayFromHereClicked()
{
    const JosekiStudySession& session = *m_study->session();
    if (!session.hasSource() || !m_handoff.playFromPosition) return;
    if (m_handoff.playFromPosition(session.currentSfen(), session.source()->learnerSide())) {
        emit mainWindowHandoffCompleted();
        accept();
    }
}

void JosekiStudyDialog::onConsiderFromHereClicked()
{
    const JosekiStudySession& session = *m_study->session();
    if (!session.hasSource() || !m_handoff.considerPosition) return;
    if (m_handoff.considerPosition(session.currentSfen())) {
        emit mainWindowHandoffCompleted();
        accept();
    }
}
