/// @file coachdialog.cpp
/// @brief 指導盤の部品を並べ、進行につなぐ

#include "coachdialog.h"

#include "apptheme.h"
#include "coachboard.h"
#include "coachchatpanel.h"
#include "coachlessonpanel.h"
#include "coachsession.h"
#include "coachsettings.h"
#include "coachstatuspresenter.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "sfenutils.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
constexpr int kLessonTab = 0;
constexpr int kChatTab = 1;
} // namespace

CoachDialog::CoachDialog(QWidget* parent)
    : QDialog(parent, Qt::Window)
    , m_session(new CoachSession(this))
    , m_board(new CoachBoard(this))
    , m_tabs(new QTabWidget(this))
    , m_chat(new CoachChatPanel(this))
    , m_lesson(new CoachLessonPanel(this))
    , m_start(new QPushButton(tr("この局面から対局…"), this))
{
    setObjectName(QStringLiteral("coachDialog"));
    setWindowTitle(tr("指導対局・この手の意味"));
    m_start->setObjectName(QStringLiteral("coachStart"));
    AppTheme::setRole(m_start, AppTheme::Role::SecondaryAction);
    m_tabs->insertTab(kLessonTab, m_lesson, tr("解説"));
    m_tabs->insertTab(kChatTab, m_chat, tr("AI に質問"));
    m_tabs->setTabEnabled(kChatTab, false);
    auto* body = new QHBoxLayout;
    body->setSpacing(16);
    body->addWidget(m_board, 6);
    body->addWidget(m_tabs, 5);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("閉じる"));
    buttons->addButton(m_start, QDialogButtonBox::ActionRole);
    auto* root = new QVBoxLayout(this);
    root->addLayout(body, 1);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connectParts();
    DialogFontScale::install(this, CoachSettings::font, {CoachSettings::size});
    // 質問欄の Return は送信専用。「閉じる」や盤面操作まで同時に実行させない。
    const auto pushButtons = findChildren<QPushButton*>();
    for (auto* control : pushButtons) {
        control->setAutoDefault(false);
        control->setDefault(false);
    }
}

void CoachDialog::connectParts()
{
    connect(m_session, &CoachSession::restarted, this, &CoachDialog::onRestarted);
    connect(m_session, &CoachSession::changed, this, &CoachDialog::refresh);
    connect(m_board, &CoachBoard::trialRequested, m_session, &CoachSession::tryMove);
    connect(m_board, &CoachBoard::replayingChanged, m_lesson, &CoachLessonPanel::setReplaying);
    connect(m_lesson, &CoachLessonPanel::hintRequested, m_session, &CoachSession::nextHint);
    connect(m_lesson, &CoachLessonPanel::answerRequested, m_session, &CoachSession::showAnswer);
    connect(m_lesson, &CoachLessonPanel::candidateRequested, m_session, &CoachSession::selectCandidate);
    connect(m_lesson, &CoachLessonPanel::alternativeRequested, m_session, &CoachSession::selectAlternative);
    connect(m_lesson, &CoachLessonPanel::exampleRequested, this, &CoachDialog::showExample);
    connect(m_lesson, &CoachLessonPanel::replayRequested, m_board, &CoachBoard::toggleReplay);
    connect(m_start, &QPushButton::clicked, this, &CoachDialog::startGame);
}

void CoachDialog::startGame()
{
    if (m_start->isVisible()) emit startRequested(SfenUtils::sideToMove(position()));
}

void CoachDialog::showExample()
{
    if (m_session->showExample()) m_board->startReplay();
}

void CoachDialog::setVisible(bool visible)
{
    // 親（本体）のあるダイアログは、OS がいつも本体の前面に置き、盤を前面に出せない
    if (visible) DialogUtils::makeIndependentWindow(this);
    QDialog::setVisible(visible);
}

void CoachDialog::hideEvent(QHideEvent* event)
{
    // 最小化など、OS が隠したときは消さない（戻したときに続きを読める）
    if (!event->spontaneous()) m_session->reset();
    QDialog::hideEvent(event);
}

void CoachDialog::follow(const QString& sfen, bool playing, bool waiting, bool canStart)
{
    setCanStart(canStart);
    m_session->follow(sfen, playing, waiting);
}

bool CoachDialog::isFollowing(const QString& sfen, bool playing, bool waiting) const
{
    return m_session->isFollowing(sfen, playing, waiting);
}

void CoachDialog::setCanStart(bool canStart)
{
    m_start->setVisible(canStart);
}

void CoachDialog::explain(const MoveLesson& candidate, const std::optional<MoveLesson>& other)
{
    setCanStart(false);
    m_session->explain(candidate, other);
}

QString CoachDialog::position() const
{
    return m_session->position();
}

void CoachDialog::onRestarted()
{
    // 同じ手の解説を開き直したときも、前の質問は残さない
    m_chat->setEvidence({});
    // 考える人の側（相手の手を待つ間は、待っている側）を手前にする
    m_board->setFlipped((SfenUtils::sideToMove(position()) == Turn::White) != m_session->isWaiting());
}

void CoachDialog::refresh()
{
    const MoveLesson* lesson = m_session->shownLesson();
    m_lesson->refresh(*m_session);
    m_start->setEnabled(!m_session->isSearching());
    m_chat->setEvidence(CoachStatusPresenter::evidence(*m_session));
    m_tabs->setCurrentIndex(kLessonTab);
    m_tabs->setTabEnabled(kChatTab, lesson != nullptr);
    m_board->setTrialEnabled(m_session->canTry());
    if (position().isEmpty()) m_board->stopReplay();
    else m_board->present(position(), lesson ? lesson : m_session->candidate(), m_session->level());
}

CoachSnapshot CoachDialog::snapshot() const
{
    CoachSnapshot snap = m_session->snapshot();
    if (snap.state == CoachSnapshot::State::Explained) {
        snap.scoreNote = CoachStatusPresenter::scoreNote(*m_session);
        snap.evidence = CoachStatusPresenter::evidence(*m_session);
    }
    return snap;
}
