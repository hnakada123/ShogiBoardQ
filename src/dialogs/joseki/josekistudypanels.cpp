/// @file josekistudypanels.cpp
/// @brief 定跡学習の画面の右側に並べる部品の実装

#include "josekistudypanels.h"

#include "apptheme.h"
#include "boardicon.h"
#include "contentheightlistwidget.h"
#include "dialoglayout.h"
#include "josekidrillstrip.h"
#include "josekistudystatuspresenter.h"
#include "plaintooltip.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

QPushButton* createButton(const QString& text, const QString& objectName, AppTheme::Role role, QWidget* parent)
{
    auto* button = new QPushButton(text, parent);
    button->setObjectName(objectName);
    AppTheme::setRole(button, role);
    return button;
}

QVBoxLayout* createColumn(QWidget* panel, int spacing)
{
    auto* column = new QVBoxLayout(panel);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(spacing);
    return column;
}

} // namespace

// ---- 解説の手順 ----

JosekiStudyGuidedPanel::JosekiStudyGuidedPanel(QWidget* parent)
    : QWidget(parent)
    , m_strip(new PvMoveStripArea(this))
{
    using Role = AppTheme::Role;
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* column = createColumn(this, 8);

    m_strip->setObjectName(QStringLiteral("josekiStudyMoveStrip"));
    m_strip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_strip->strip(), &PvMoveStrip::positionRequested, this, &JosekiStudyGuidedPanel::positionRequested);
    column->addWidget(m_strip);

    m_first = createButton(tr("最初"), QStringLiteral("josekiStudyFirstBtn"), Role::SecondaryAction, this);
    m_previous = createButton(tr("前へ"), QStringLiteral("josekiStudyPrevBtn"), Role::SecondaryAction, this);
    m_next = createButton(tr("次へ"), QStringLiteral("josekiStudyNextBtn"), Role::SecondaryAction, this);
    m_last = createButton(tr("最後"), QStringLiteral("josekiStudyLastBtn"), Role::SecondaryAction, this);
    m_first->setToolTip(tr("開始局面へ戻ります（Home キー）。"));
    m_previous->setToolTip(tr("1手戻ります（← キー）。"));
    m_next->setToolTip(tr("1手進めます（→ キー）。"));
    m_last->setToolTip(tr("最後の局面へ進みます（End キー）。"));
    connect(m_first, &QPushButton::clicked, this, &JosekiStudyGuidedPanel::firstRequested);
    connect(m_previous, &QPushButton::clicked, this, &JosekiStudyGuidedPanel::previousRequested);
    connect(m_next, &QPushButton::clicked, this, &JosekiStudyGuidedPanel::nextRequested);
    connect(m_last, &QPushButton::clicked, this, &JosekiStudyGuidedPanel::lastRequested);
    auto* row = new QHBoxLayout();
    for (QPushButton* button : {m_first, m_previous, m_next, m_last}) row->addWidget(button);
    column->addLayout(row);
}

void JosekiStudyGuidedPanel::setLine(const QStringList& labels, const PvMoveStrip::Heading& heading)
{
    m_strip->strip()->setLine(labels, {}, heading);
}

void JosekiStudyGuidedPanel::setCurrentPly(int ply)
{
    m_strip->strip()->setCurrent(ply);
}

void JosekiStudyGuidedPanel::setControls(const JosekiStudyCoordinator::ControlStates& states)
{
    m_first->setEnabled(states.first);
    m_previous->setEnabled(states.previous);
    m_next->setEnabled(states.next);
    m_last->setEnabled(states.last);
}

void JosekiStudyGuidedPanel::fitMetrics()
{
    m_strip->setFixedHeight(m_strip->heightForRows(3));
}

int JosekiStudyGuidedPanel::buttonsWidth() const
{
    return m_first->sizeHint().width() + m_previous->sizeHint().width() + m_next->sizeHint().width()
        + m_last->sizeHint().width() + 3 * 6;
}

bool JosekiStudyGuidedPanel::hasForwardFocus() const
{
    return m_next->hasFocus() || m_last->hasFocus();
}

bool JosekiStudyGuidedPanel::focusNext()
{
    if (isHidden() || !m_next->isEnabled()) return false;
    m_next->setFocus();
    return true;
}

// ---- ドリル ----

JosekiStudyDrillPanel::JosekiStudyDrillPanel(QWidget* parent)
    : QWidget(parent)
    , m_stats(new QLabel(this))
    , m_strip(new JosekiDrillStrip(this))
{
    using Role = AppTheme::Role;
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* column = createColumn(this, 8);

    m_stats->setObjectName(QStringLiteral("josekiStudyDrillStats"));
    m_stats->setTextFormat(Qt::PlainText);
    column->addWidget(m_stats);

    m_strip->setObjectName(QStringLiteral("josekiStudyDrillStrip"));
    column->addWidget(m_strip);

    m_hint = createButton(tr("ヒント"), QStringLiteral("josekiStudyHintBtn"), Role::SecondaryAction, this);
    m_restart = createButton(tr("最初から"), QStringLiteral("josekiStudyRestartBtn"), Role::DangerAction, this);
    connect(m_hint, &QPushButton::clicked, this, &JosekiStudyDrillPanel::hintRequested);
    connect(m_restart, &QPushButton::clicked, this, &JosekiStudyDrillPanel::restartRequested);
    auto* actionRow = new QHBoxLayout();
    actionRow->addWidget(m_hint);
    actionRow->addWidget(m_restart);
    column->addLayout(actionRow);

    m_analyze = createButton(tr("Shidare で調べる"), QStringLiteral("josekiStudyAnalyzeBtn"), Role::SecondaryAction, this);
    m_analyze->setToolTip(tr("定跡外の手の評価値差と相手からの反撃読み筋を内蔵 Shidare で調べます。"));
    connect(m_analyze, &QPushButton::clicked, this, &JosekiStudyDrillPanel::analyzeRequested);
    m_autoAnalyze = new QCheckBox(tr("自動解析"), this);
    m_autoAnalyze->setObjectName(QStringLiteral("josekiStudyAutoAnalyzeCheck"));
    m_autoAnalyze->setToolTip(tr("定跡外の手を指したときに自動で Shidare 解析を行います。"));
    connect(m_autoAnalyze, &QCheckBox::toggled, this, &JosekiStudyDrillPanel::autoAnalyzeToggled);
    auto* analyzeRow = new QHBoxLayout();
    analyzeRow->setSpacing(8);
    analyzeRow->addWidget(m_analyze);
    analyzeRow->addWidget(m_autoAnalyze);
    analyzeRow->addStretch();
    column->addLayout(analyzeRow);
}

void JosekiStudyDrillPanel::showProgress(const JosekiStudyCoordinator& study)
{
    const bool reviewing = study.review() != nullptr;
    m_stats->setText(JosekiStudyStatusPresenter::drillProgress(study));
    // 手持ちの定跡は手順の終わりが決まっていないので、帯はレッスンだけに出す
    const bool inLesson = !reviewing && study.origin() == JosekiStudyCoordinator::Origin::Course;
    m_strip->setVisible(inLesson);
    if (inLesson) m_strip->setSteps(study.session()->drillSteps());

    const JosekiStudyCoordinator::ControlStates states = study.controlStates();
    m_hint->setEnabled(states.hint);
    // 復習は 1 問 1 手で、間違えた問題は最後にもう一度出るので、やり直すは要らない
    m_restart->setVisible(!reviewing);
    m_restart->setEnabled(states.restart);
    const bool canUseAnalyzer = study.isAnalyzerAvailable();
    const bool practical = study.origin() == JosekiStudyCoordinator::Origin::PracticalDrill;
    m_analyze->setToolTip(practical
                              ? tr("指した別手の評価値差と相手からの反撃読み筋を内蔵 Shidare で調べます。")
                              : tr("定跡外の手の評価値差と相手からの反撃読み筋を内蔵 Shidare で調べます。"));
    m_autoAnalyze->setToolTip(practical
                                  ? tr("最善手と異なる手を指したときに自動で Shidare 解析を行います。")
                                  : tr("定跡外の手を指したときに自動で Shidare 解析を行います。"));
    m_analyze->setVisible(canUseAnalyzer);
    m_analyze->setEnabled(states.analyze);
    m_autoAnalyze->setVisible(canUseAnalyzer);
}

void JosekiStudyDrillPanel::setAutoAnalyze(bool enabled)
{
    m_autoAnalyze->setChecked(enabled);
}

int JosekiStudyDrillPanel::buttonsWidth() const
{
    return qMax(m_hint->sizeHint().width() + m_restart->sizeHint().width() + 6,
                m_analyze->sizeHint().width() + m_autoAnalyze->sizeHint().width() + 12);
}

void JosekiStudyDrillPanel::focusHint()
{
    m_hint->setFocus();
}

// ---- 次の操作 ----

JosekiStudyNextStepPanel::JosekiStudyNextStepPanel(QWidget* parent)
    : QWidget(parent)
{
    using Role = AppTheme::Role;
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* column = createColumn(this, 10);

    m_nextQuestion = createButton(tr("次の問題へ ▶"), QStringLiteral("josekiStudyNextQuestionBtn"), Role::PrimaryAction, this);
    m_nextQuestion->setToolTip(tr("次の問題へ進みます（→ キー）。"));
    m_retryMissed = createButton({}, QStringLiteral("josekiStudyRetryMissedBtn"), Role::SecondaryAction, this);
    m_retryMissed->setToolTip(tr("間違えた局面とヒントを使った局面だけを、もう一度出題します。"));
    m_leaveReview = createButton(tr("レッスンに戻る"), QStringLiteral("josekiStudyLeaveReviewBtn"), Role::SecondaryAction, this);
    m_startDrill = createButton(tr("盤で練習する ▶"), QStringLiteral("josekiStudyStartDrillBtn"), Role::PrimaryAction, this);
    m_startDrill->setToolTip(tr("解説で見た手順を、ドリルモードで実際に指して練習します。"));
    m_nextLesson = createButton(tr("次のレッスンへ ▶"), QStringLiteral("josekiStudyNextLessonBtn"), Role::PrimaryAction, this);
    connect(m_nextQuestion, &QPushButton::clicked, this, &JosekiStudyNextStepPanel::nextQuestionRequested);
    connect(m_retryMissed, &QPushButton::clicked, this, &JosekiStudyNextStepPanel::retryMissedRequested);
    connect(m_leaveReview, &QPushButton::clicked, this, &JosekiStudyNextStepPanel::leaveReviewRequested);
    connect(m_startDrill, &QPushButton::clicked, this, &JosekiStudyNextStepPanel::startDrillRequested);
    connect(m_nextLesson, &QPushButton::clicked, this, &JosekiStudyNextStepPanel::nextLessonRequested);
    for (QPushButton* button : {m_nextQuestion, m_retryMissed, m_leaveReview, m_startDrill, m_nextLesson}) {
        button->hide();
        column->addWidget(button);
    }
    hide();
}

void JosekiStudyNextStepPanel::setControls(const JosekiStudyCoordinator::ControlStates& states,
                                           const QString& nextLessonTitle)
{
    m_nextQuestion->setVisible(states.nextQuestion);
    if (states.retryMissed > 0) m_retryMissed->setText(tr("間違えた手をもう一度（%1 問）").arg(states.retryMissed));
    m_retryMissed->setVisible(states.retryMissed > 0);
    m_leaveReview->setVisible(states.leaveReview);
    m_startDrill->setVisible(states.startDrill);
    // 練習を先に勧めるときは、次のレッスンを目立たせない
    AppTheme::setRole(m_nextLesson, states.startDrill ? AppTheme::Role::SecondaryAction : AppTheme::Role::PrimaryAction);
    m_nextLesson->setToolTip(plainToolTip(nextLessonTitle)); // 取り込んだコースの文字列なので HTML として読ませない
    m_nextLesson->setVisible(states.nextLesson);
    setVisible(states.nextQuestion || states.retryMissed > 0 || states.leaveReview || states.startDrill
               || states.nextLesson);
}

bool JosekiStudyNextStepPanel::hasStartDrillFocus() const { return m_startDrill->hasFocus(); }
void JosekiStudyNextStepPanel::focusStartDrill() { m_startDrill->setFocus(); }
void JosekiStudyNextStepPanel::focusNextQuestion() { m_nextQuestion->setFocus(); }

// ---- 反撃手順 ----

JosekiStudyRefutationBar::JosekiStudyRefutationBar(QWidget* parent)
    : QFrame(parent)
{
    using Role = AppTheme::Role;
    setObjectName(QStringLiteral("josekiStudyRefutationBox"));
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    AppTheme::setRole(this, Role::WarningBanner);
    auto* column = createColumn(this, 6);
    column->setContentsMargins(8, 6, 8, 6);

    m_label = DialogUtils::wrappedLabel(QString(), this);
    column->addWidget(m_label);

    m_play = createButton(tr("反撃手順を盤で見る"), QStringLiteral("josekiStudyRefutationPlayBtn"), Role::SecondaryAction, this);
    m_back = createButton(tr("◀ 戻す"), QStringLiteral("josekiStudyRefutationPrevBtn"), Role::SecondaryAction, this);
    m_forward = createButton(tr("次へ ▶"), QStringLiteral("josekiStudyRefutationNextBtn"), Role::SecondaryAction, this);
    m_leave = createButton(tr("元の局面へ"), QStringLiteral("josekiStudyRefutationExitBtn"), Role::SecondaryAction, this);
    connect(m_play, &QPushButton::clicked, this, &JosekiStudyRefutationBar::playRequested);
    connect(m_back, &QPushButton::clicked, this, &JosekiStudyRefutationBar::backRequested);
    connect(m_forward, &QPushButton::clicked, this, &JosekiStudyRefutationBar::forwardRequested);
    connect(m_leave, &QPushButton::clicked, this, &JosekiStudyRefutationBar::leaveRequested);
    auto* row = new QHBoxLayout();
    for (QPushButton* button : {m_play, m_back, m_forward, m_leave}) row->addWidget(button);
    column->addLayout(row);
    hide();
}

void JosekiStudyRefutationBar::showReplay(const JosekiRefutationReplay& replay)
{
    if (replay.hasLine()) DialogUtils::setWrappedText(m_label, JosekiStudyStatusPresenter::refutation(replay));
    const bool active = replay.isActive();
    m_play->setVisible(!active);
    m_back->setVisible(active);
    m_forward->setVisible(active);
    m_leave->setVisible(active);
    m_back->setEnabled(replay.canGoBack());
    m_forward->setEnabled(replay.canGoForward());
    setVisible(replay.hasLine());
}

int JosekiStudyRefutationBar::buttonsWidth() const
{
    return m_back->sizeHint().width() + m_forward->sizeHint().width() + m_leave->sizeHint().width() + 2 * 6 + 16;
}

// ---- 変化とワナ ----

JosekiStudyVariationPanel::JosekiStudyVariationPanel(QWidget* parent)
    : QWidget(parent)
    , m_list(new ContentHeightListWidget(this))
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto* column = createColumn(this, 6);

    auto* heading = new QLabel(tr("この局面の変化・よくあるワナ"), this);
    heading->setTextFormat(Qt::PlainText);
    column->addWidget(heading);

    m_list->setObjectName(QStringLiteral("josekiStudyDetourList"));
    // 行の数だけの高さにし、多いときだけ一覧の中でスクロールする
    m_list->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // 文の長さで側面を広げない
    m_list->setMinimumHeight(60);
    m_list->setMaximumHeight(260);
    m_list->setSpacing(2);
    // 項目ごとのスクロールでは、1項目が一覧より高いときに続きを読めない
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setWordWrap(true);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_list, &QListWidget::itemClicked, this, &JosekiStudyVariationPanel::onItemClicked);
    column->addWidget(m_list);

    m_leave = createButton(tr("本筋へ戻る"), QStringLiteral("josekiStudyLeaveDetourBtn"),
                           AppTheme::Role::SecondaryAction, this);
    connect(m_leave, &QPushButton::clicked, this, &JosekiStudyVariationPanel::leaveRequested);
    column->addWidget(m_leave);
    hide();
}

void JosekiStudyVariationPanel::showVariations(const JosekiStudySession& session)
{
    m_list->clear();
    const auto options = session.detourOptions();
    const QString sfen = session.currentSfen();
    for (const auto& option : options) {
        // 選ぶ前に比べられるように、理由も並べる。押すと盤で見られることは、ほかの画面と同じ盤の印で示す
        QString label = (option.isMistake ? tr("[ワナ] ") : tr("[変化] "))
            + JosekiStudyStatusPresenter::moveLabel(sfen, option.usiMove);
        if (!option.note.isEmpty()) label += QLatin1Char('\n') + option.note;
        auto* item = new QListWidgetItem(BoardIcon::forDialogButton(), label, m_list);
        item->setData(Qt::UserRole, option.usiMove);
        item->setToolTip(tr("この手を盤で見ます。"));
    }
    const bool hasOptions = !options.isEmpty();
    const bool away = session.isInDetour() || session.isInBranch();
    m_list->setVisible(hasOptions);
    if (hasOptions) m_list->doItemsLayout(); // 描く前に、理由の行数に合わせた高さにする
    m_leave->setVisible(away);
    setVisible(session.mode() == JosekiStudySession::Mode::Guided && (hasOptions || away));
}

void JosekiStudyVariationPanel::onItemClicked(QListWidgetItem* item)
{
    if (item) emit variationRequested(item->data(Qt::UserRole).toString());
}
