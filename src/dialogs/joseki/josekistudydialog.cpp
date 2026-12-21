/// @file josekistudydialog.cpp
/// @brief 定跡学習（解説モード・ドリルモード）ダイアログの実装

#include "josekistudydialog.h"

#include "apptheme.h"
#include "boardinteractioncontroller.h"
#include "boardoverlays.h"
#include "boardviewerwidget.h"
#include "dialoglayout.h"
#include "enginemovevalidator.h"
#include "fontsizehelper.h"
#include "josekisettings.h"
#include "josekistudyprogressrepository.h"
#include "kifupresentation.h"
#include "promotedialog.h"
#include "pvmovestrip.h"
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
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <functional>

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
    , m_session(new JosekiStudySession(this))
{
    setObjectName(QStringLiteral("josekiStudyDialog"));
    setWindowTitle(tr("定跡学習"));

    m_replyTimer.setSingleShot(true);
    m_replyTimer.setInterval(350);
    connect(&m_replyTimer, &QTimer::timeout, this, &JosekiStudyDialog::onOpponentReplyTimer);

    buildUi();

    connect(m_session, &JosekiStudySession::boardUpdated, this, &JosekiStudyDialog::onBoardUpdated);
    connect(m_session, &JosekiStudySession::feedbackChanged, this, &JosekiStudyDialog::onFeedbackChanged);
    connect(m_session, &JosekiStudySession::stateChanged, this, &JosekiStudyDialog::onSessionStateChanged);
    connect(m_session, &JosekiStudySession::opponentReplyPending, this, &JosekiStudyDialog::onOpponentReplyPending);
    connect(m_session, &JosekiStudySession::lessonCompleted, this, &JosekiStudyDialog::onLessonCompleted);

    const int savedReplyMode = JosekiSettings::josekiStudyReplyMode();
    {
        const QSignalBlocker blocker(m_replyModeCombo);
        m_replyModeCombo->setCurrentIndex(savedReplyMode);
    }
    m_session->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(savedReplyMode));
    updateControlStates();
}

JosekiStudyDialog::~JosekiStudyDialog()
{
    m_replyTimer.stop();
    if (!m_prefsSaved) savePreferences();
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
    m_replyTimer.stop();
    savePreferences();
    m_prefsSaved = true;
    QDialog::done(result);
}

void JosekiStudyDialog::savePreferences()
{
    if (m_viewer && m_viewer->view()) {
        JosekiSettings::josekiStudyBoardSquareSize.set(m_viewer->view()->squareSize());
    }
    if (m_replyModeCombo) {
        JosekiSettings::josekiStudyReplyMode.set(m_replyModeCombo->currentIndex());
    }
}

void JosekiStudyDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();
    root->addWidget(buildTopBar());

    auto* body = new QHBoxLayout();
    body->setSpacing(12);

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

    body->addWidget(m_viewer, 1);
    body->addWidget(buildSidePanel(), 0);
    root->addLayout(body, 1);

    auto* footer = new QHBoxLayout();
    auto* btnDecrease = new QPushButton(QStringLiteral("A-"), this);
    auto* btnIncrease = new QPushButton(QStringLiteral("A+"), this);
    btnDecrease->setObjectName(QStringLiteral("josekiStudyFontDecrease"));
    btnIncrease->setObjectName(QStringLiteral("josekiStudyFontIncrease"));
    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    footer->addWidget(btnDecrease);
    footer->addWidget(btnIncrease);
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
    connect(m_lessonCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyDialog::onLessonComboChanged);

    m_guidedBtn = new QPushButton(tr("解説モード"), bar);
    m_guidedBtn->setObjectName(QStringLiteral("josekiStudyGuidedBtn"));
    m_guidedBtn->setCheckable(true);
    m_guidedBtn->setChecked(true);
    AppTheme::setRole(m_guidedBtn, AppTheme::Role::PanelToolPadded);
    connect(m_guidedBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGuidedModeClicked);

    m_drillBtn = new QPushButton(tr("ドリルモード"), bar);
    m_drillBtn->setObjectName(QStringLiteral("josekiStudyDrillBtn"));
    m_drillBtn->setCheckable(true);
    AppTheme::setRole(m_drillBtn, AppTheme::Role::PanelToolPadded);
    connect(m_drillBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onDrillModeClicked);

    m_replyModeCombo = new QComboBox(bar);
    m_replyModeCombo->setObjectName(QStringLiteral("josekiStudyReplyModeCombo"));
    m_replyModeCombo->setAccessibleName(tr("相手の応手"));
    m_replyModeCombo->addItems({tr("応手: 本筋"), tr("応手: ランダム"), tr("応手: 未習得優先")});
    connect(m_replyModeCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyDialog::onReplyModeChanged);

    row->addWidget(m_courseLabel);
    row->addWidget(m_lessonCombo, 1);
    row->addWidget(m_guidedBtn);
    row->addWidget(m_drillBtn);
    row->addWidget(m_replyModeCombo);
    return bar;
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
    buildGuidedControls(layout);
    buildDrillControls(layout);

    auto* noteBox = new QFrame(m_sidePanel);
    noteBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    AppTheme::setRole(noteBox, AppTheme::Role::PlainBox);
    auto* noteLayout = new QVBoxLayout(noteBox);
    noteLayout->setContentsMargins(10, 8, 10, 8);
    m_noteLabel = DialogUtils::wrappedLabel(QString(), noteBox);
    m_noteLabel->setObjectName(QStringLiteral("josekiStudyNoteLabel"));
    m_noteLabel->setMinimumHeight(64);
    m_noteLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    noteLayout->addWidget(m_noteLabel);
    layout->addWidget(noteBox);

    buildRefutationBar(layout);
    buildDetourControls(layout);
    layout->addStretch(1);
    return m_sidePanel;
}

void JosekiStudyDialog::fitSidePanelMetrics()
{
    const QFontMetrics metrics(font());
    if (m_bannerLabel) m_bannerLabel->setMinimumHeight(metrics.lineSpacing() * 2);
    if (m_noteLabel) m_noteLabel->setMinimumHeight(qMax(64, metrics.lineSpacing() * 3));
    if (m_moveStrip) m_moveStrip->setFixedHeight(m_moveStrip->heightForRows(3));
    updateSidePanelWidth();
}

void JosekiStudyDialog::updateSidePanelWidth()
{
    if (!m_sidePanel) return;
    const int guidedBtnsW = m_firstBtn->sizeHint().width() + m_prevBtn->sizeHint().width()
        + m_nextBtn->sizeHint().width() + m_lastBtn->sizeHint().width() + 3 * 6;
    const int drillBtnsW = m_hintBtn->sizeHint().width() + m_undoBtn->sizeHint().width()
        + m_restartBtn->sizeHint().width() + 2 * 6;
    const int refutationBtnsW = m_refutationPrevBtn->sizeHint().width()
        + m_refutationNextBtn->sizeHint().width() + m_refutationExitBtn->sizeHint().width() + 2 * 6 + 16;
    const int minW = qMax(320, qMax(guidedBtnsW, qMax(drillBtnsW, refutationBtnsW)));
    m_sidePanel->setMinimumWidth(minW);
    m_sidePanel->setMaximumWidth(qMax(380, minW));
}

void JosekiStudyDialog::buildGuidedControls(QVBoxLayout* layout)
{
    m_guidedBox = new QWidget(this);
    m_guidedBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* boxLayout = new QVBoxLayout(m_guidedBox);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(8);

    m_moveStrip = new PvMoveStripArea(m_guidedBox);
    m_moveStrip->setObjectName(QStringLiteral("josekiStudyMoveStrip"));
    m_moveStrip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_moveStrip->strip(), &PvMoveStrip::positionRequested, this, &JosekiStudyDialog::onMoveStripRequested);
    boxLayout->addWidget(m_moveStrip);

    auto* navRow = new QHBoxLayout();
    m_firstBtn = new QPushButton(tr("最初"), m_guidedBox);
    m_prevBtn = new QPushButton(tr("前へ"), m_guidedBox);
    m_nextBtn = new QPushButton(tr("次へ"), m_guidedBox);
    m_lastBtn = new QPushButton(tr("最後"), m_guidedBox);
    m_firstBtn->setObjectName(QStringLiteral("josekiStudyFirstBtn"));
    m_prevBtn->setObjectName(QStringLiteral("josekiStudyPrevBtn"));
    m_nextBtn->setObjectName(QStringLiteral("josekiStudyNextBtn"));
    m_lastBtn->setObjectName(QStringLiteral("josekiStudyLastBtn"));
    for (auto* b : {m_firstBtn, m_prevBtn, m_nextBtn, m_lastBtn}) {
        AppTheme::setRole(b, AppTheme::Role::SecondaryAction);
        navRow->addWidget(b);
    }
    connect(m_firstBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoFirst);
    connect(m_prevBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoPrevious);
    connect(m_nextBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoNext);
    connect(m_lastBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoLast);
    boxLayout->addLayout(navRow);

    layout->addWidget(m_guidedBox);
}

void JosekiStudyDialog::buildDetourControls(QVBoxLayout* layout)
{
    m_detourBox = new QWidget(this);
    m_detourBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto* boxLayout = new QVBoxLayout(m_detourBox);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(6);

    m_detourHeader = new QLabel(tr("この局面の変化・よくあるワナ"), m_detourBox);
    m_detourHeader->setTextFormat(Qt::PlainText);
    boxLayout->addWidget(m_detourHeader);

    m_detourList = new QListWidget(m_detourBox);
    m_detourList->setObjectName(QStringLiteral("josekiStudyDetourList"));
    m_detourList->setMaximumHeight(110);
    m_detourList->setWordWrap(true);
    m_detourList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_detourList, &QListWidget::itemClicked, this, &JosekiStudyDialog::onDetourItemActivated);
    boxLayout->addWidget(m_detourList);

    m_leaveDetourBtn = new QPushButton(tr("本筋へ戻る"), m_detourBox);
    m_leaveDetourBtn->setObjectName(QStringLiteral("josekiStudyLeaveDetourBtn"));
    AppTheme::setRole(m_leaveDetourBtn, AppTheme::Role::SecondaryAction);
    connect(m_leaveDetourBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onLeaveDetourClicked);
    boxLayout->addWidget(m_leaveDetourBtn);

    m_detourBox->hide();
    layout->addWidget(m_detourBox);
}

void JosekiStudyDialog::buildDrillControls(QVBoxLayout* layout)
{
    m_drillBox = new QWidget(this);
    m_drillBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* boxLayout = new QVBoxLayout(m_drillBox);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(8);

    m_drillStatsLabel = new QLabel(m_drillBox);
    m_drillStatsLabel->setObjectName(QStringLiteral("josekiStudyDrillStats"));
    m_drillStatsLabel->setTextFormat(Qt::PlainText);
    boxLayout->addWidget(m_drillStatsLabel);

    auto* actionRow = new QHBoxLayout();
    m_hintBtn = new QPushButton(tr("ヒント"), m_drillBox);
    m_hintBtn->setObjectName(QStringLiteral("josekiStudyHintBtn"));
    AppTheme::setRole(m_hintBtn, AppTheme::Role::SecondaryAction);
    connect(m_hintBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onHintClicked);

    m_undoBtn = new QPushButton(tr("一手戻す"), m_drillBox);
    m_undoBtn->setObjectName(QStringLiteral("josekiStudyUndoBtn"));
    AppTheme::setRole(m_undoBtn, AppTheme::Role::SecondaryAction);
    connect(m_undoBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onUndoClicked);

    m_restartBtn = new QPushButton(tr("最初から"), m_drillBox);
    m_restartBtn->setObjectName(QStringLiteral("josekiStudyRestartBtn"));
    AppTheme::setRole(m_restartBtn, AppTheme::Role::DangerAction);
    connect(m_restartBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRestartClicked);

    actionRow->addWidget(m_hintBtn);
    actionRow->addWidget(m_undoBtn);
    actionRow->addWidget(m_restartBtn);
    boxLayout->addLayout(actionRow);

    layout->addWidget(m_drillBox);
}

void JosekiStudyDialog::buildRefutationBar(QVBoxLayout* layout)
{
    m_refutationBox = new QFrame(this);
    m_refutationBox->setObjectName(QStringLiteral("josekiStudyRefutationBox"));
    m_refutationBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    AppTheme::setRole(m_refutationBox, AppTheme::Role::WarningBanner);
    auto* boxLayout = new QVBoxLayout(m_refutationBox);
    boxLayout->setContentsMargins(8, 6, 8, 6);
    boxLayout->setSpacing(6);

    m_refutationLabel = new QLabel(m_refutationBox);
    m_refutationLabel->setTextFormat(Qt::PlainText);
    m_refutationLabel->setWordWrap(true);
    boxLayout->addWidget(m_refutationLabel);

    auto* row = new QHBoxLayout();
    m_refutationPlayBtn = new QPushButton(tr("反撃手順を盤で見る"), m_refutationBox);
    m_refutationPrevBtn = new QPushButton(tr("◀ 戻す"), m_refutationBox);
    m_refutationNextBtn = new QPushButton(tr("次へ ▶"), m_refutationBox);
    m_refutationExitBtn = new QPushButton(tr("元の局面へ"), m_refutationBox);
    for (auto* b : {m_refutationPlayBtn, m_refutationPrevBtn, m_refutationNextBtn, m_refutationExitBtn}) {
        AppTheme::setRole(b, AppTheme::Role::SecondaryAction);
        row->addWidget(b);
    }
    connect(m_refutationPlayBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onPlayRefutationClicked);
    connect(m_refutationPrevBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRefutationPrevClicked);
    connect(m_refutationNextBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRefutationNextClicked);
    connect(m_refutationExitBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onExitRefutationClicked);
    boxLayout->addLayout(row);

    m_refutationBox->hide();
    layout->addWidget(m_refutationBox);
}

void JosekiStudyDialog::setCourse(const JosekiCourse& course, const QString& lessonId,
                                  JosekiStudyProgressRepository* progressRepo, const QString& localeCode)
{
    m_replyTimer.stop();
    exitRefutationInternal(false);
    m_course = course;
    m_progressRepo = progressRepo;
    m_localeCode = localeCode;

    const QString title = m_course.translate(m_course.titleKey, m_localeCode);
    setWindowTitle(tr("定跡学習 - %1").arg(title));
    m_courseLabel->setText(title);

    {
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        int initialIndex = 0;
        for (int i = 0; i < m_course.lessons.size(); ++i) {
            const JosekiLesson& lesson = m_course.lessons.at(i);
            m_lessonCombo->addItem(m_course.translate(lesson.titleKey, m_localeCode), lesson.id);
            if (lesson.id == lessonId) initialIndex = i;
        }
        m_lessonCombo->setCurrentIndex(initialIndex);
    }
    loadSelectedLesson();
}

void JosekiStudyDialog::loadSelectedLesson()
{
    m_replyTimer.stop();
    exitRefutationInternal(false);
    const QString lessonId = m_lessonCombo->currentData().toString();
    if (lessonId.isEmpty()) return;

    auto source = std::make_unique<CoursePackStudySource>(m_course, lessonId, m_localeCode);
    m_viewer->setFlipped(source->learnerSide() == Turn::White);
    m_goalLabel->setText(tr("目標: %1").arg(source->goalText()));
    m_session->setSource(std::move(source), m_progressRepo);
    rebuildMainLineStrip();
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::rebuildMainLineStrip()
{
    QStringList labels;
    if (!m_session->hasSource()) {
        m_moveStrip->strip()->setLine({}, {});
        return;
    }
    labels.append(tr("開始"));
    Position pos = Position::hirate();
    if (const auto parsed = Position::fromSfen(m_session->source()->startSfen())) pos = *parsed;
    for (const QString& usi : m_session->source()->mainLine()) {
        labels.append(formatMoveLabel(pos.toSfen(), usi));
        const auto mv = UsiMove::parse(usi);
        if (!mv || !EngineMoveValidator::applyIfLegal(pos, *mv)) break;
    }
    m_moveStrip->strip()->setLine(labels, {});
    m_moveStrip->strip()->setCurrent(0);
}

QString JosekiStudyDialog::formatMoveLabel(const QString& beforeSfen, const QString& usiMove) const
{
    return KifuPresentation::move(beforeSfen, usiMove, KifuPresentation::options(), true);
}

bool JosekiStudyDialog::acceptsInput() const
{
    return !m_inRefutation && m_session->acceptsLearnerMove();
}

void JosekiStudyDialog::submit(const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    if (!move) {
        m_interaction->onMoveApplied(from, to, false);
        return;
    }
    const auto fb = m_session->submitMove(*move);
    const bool accepted = (fb.outcome == JosekiStudySession::MoveOutcome::Correct
                           || fb.outcome == JosekiStudySession::MoveOutcome::CorrectAlternative);
    m_interaction->onMoveApplied(from, to, accepted);
}

void JosekiStudyDialog::onLessonComboChanged(int) { loadSelectedLesson(); }

void JosekiStudyDialog::onGuidedModeClicked()
{
    m_replyTimer.stop();
    exitRefutationInternal(false);
    m_session->setMode(JosekiStudySession::Mode::Guided);
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onDrillModeClicked()
{
    m_replyTimer.stop();
    exitRefutationInternal(false);
    m_session->setMode(JosekiStudySession::Mode::Drill);
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onReplyModeChanged(int index)
{
    JosekiSettings::josekiStudyReplyMode.set(index);
    m_session->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(index));
}

void JosekiStudyDialog::onBoardUpdated(const QString& sfen, const QString& lastMoveUsi, bool playSound)
{
    if (m_inRefutation) return;
    m_interaction->cancelPendingClick();
    m_viewer->board()->setSfen(sfen);
    m_interaction->showLastMove(lastMoveUsi);
    applyBoardAnnotations();
    if (playSound) emit movePlayed();
}

void JosekiStudyDialog::onFeedbackChanged(const JosekiStudySession::Feedback& feedback)
{
    updateStatusBanner(feedback);
    QString note = feedback.message;
    if (note.isEmpty()) {
        note = (m_session->mode() == JosekiStudySession::Mode::Guided)
            ? tr("「次へ」または手順バーから1手ずつ解説を確認できます。")
            : tr("迷ったときは「ヒント」ボタンで動かす駒や移動先を確認できます。");
    }
    m_noteLabel->setText(note);

    if (!feedback.refutationPv.isEmpty() && !feedback.refutationStartSfen.isEmpty()) {
        m_refutationMoves = feedback.refutationPv;
        m_refutationSfens.clear();
        m_refutationSfens.append(feedback.refutationStartSfen);
        Position sim = Position::hirate();
        if (const auto p = Position::fromSfen(feedback.refutationStartSfen)) sim = *p;
        for (const QString& mv : feedback.refutationPv) {
            const auto parsed = UsiMove::parse(mv);
            if (!parsed || !EngineMoveValidator::applyIfLegal(sim, *parsed)) break;
            m_refutationSfens.append(sim.toSfen());
        }
        m_refutationIndex = 0;
        m_refutationLabel->setText(tr("この悪手に対する反撃手順（%1手）を確認できます。").arg(m_refutationMoves.size()));
        m_refutationBox->show();
    } else if (!m_inRefutation) {
        m_refutationBox->hide();
    }
    applyBoardAnnotations();
}

void JosekiStudyDialog::updateStatusBanner(const JosekiStudySession::Feedback& feedback)
{
    if (m_session->mode() == JosekiStudySession::Mode::Guided) {
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        if (m_session->isInDetour()) {
            m_bannerLabel->setText(tr("変化・ワナを確認中（%1手目）").arg(m_session->currentPly()));
        } else {
            m_bannerLabel->setText(tr("解説モード: %1 / %2 手")
                                       .arg(m_session->currentPly())
                                       .arg(m_session->mainLineLength()));
        }
        return;
    }

    if (m_session->isCompleted()) {
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        m_bannerLabel->setText(tr("レッスン完了！ 正答率: %1%").arg(m_session->drillAccuracyPercent()));
        return;
    }

    switch (feedback.outcome) {
    case JosekiStudySession::MoveOutcome::Correct:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        m_bannerLabel->setText(tr("正解！ 本筋の定跡手です。"));
        break;
    case JosekiStudySession::MoveOutcome::CorrectAlternative:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        m_bannerLabel->setText(tr("正解（別解）！ 有力な手順です。"));
        break;
    case JosekiStudySession::MoveOutcome::CommonMistake:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::ErrorBanner);
        m_bannerLabel->setText(tr("よくある悪手です。理由を確認して指し直しましょう。"));
        break;
    case JosekiStudySession::MoveOutcome::OffBook:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::WarningBanner);
        m_bannerLabel->setText(tr("このレッスンの定跡外の手です。別の一手を試すかヒントを使いましょう。"));
        break;
    default:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        m_bannerLabel->setText(m_session->acceptsLearnerMove()
                                   ? tr("あなたの番です。定跡手を盤上で指してください。")
                                   : tr("相手の応手を待っています…"));
        break;
    }
}

void JosekiStudyDialog::applyBoardAnnotations()
{
    ShogiViewHighlighting* hl = m_viewer->view()->highlighting();
    if (!hl) return;

    if (m_inRefutation) {
        hl->setHighlights(BoardHighlightLayer::Hint, {});
        hl->setArrows({});
        return;
    }

    QList<BoardLocation> hintLocs = m_session->hintLocations();
    const auto& fb = m_session->currentFeedback();
    for (const BoardSquare& sq : fb.highlights) {
        hintLocs.append(BoardLocation::board(sq));
    }
    hl->setHighlights(BoardHighlightLayer::Hint, hintLocs);

    QList<BoardArrow> arrows;
    const Turn mover = m_session->currentPosition().sideToMove();
    for (const JosekiArrowAnnotation& ann : fb.arrows) {
        arrows.append(toBoardArrow(ann, mover));
    }
    for (const JosekiArrowAnnotation& ann : m_session->hintArrows()) {
        arrows.append(toBoardArrow(ann, mover));
    }
    hl->setArrows(arrows);
}

void JosekiStudyDialog::onSessionStateChanged()
{
    applyBoardAnnotations();
    refreshDetourList();
    updateControlStates();
}

void JosekiStudyDialog::refreshDetourList()
{
    m_detourList->clear();
    const auto options = m_session->detourOptions();
    const QString curSfen = m_session->currentSfen();
    for (const auto& opt : options) {
        const QString prefix = opt.isMistake ? tr("[ワナ] ") : tr("[変化] ");
        const QString label = prefix + formatMoveLabel(curSfen, opt.usiMove);
        auto* item = new QListWidgetItem(label, m_detourList);
        item->setData(Qt::UserRole, opt.usiMove);
        if (!opt.note.isEmpty()) item->setToolTip(opt.note);
    }
    const bool hasOptions = !options.isEmpty();
    const bool showDetour = (m_session->mode() == JosekiStudySession::Mode::Guided)
        && (hasOptions || m_session->isInDetour());
    m_detourBox->setVisible(showDetour);
    m_detourHeader->setVisible(showDetour);
    m_detourList->setVisible(hasOptions);
    m_leaveDetourBtn->setVisible(m_session->isInDetour());
}

void JosekiStudyDialog::updateControlStates()
{
    const bool isGuided = (m_session->mode() == JosekiStudySession::Mode::Guided);
    m_guidedBtn->setChecked(isGuided);
    m_drillBtn->setChecked(!isGuided);
    m_replyModeCombo->setVisible(!isGuided);
    m_guidedBox->setVisible(isGuided);
    if (!isGuided && m_detourBox) m_detourBox->hide();
    m_drillBox->setVisible(!isGuided);

    if (isGuided) {
        const int ply = m_session->currentPly();
        const int len = m_session->mainLineLength();
        m_firstBtn->setEnabled(!m_inRefutation && (ply > 0 || m_session->isInDetour()));
        m_prevBtn->setEnabled(!m_inRefutation && (ply > 0 || m_session->isInDetour()));
        m_nextBtn->setEnabled(!m_inRefutation && !m_session->isInDetour() && ply < len);
        m_lastBtn->setEnabled(!m_inRefutation && (ply < len || m_session->isInDetour()));
        if (!m_session->isInDetour()) {
            const QSignalBlocker blocker(m_moveStrip->strip());
            m_moveStrip->strip()->setCurrent(ply);
        }
    } else {
        m_drillStatsLabel->setText(tr("手数: %1 ／ 初回正答率: %2%")
                                       .arg(m_session->currentPly())
                                       .arg(m_session->drillAccuracyPercent()));
        m_hintBtn->setEnabled(!m_inRefutation && m_session->acceptsLearnerMove() && m_session->hintLevel() < 2);
        m_undoBtn->setEnabled(!m_inRefutation && m_session->canUndoDrill());
        m_restartBtn->setEnabled(m_session->hasSource());
    }

    m_refutationPlayBtn->setVisible(!m_inRefutation);
    m_refutationPrevBtn->setVisible(m_inRefutation);
    m_refutationNextBtn->setVisible(m_inRefutation);
    m_refutationExitBtn->setVisible(m_inRefutation);
    if (m_inRefutation) {
        m_refutationPrevBtn->setEnabled(m_refutationIndex > 0);
        m_refutationNextBtn->setEnabled(m_refutationIndex + 1 < m_refutationSfens.size());
    }
}

void JosekiStudyDialog::onOpponentReplyPending()
{
    if (!m_inRefutation) m_replyTimer.start();
}

void JosekiStudyDialog::onOpponentReplyTimer()
{
    if (!m_inRefutation) m_session->applyOpponentReply();
}

void JosekiStudyDialog::onLessonCompleted(int)
{
    updateStatusBanner(m_session->currentFeedback());
    updateControlStates();
}

void JosekiStudyDialog::onBoardTransformed() { m_interaction->cancelInput(); }
void JosekiStudyDialog::onBoardSizeChanged() { savePreferences(); }
void JosekiStudyDialog::onFontSizeChanged()
{
    fitSidePanelMetrics();
    m_viewer->fitToBoardLater();
}
void JosekiStudyDialog::onMoveStripRequested(int index) { exitRefutationInternal(false); m_session->seekPly(index); }

void JosekiStudyDialog::onDetourItemActivated(QListWidgetItem* item)
{
    if (!item) return;
    exitRefutationInternal(false);
    m_session->enterDetour(item->data(Qt::UserRole).toString());
}

void JosekiStudyDialog::onLeaveDetourClicked() { exitRefutationInternal(false); m_session->leaveDetour(); }
void JosekiStudyDialog::onGoFirst() { exitRefutationInternal(false); m_session->goFirst(); }
void JosekiStudyDialog::onGoPrevious() { exitRefutationInternal(false); m_session->goPrevious(); }
void JosekiStudyDialog::onGoNext() { exitRefutationInternal(false); m_session->goNext(); }
void JosekiStudyDialog::onGoLast() { exitRefutationInternal(false); m_session->goLast(); }
void JosekiStudyDialog::onHintClicked() { m_session->requestHint(); }

void JosekiStudyDialog::onUndoClicked()
{
    m_replyTimer.stop();
    exitRefutationInternal(false);
    m_session->undoDrillMove();
}

void JosekiStudyDialog::onRestartClicked()
{
    m_replyTimer.stop();
    exitRefutationInternal(false);
    m_session->restart();
}

void JosekiStudyDialog::onPlayRefutationClicked()
{
    if (m_refutationSfens.isEmpty()) return;
    m_replyTimer.stop();
    m_inRefutation = true;
    showRefutationStep(0, false);
    if (m_refutationSfens.size() > 1) showRefutationStep(1, true);
    updateControlStates();
}

void JosekiStudyDialog::onRefutationPrevClicked()
{
    if (m_inRefutation && m_refutationIndex > 0) showRefutationStep(m_refutationIndex - 1, false);
}

void JosekiStudyDialog::onRefutationNextClicked()
{
    if (m_inRefutation && m_refutationIndex + 1 < m_refutationSfens.size()) showRefutationStep(m_refutationIndex + 1, true);
}

void JosekiStudyDialog::onExitRefutationClicked()
{
    exitRefutationInternal(true);
    updateControlStates();
}

void JosekiStudyDialog::showRefutationStep(int index, bool playSound)
{
    m_refutationIndex = qBound(0, index, static_cast<int>(m_refutationSfens.size()) - 1);
    const QString sfen = m_refutationSfens.at(m_refutationIndex);
    const QString lastMove = (m_refutationIndex > 0 && m_refutationIndex <= m_refutationMoves.size())
        ? m_refutationMoves.at(m_refutationIndex - 1)
        : QString();
    m_interaction->cancelPendingClick();
    m_viewer->board()->setSfen(sfen);
    m_interaction->showLastMove(lastMove);
    applyBoardAnnotations();
    m_refutationLabel->setText(tr("反撃手順を確認中: %1 / %2 手")
                                   .arg(m_refutationIndex)
                                   .arg(m_refutationMoves.size()));
    if (playSound) emit movePlayed();
    updateControlStates();
}

void JosekiStudyDialog::exitRefutationInternal(bool restoreBoard)
{
    if (!m_inRefutation) return;
    m_inRefutation = false;
    if (restoreBoard && m_session->hasSource()) {
        m_viewer->board()->setSfen(m_session->currentSfen());
        m_interaction->showLastMove(m_session->lastMoveUsi());
        applyBoardAnnotations();
    }
}
