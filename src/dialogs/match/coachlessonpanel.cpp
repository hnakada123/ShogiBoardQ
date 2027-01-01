/// @file coachlessonpanel.cpp
/// @brief 指導盤の「解説」タブの実装

#include "coachlessonpanel.h"

#include "apptheme.h"
#include "coachsession.h"
#include "coachstatuspresenter.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {

QPushButton* button(const char* name, const QString& text, QWidget* parent,
                    AppTheme::Role role = AppTheme::Role::SecondaryAction)
{
    auto* b = new QPushButton(text, parent);
    b->setObjectName(QLatin1String(name));
    AppTheme::setRole(b, role);
    return b;
}

} // namespace

CoachLessonPanel::CoachLessonPanel(QWidget* parent)
    : QWidget(parent)
    , m_status(new QLabel(this))
    , m_title(new QLabel(this))
    , m_notes(new QTextBrowser(this))
    , m_hint(button("coachHint", tr("ヒント"), this, AppTheme::Role::PrimaryAction))
    , m_answer(button("coachAnswer", tr("この手の意味"), this))
    , m_candidate(button("coachCandidate", tr("候補手"), this, AppTheme::Role::SegmentButton))
    , m_alternative(button("coachAlternative", tr("試した手"), this, AppTheme::Role::SegmentButton))
    , m_example(button("coachExample", tr("受けの例"), this))
    , m_replay(button("coachReplay", tr("手順を再生"), this))
{
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_status, AppTheme::Role::MutedText);
    m_title->setObjectName(QStringLiteral("coachTitle"));
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    AppTheme::setRole(m_title, AppTheme::Role::AccentBoldText);
    auto titleFont = m_title->font();
    titleFont.setPointSize(titleFont.pointSize() + 3);
    m_title->setFont(titleFont);
    m_notes->setObjectName(QStringLiteral("coachNotes"));
    m_notes->setOpenLinks(false);
    m_notes->setMinimumSize(260, 120);
    m_candidate->setCheckable(true);
    m_alternative->setCheckable(true);

    auto* ask = new QHBoxLayout;
    ask->addWidget(m_hint);
    ask->addWidget(m_answer);
    auto* choose = new QHBoxLayout;
    choose->addWidget(m_candidate);
    choose->addWidget(m_alternative);
    auto* controls = new QHBoxLayout;
    controls->addWidget(m_replay);
    controls->addWidget(m_example);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(10);
    layout->addWidget(m_status);
    layout->addLayout(ask);
    layout->addLayout(choose);
    layout->addWidget(m_title);
    layout->addWidget(m_notes, 1);
    layout->addLayout(controls);

    connect(m_hint, &QPushButton::clicked, this, &CoachLessonPanel::hintRequested);
    connect(m_answer, &QPushButton::clicked, this, &CoachLessonPanel::answerRequested);
    connect(m_candidate, &QPushButton::clicked, this, &CoachLessonPanel::candidateRequested);
    connect(m_alternative, &QPushButton::clicked, this, &CoachLessonPanel::alternativeRequested);
    connect(m_example, &QPushButton::clicked, this, &CoachLessonPanel::exampleRequested);
    connect(m_replay, &QPushButton::clicked, this, &CoachLessonPanel::replayRequested);
}

void CoachLessonPanel::setReplaying(bool replaying)
{
    m_replay->setText(replaying ? tr("停止") : tr("手順を再生"));
}

void CoachLessonPanel::refresh(const CoachSession& session)
{
    if (session.position().isEmpty()) {
        m_title->clear();
        m_notes->clear();
        return;
    }
    const MoveLesson* lesson = session.shownLesson();
    const bool comparing = lesson && session.alternative();
    m_status->setText(CoachStatusPresenter::status(session));
    m_title->setText(CoachStatusPresenter::title(session));
    m_notes->setPlainText(CoachStatusPresenter::notes(session));
    // 調べている間は押せないので、終わって次にすることが決まるまで文を変えない
    if (!session.isSearching()) m_hint->setText(CoachStatusPresenter::hintAction(session));
    m_hint->setVisible(!session.isReview());
    m_hint->setEnabled(session.canAsk());
    m_answer->setVisible(!session.isReview());
    m_answer->setEnabled(session.canAsk());
    m_candidate->setVisible(comparing);
    m_candidate->setChecked(!session.isAlternativeSelected());
    m_alternative->setVisible(comparing);
    m_alternative->setChecked(session.isAlternativeSelected());
    m_alternative->setText(CoachStatusPresenter::alternativeName(session));
    m_example->setVisible(lesson && !lesson->effect.rookDefense.isEmpty());
    m_replay->setVisible(lesson != nullptr);
}
