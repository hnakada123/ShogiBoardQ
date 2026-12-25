/// @file josekistudydialog.cpp
/// @brief 定跡学習の画面の実装

#include "josekistudydialog.h"

#include "apptheme.h"
#include "boardinteractioncontroller.h"
#include "boardoverlays.h"
#include "boardviewerwidget.h"
#include "dialogfontscale.h"
#include "dialoglayout.h"
#include "enginemovevalidator.h"
#include "fontsizehelper.h"
#include "josekisettings.h"
#include "josekistudypanels.h"
#include "josekistudystatuspresenter.h"
#include "promotedialog.h"
#include "shogiboard.h"
#include "shogiposition.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

using Texts = JosekiStudyStatusPresenter;

namespace {

QColor arrowColorForStyle(JosekiAnnotationStyle style)
{
    switch (style) {
    case JosekiAnnotationStyle::Point:  return QColor(25, 118, 210, 210);
    case JosekiAnnotationStyle::Threat: return QColor(211, 47, 47, 215);
    case JosekiAnnotationStyle::Plan:   return QColor(46, 125, 50, 190);
    }
    return QColor(25, 118, 210, 210);
}

BoardArrow toBoardArrow(const JosekiArrowAnnotation& ann, Turn mover)
{
    BoardArrow arrow;
    if (ann.dropPiece != Piece::None) {
        arrow.dropPiece = (mover == Turn::Black) ? ann.dropPiece : toWhite(ann.dropPiece);
    } else {
        arrow.fromFile = ann.from.file;
        arrow.fromRank = ann.from.rank;
    }
    arrow.toFile = ann.to.file;
    arrow.toRank = ann.to.rank;
    arrow.priority = 0;
    arrow.color = arrowColorForStyle(ann.style);
    arrow.penStyle = (ann.style == JosekiAnnotationStyle::Plan) ? Qt::DashLine : Qt::SolidLine;
    return arrow;
}

} // namespace

JosekiStudyDialog::JosekiStudyDialog(QWidget* parent)
    : AppDialog(parent)
    , m_study(new JosekiStudyCoordinator(this))
{
    setObjectName(QStringLiteral("josekiStudyDialog"));
    setWindowTitle(tr("定跡学習"));

    const int replyMode = JosekiSettings::josekiStudyReplyMode();
    m_study->session()->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(replyMode));
    m_study->setAutoAnalyze(JosekiSettings::josekiStudyAutoAnalyzeDeviation());

    buildUi();
    m_replyModeCombo->setCurrentIndex(replyMode);
    m_drillPanel->setAutoAnalyze(JosekiSettings::josekiStudyAutoAnalyzeDeviation());
    connectStudy();
    connectPanels();
    updateControls();
}

JosekiStudyDialog::~JosekiStudyDialog()
{
    // 進行役は部品より後に破棄されるので、破棄の途中の部品へ知らせないようにする
    m_study->disconnect(this);
    m_study->stopBackgroundWork();
    if (!m_prefsSaved) savePreferences();
}

// ---- 画面の組み立て ----

void JosekiStudyDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();
    root->addWidget(buildTopBar());
    auto* body = new QHBoxLayout();
    body->setSpacing(12);
    body->addWidget(buildBoard(), 1);
    body->addWidget(buildSidePanel(), 0);
    root->addLayout(body, 1);
    buildFooter(root);
    buildShortcuts();
    standardizeAppearance();
    fitSidePanelMetrics();
}

QWidget* JosekiStudyDialog::buildTopBar()
{
    auto* bar = new QWidget(this);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_courseLabel = new QLabel(bar);
    m_courseLabel->setTextFormat(Qt::PlainText);
    QFont bold = m_courseLabel->font();
    bold.setBold(true);
    m_courseLabel->setFont(bold);

    m_lessonCombo = new QComboBox(bar);
    m_lessonCombo->setObjectName(QStringLiteral("josekiStudyLessonCombo"));
    m_lessonCombo->setAccessibleName(tr("レッスン選択"));

    m_guidedBtn = new QPushButton(tr("解説モード"), bar);
    m_guidedBtn->setObjectName(QStringLiteral("josekiStudyGuidedBtn"));
    m_guidedBtn->setCheckable(true);
    m_guidedBtn->setChecked(true);
    AppTheme::setRole(m_guidedBtn, AppTheme::Role::PanelToolPadded);

    m_drillBtn = new QPushButton(tr("ドリルモード"), bar);
    m_drillBtn->setObjectName(QStringLiteral("josekiStudyDrillBtn"));
    m_drillBtn->setCheckable(true);
    AppTheme::setRole(m_drillBtn, AppTheme::Role::PanelToolPadded);

    m_replyModeCombo = new QComboBox(bar);
    m_replyModeCombo->setObjectName(QStringLiteral("josekiStudyReplyModeCombo"));
    m_replyModeCombo->setAccessibleName(tr("相手の応手"));
    m_replyModeCombo->addItems({tr("応手: 本筋"), tr("応手: ランダム"), tr("応手: 未習得優先")});

    row->addWidget(m_courseLabel);
    row->addWidget(m_lessonCombo, 1);
    row->addWidget(m_guidedBtn);
    row->addWidget(m_drillBtn);
    row->addWidget(m_replyModeCombo);
    return bar;
}

QWidget* JosekiStudyDialog::buildBoard()
{
    m_viewer = new BoardViewerWidget(BoardViewerWidget::ZoomToolbar | BoardViewerWidget::ScrollArea
                                         | BoardViewerWidget::FitWindowOnZoom,
                                     BoardViewerWidget::ButtonLabels::Symbols, nullptr, this);
    m_viewer->view()->setObjectName(QStringLiteral("josekiStudyBoardView"));
    m_viewer->view()->setSquareSize(JosekiSettings::josekiStudyBoardSquareSize());
    // 盤の大きさを確定する。ウィンドウは表示時にビューアが盤に合わせて自動調整する
    m_viewer->fitToBoard();
    m_interaction = new BoardInteractionController(
        m_viewer->view(), m_viewer->board(), std::bind(&PromoteDialog::ask, this), this);
    m_interaction->setInputRoute(this);

    connect(m_viewer->view(), &ShogiView::clicked, m_interaction, &BoardInteractionController::onLeftClick);
    connect(m_viewer->view(), &ShogiView::rightClicked, m_interaction, &BoardInteractionController::onRightClick);
    connect(m_viewer->view(), &ShogiView::fieldSizeChanged, this, &JosekiStudyDialog::onBoardSizeChanged);
    connect(m_viewer, &BoardViewerWidget::boardTransformed, this, &JosekiStudyDialog::onBoardTransformed);
    return m_viewer;
}

QWidget* JosekiStudyDialog::buildSidePanel()
{
    m_sidePanel = new QWidget(this);
    m_sidePanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto* layout = new QVBoxLayout(m_sidePanel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    m_goalLabel = DialogUtils::wrappedLabel(QString(), m_sidePanel);
    m_goalLabel->setObjectName(QStringLiteral("josekiStudyGoalLabel"));
    layout->addWidget(m_goalLabel);

    m_bannerFrame = new QFrame(m_sidePanel);
    m_bannerFrame->setObjectName(QStringLiteral("josekiStudyBanner"));
    m_bannerFrame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
    auto* bannerLayout = new QVBoxLayout(m_bannerFrame);
    bannerLayout->setContentsMargins(10, 6, 10, 6);
    m_bannerLabel = DialogUtils::wrappedLabel(QString(), m_bannerFrame);
    m_bannerLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    bannerLayout->addWidget(m_bannerLabel);
    layout->addWidget(m_bannerFrame);

    // 操作ボタンは解説文・反撃手順・変化リストより上に固定配置し、局面送り中に位置が動かないようにする
    m_guidedPanel = new JosekiStudyGuidedPanel(m_sidePanel);
    m_drillPanel = new JosekiStudyDrillPanel(m_sidePanel);
    m_nextStepPanel = new JosekiStudyNextStepPanel(m_sidePanel);
    layout->addWidget(m_guidedPanel);
    layout->addWidget(m_drillPanel);
    layout->addWidget(m_nextStepPanel);

    auto* noteBox = new QFrame(m_sidePanel);
    noteBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    AppTheme::setRole(noteBox, AppTheme::Role::PlainBox);
    auto* noteLayout = new QVBoxLayout(noteBox);
    noteLayout->setContentsMargins(10, 8, 10, 8);
    m_noteLabel = DialogUtils::wrappedLabel(QString(), noteBox);
    m_noteLabel->setObjectName(QStringLiteral("josekiStudyNoteLabel"));
    m_noteLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    noteLayout->addWidget(m_noteLabel);
    layout->addWidget(noteBox);

    m_revealBestBtn = new QPushButton(tr("おすすめの手を見る"), m_sidePanel);
    m_revealBestBtn->setObjectName(QStringLiteral("josekiStudyRevealBestBtn"));
    AppTheme::setRole(m_revealBestBtn, AppTheme::Role::SecondaryAction);
    m_revealBestBtn->hide();
    layout->addWidget(m_revealBestBtn);

    m_refutationBar = new JosekiStudyRefutationBar(m_sidePanel);
    m_variationPanel = new JosekiStudyVariationPanel(m_sidePanel);
    layout->addWidget(m_refutationBar);
    layout->addWidget(m_variationPanel);
    layout->addStretch(1);
    return m_sidePanel;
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
    DialogFontScale::exclude(m_viewer);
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
    connect(m_study, &Study::sourceChanged, this, &JosekiStudyDialog::onSourceChanged);
    connect(m_study, &Study::boardChanged, this, &JosekiStudyDialog::onBoardChanged);
    connect(m_study, &Study::feedbackChanged, this, &JosekiStudyDialog::onFeedbackChanged);
    connect(m_study, &Study::stateChanged, this, &JosekiStudyDialog::onStateChanged);
    connect(m_study, &Study::lessonCompleted, this, &JosekiStudyDialog::onLessonCompleted);
    connect(m_study, &Study::analysisStarted, this, &JosekiStudyDialog::onAnalysisStarted);
    connect(m_study, &Study::analysisReady, this, &JosekiStudyDialog::onAnalysisReady);
    connect(m_study, &Study::analysisFailed, this, &JosekiStudyDialog::onAnalysisFailed);
    connect(m_study->session(), &JosekiStudySession::guidedLineChanged, this, &JosekiStudyDialog::rebuildMoveStrip);
}

void JosekiStudyDialog::connectPanels()
{
    using Study = JosekiStudyCoordinator;
    connect(m_lessonCombo, &QComboBox::currentIndexChanged, m_study, &Study::selectLesson);
    connect(m_guidedBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGuidedModeClicked);
    connect(m_drillBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onDrillModeClicked);
    connect(m_replyModeCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyDialog::onReplyModeChanged);

    connect(m_guidedPanel, &JosekiStudyGuidedPanel::positionRequested, m_study, &Study::seekPly);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::firstRequested, m_study, &Study::goFirst);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::previousRequested, m_study, &Study::goPrevious);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::nextRequested, m_study, &Study::goNext);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::lastRequested, m_study, &Study::goLast);

    connect(m_drillPanel, &JosekiStudyDrillPanel::hintRequested, m_study->session(), &JosekiStudySession::requestHint);
    connect(m_drillPanel, &JosekiStudyDrillPanel::restartRequested, m_study, &Study::restart);
    connect(m_drillPanel, &JosekiStudyDrillPanel::analyzeRequested, m_study, &Study::analyzeOffBookMove);
    connect(m_drillPanel, &JosekiStudyDrillPanel::autoAnalyzeToggled, this, &JosekiStudyDialog::onAutoAnalyzeToggled);

    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::nextQuestionRequested, m_study, &Study::goToNextQuestion);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::retryMissedRequested, m_study, &Study::retryMissed);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::leaveReviewRequested, m_study, &Study::leaveReview);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::startDrillRequested, this, &JosekiStudyDialog::onDrillModeClicked);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::nextLessonRequested, this, &JosekiStudyDialog::onNextLessonRequested);

    connect(m_revealBestBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRevealBestClicked);
    connect(m_refutationBar, &JosekiStudyRefutationBar::playRequested, m_study, &Study::playRefutation);
    connect(m_refutationBar, &JosekiStudyRefutationBar::backRequested, m_study, &Study::refutationBack);
    connect(m_refutationBar, &JosekiStudyRefutationBar::forwardRequested, m_study, &Study::refutationForward);
    connect(m_refutationBar, &JosekiStudyRefutationBar::leaveRequested, m_study, &Study::leaveRefutation);
    connect(m_variationPanel, &JosekiStudyVariationPanel::variationRequested, m_study, &Study::enterDetour);
    connect(m_variationPanel, &JosekiStudyVariationPanel::leaveRequested, m_study, &Study::leaveDetour);
}

void JosekiStudyDialog::fitSidePanelMetrics()
{
    const QFontMetrics metrics(font());
    m_bannerLabel->setMinimumHeight(metrics.lineSpacing() * 2);
    m_noteLabel->setMinimumHeight(qMax(64, metrics.lineSpacing() * 3));
    m_guidedPanel->fitMetrics();
    const int width = std::max({320, m_guidedPanel->buttonsWidth(), m_drillPanel->buttonsWidth(),
                                m_refutationBar->buttonsWidth()});
    m_sidePanel->setMinimumWidth(width);
    m_sidePanel->setMaximumWidth(qMax(380, width));
}

// ---- 開始と終了 ----

void JosekiStudyDialog::setCourse(const JosekiCourse& course, const QString& lessonId,
                                  JosekiStudyProgressRepository* progressRepo, const QString& localeCode)
{
    showCourseTitle(course.translate(course.titleKey, localeCode));
    {
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        for (const JosekiLesson& lesson : course.lessons) {
            m_lessonCombo->addItem(course.translate(lesson.titleKey, localeCode), lesson.id);
        }
        m_lessonCombo->setEnabled(true);
    }
    m_study->startCourse(course, lessonId, progressRepo, localeCode);
    // レッスンの一覧にフォーカスがあると、↑↓ キーでレッスンが替わってしまう
    m_guidedPanel->focusNext();
}

void JosekiStudyDialog::setCustomSource(std::unique_ptr<JosekiStudySource> source,
                                        JosekiStudyProgressRepository* progressRepo,
                                        JosekiStudySession::Mode initialMode, int replyMode)
{
    if (!source) return;
    showCourseTitle(source->courseTitle());
    {
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        m_lessonCombo->addItem(source->lessonTitle(), source->lessonId());
        m_lessonCombo->setEnabled(false);
    }
    if (replyMode >= 0 && replyMode < m_replyModeCombo->count()) {
        const QSignalBlocker blocker(m_replyModeCombo);
        m_replyModeCombo->setCurrentIndex(replyMode);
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

void JosekiStudyDialog::showCourseTitle(const QString& title)
{
    setWindowTitle(tr("定跡学習 - %1").arg(title));
    m_courseLabel->setText(title);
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
        m_viewer->fitToBoardLater();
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
    JosekiSettings::josekiStudyBoardSquareSize.set(m_viewer->view()->squareSize());
    JosekiSettings::josekiStudyReplyMode.set(m_replyModeCombo->currentIndex());
}

// ---- 盤の操作 ----

bool JosekiStudyDialog::acceptsInput() const
{
    return m_study->acceptsBoardInput();
}

void JosekiStudyDialog::submit(const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    m_interaction->onMoveApplied(from, to, move && m_study->submitMove(*move));
}

void JosekiStudyDialog::onBoardTransformed() { m_interaction->cancelInput(); }
void JosekiStudyDialog::onBoardSizeChanged() { savePreferences(); }

void JosekiStudyDialog::onFontSizeChanged()
{
    fitSidePanelMetrics();
    m_viewer->fitToBoardLater();
}

// ---- 進行の知らせ ----

void JosekiStudyDialog::onSourceChanged()
{
    {
        const QSignalBlocker blocker(m_lessonCombo);
        if (m_study->origin() == JosekiStudyCoordinator::Origin::Course) {
            m_lessonCombo->setCurrentIndex(m_study->lessonIndex());
        } else if (m_study->origin() == JosekiStudyCoordinator::Origin::DueReview) {
            // コースをまたいで出題するので、どの教材の局面かを一覧の欄に出す
            const JosekiStudySource& lesson = *m_study->review()->current().lesson;
            m_lessonCombo->clear();
            m_lessonCombo->addItem(tr("%1 ／ %2", "コースとレッスン").arg(lesson.courseTitle(), lesson.lessonTitle()));
            m_lessonCombo->setEnabled(false);
        }
    }
    m_viewer->setFlipped(m_study->session()->source()->learnerSide() == Turn::White);
    rebuildMoveStrip();
    updateBanner();
    updateControls();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onBoardChanged(const QString& sfen, const QString& lastMoveUsi, bool playSound)
{
    m_interaction->cancelPendingClick();
    m_viewer->board()->setSfen(sfen);
    m_interaction->showLastMove(lastMoveUsi);
    applyBoardAnnotations();
    if (playSound) emit movePlayed();
}

void JosekiStudyDialog::onFeedbackChanged(const JosekiStudySession::Feedback& feedback)
{
    updateBanner();
    m_noteLabel->setText(Texts::note(feedback, m_study->session()->mode()));
    applyBoardAnnotations();
}

void JosekiStudyDialog::onStateChanged()
{
    applyBoardAnnotations();
    m_variationPanel->showVariations(*m_study->session());
    updateControls();
}

void JosekiStudyDialog::onLessonCompleted()
{
    updateBanner();
    updateControls();
    if (m_study->controlStates().nextQuestion) m_nextStepPanel->focusNextQuestion();
}

void JosekiStudyDialog::onAnalysisStarted()
{
    m_noteLabel->setText(Texts::analysisRunning());
}

void JosekiStudyDialog::onAnalysisReady(const JosekiDeviationAnalyzer::Result& result)
{
    m_noteLabel->setText(Texts::analysis(result));
}

void JosekiStudyDialog::onAnalysisFailed(const QString& reason)
{
    m_noteLabel->setText(Texts::analysisFailed(reason));
}

void JosekiStudyDialog::rebuildMoveStrip()
{
    const JosekiStudySession& session = *m_study->session();
    if (!session.hasSource()) {
        m_guidedPanel->setLine({}, {});
        return;
    }
    QStringList labels{tr("開始")};
    const Position start = Position::fromSfen(session.source()->startSfen()).value_or(Position::hirate());
    const QStringList& moves = session.guidedLine();
    const QList<Position> positions = EngineMoveValidator::legalPositions(start, moves);
    for (qsizetype i = 0; i + 1 < positions.size(); ++i) {
        labels.append(Texts::moveLabel(positions.at(i).toSfen(), moves.at(i)));
    }
    PvMoveStrip::Heading heading;
    if (session.isInBranch()) {
        heading.index = session.branchPly() + 1;
        heading.text = tr("変化");
    }
    m_guidedPanel->setLine(labels, heading);
    m_guidedPanel->setCurrentPly(session.isInBranch() ? session.currentPly() : 0);
}

void JosekiStudyDialog::updateBanner()
{
    const Texts::Banner banner = Texts::banner(*m_study);
    AppTheme::setRole(m_bannerFrame, banner.role);
    m_bannerLabel->setText(banner.text);
}

void JosekiStudyDialog::updateControls()
{
    const JosekiStudySession& session = *m_study->session();
    const JosekiStudyCoordinator::ControlStates states = m_study->controlStates();
    const bool guided = session.mode() == JosekiStudySession::Mode::Guided;
    const bool reviewing = m_study->review() != nullptr;
    // 押せなくなる・隠れるボタンからフォーカスが離れた所へ移るので、次の操作へ渡す
    const bool forwardHadFocus = m_guidedPanel->hasForwardFocus();
    const bool startDrillHadFocus = m_nextStepPanel->hasStartDrillFocus();

    m_guidedBtn->setChecked(guided);
    m_drillBtn->setChecked(!guided);
    m_guidedBtn->setVisible(!reviewing);
    m_drillBtn->setVisible(!reviewing);
    m_replyModeCombo->setVisible(!guided && !reviewing);

    // レッスンの目標には答えの手が書かれているので、ドリルでは出さない
    DialogUtils::setWrappedText(m_goalLabel, Texts::goal(*m_study));
    m_goalLabel->setVisible(guided || reviewing || m_study->origin() != JosekiStudyCoordinator::Origin::Course);

    m_guidedPanel->setVisible(guided);
    m_drillPanel->setVisible(!guided);
    if (guided) {
        m_guidedPanel->setControls(states);
        if (!session.isInDetour()) m_guidedPanel->setCurrentPly(session.currentPly());
    } else {
        m_variationPanel->hide();
        m_drillPanel->showProgress(*m_study);
    }
    m_nextStepPanel->setControls(
        states, states.nextLesson ? m_lessonCombo->itemText(m_study->lessonIndex() + 1) : QString());
    if (startDrillHadFocus && !states.startDrill && !m_guidedPanel->focusNext()) m_drillPanel->focusHint();
    if (forwardHadFocus && !states.next && states.startDrill) m_nextStepPanel->focusStartDrill();

    m_revealBestBtn->setVisible(m_study->hasUnrevealedBestMove());
    m_refutationBar->showReplay(m_study->refutation());

    m_firstKey->setEnabled(states.first);
    m_lastKey->setEnabled(states.last);
    m_prevKey->setEnabled(states.stepBackKey);
    m_nextKey->setEnabled(states.stepForwardKey);
    m_playFromHereBtn->setEnabled(session.hasSource());
    m_considerFromHereBtn->setEnabled(session.hasSource());
}

void JosekiStudyDialog::applyBoardAnnotations()
{
    ShogiViewHighlighting* highlighting = m_viewer->view()->highlighting();
    if (!highlighting) return;

    QList<BoardLocation> squares;
    QList<BoardArrow> arrows;
    if (!m_study->refutation().isActive()) {
        const JosekiStudySession& session = *m_study->session();
        const JosekiStudySession::Feedback& feedback = session.currentFeedback();
        const Turn mover = session.currentPosition().sideToMove();
        squares = session.hintLocations();
        for (const BoardSquare& square : feedback.highlights) squares.append(BoardLocation::board(square));
        const QList<JosekiArrowAnnotation> annotations = feedback.arrows + session.hintArrows();
        for (const JosekiArrowAnnotation& annotation : annotations) arrows.append(toBoardArrow(annotation, mover));
    }
    highlighting->setHighlights(BoardHighlightLayer::Hint, squares);
    highlighting->setArrows(arrows);
}

// ---- 操作 ----

void JosekiStudyDialog::switchMode(JosekiStudySession::Mode mode)
{
    m_study->setMode(mode);
    updateControls(); // 選んであるモードを押したときも、ボタンの押された状態を戻す
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onGuidedModeClicked() { switchMode(JosekiStudySession::Mode::Guided); }
void JosekiStudyDialog::onDrillModeClicked() { switchMode(JosekiStudySession::Mode::Drill); }

void JosekiStudyDialog::onReplyModeChanged(int index)
{
    JosekiSettings::josekiStudyReplyMode.set(index);
    m_study->session()->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(index));
}

void JosekiStudyDialog::onNextLessonRequested()
{
    m_study->goToNextLesson();
    m_guidedPanel->focusNext();
}

void JosekiStudyDialog::onAutoAnalyzeToggled(bool enabled)
{
    JosekiSettings::josekiStudyAutoAnalyzeDeviation.set(enabled);
    m_study->setAutoAnalyze(enabled);
}

void JosekiStudyDialog::onRevealBestClicked()
{
    if (const JosekiDeviationAnalyzer::Result* result = m_study->analysis()) {
        m_noteLabel->setText(m_noteLabel->text() + QLatin1Char('\n') + Texts::bestMove(*result));
    }
    m_study->revealBestMove();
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
