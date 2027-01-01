/// @file coachdialog.cpp
/// @brief 本譜に手を入れずに助言を段階的に示す

#include "coachdialog.h"

#include "apptheme.h"
#include "coachboard.h"
#include "coachchatpanel.h"
#include <QTabWidget>
#include "coachsettings.h"
#include "dialogfontscale.h"
#include "scoretext.h"
#include "sfenutils.h"

#include <QDialogButtonBox>
#include <QHideEvent>
#include <QLabel>
#include <QPushButton>
#include <QTextBrowser>
#include <QTimer>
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

CoachDialog::CoachDialog(QWidget* parent)
    : QDialog(parent)
    , m_board(new CoachBoard(this))
    , m_tabs(new QTabWidget(this))
    , m_chat(new CoachChatPanel(this))
    , m_analyzer(new JosekiDeviationAnalyzer(this))
    , m_timer(new QTimer(this))
    , m_status(new QLabel(this))
    , m_title(new QLabel(this))
    , m_notes(new QTextBrowser(this))
    , m_hint(button("coachHint", tr("ヒント"), this, AppTheme::Role::PrimaryAction))
    , m_answer(button("coachAnswer", tr("この手の意味"), this))
    , m_best(button("coachCandidate", tr("候補手"), this, AppTheme::Role::SegmentButton))
    , m_other(button("coachAlternative", tr("試した手"), this, AppTheme::Role::SegmentButton))
    , m_example(button("coachExample", tr("受けの例"), this))
    , m_play(button("coachReplay", tr("手順を再生"), this))
    , m_start(button("coachStart", tr("この局面から対局…"), this))
{
    setObjectName(QStringLiteral("coachDialog"));
    setWindowTitle(tr("指導対局・この手の意味"));
    m_timer->setInterval(1200);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_status, AppTheme::Role::MutedText);
    m_title->setObjectName(QStringLiteral("coachTitle"));
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    AppTheme::setRole(m_title, AppTheme::Role::AccentBoldText);
    auto font = m_title->font();
    font.setPointSize(font.pointSize() + 3);
    m_title->setFont(font);
    m_notes->setObjectName(QStringLiteral("coachNotes"));
    m_notes->setOpenLinks(false);
    m_notes->setMinimumSize(260, 120);
    m_best->setCheckable(true);
    m_other->setCheckable(true);
    auto* top = new QHBoxLayout;
    top->addWidget(m_hint);
    top->addWidget(m_answer);
    auto* choose = new QHBoxLayout;
    choose->addWidget(m_best);
    choose->addWidget(m_other);
    auto* controls = new QHBoxLayout;
    controls->addWidget(m_play);
    controls->addWidget(m_example);
    auto* side = new QVBoxLayout;
    side->setSpacing(10);
    side->addWidget(m_status);
    side->addLayout(top);
    side->addLayout(choose);
    side->addWidget(m_title);
    side->addWidget(m_notes, 1);
    side->addLayout(controls);
    auto* body = new QHBoxLayout;
    body->setSpacing(16);
    body->addWidget(m_board, 6);
    auto* lesson = new QWidget(this);
    lesson->setLayout(side);
    m_tabs->addTab(lesson, tr("解説"));
    m_tabs->addTab(m_chat, tr("AI に質問"));
    m_tabs->setTabEnabled(1, false);
    body->addWidget(m_tabs, 5);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("閉じる"));
    buttons->addButton(m_start, QDialogButtonBox::ActionRole);
    auto* root = new QVBoxLayout(this);
    root->addLayout(body, 1);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_start, &QPushButton::clicked, this, &CoachDialog::startGame);
    connect(m_hint, &QPushButton::clicked, this, &CoachDialog::nextHint);
    connect(m_answer, &QPushButton::clicked, this, &CoachDialog::showAnswer);
    connect(m_best, &QPushButton::clicked, this, &CoachDialog::selectCandidate);
    connect(m_other, &QPushButton::clicked, this, &CoachDialog::selectTrial);
    connect(m_example, &QPushButton::clicked, this, &CoachDialog::showExample);
    connect(m_play, &QPushButton::clicked, this, &CoachDialog::toggleReplay);
    connect(m_timer, &QTimer::timeout, this, &CoachDialog::advance);
    connect(m_board, &CoachBoard::trialRequested, this, &CoachDialog::tryMove);
    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisReady, this, &CoachDialog::onResult);
    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisFailed, this, &CoachDialog::onFailure);
    DialogFontScale::install(this, CoachSettings::font, {CoachSettings::size});
    // 質問欄の Return は送信専用。「閉じる」や盤面操作まで同時に実行させない。
    const auto pushButtons = findChildren<QPushButton*>();
    for (auto* control : pushButtons) {
        control->setAutoDefault(false);
        control->setDefault(false);
    }
}

void CoachDialog::startGame()
{
    if (m_start->isVisible()) emit startRequested(SfenUtils::sideToMove(m_sfen));
}

void CoachDialog::hideEvent(QHideEvent* event)
{
    // 最小化など、OS が隠したときは消さない（戻したときに続きを読める）
    if (!event->spontaneous()) reset();
    QDialog::hideEvent(event);
}

void CoachDialog::reset()
{
    stopReplay();
    m_analyzer->cancel();
    m_level = 0;
    m_tabs->setCurrentIndex(0);
    m_tabs->setTabEnabled(1, false);
    m_chat->setEvidence({});
    m_candidate.reset();
    m_alternative.reset();
    m_score.clear();
    m_trial.clear();
    m_sfen.clear();
    m_board->setTrialEnabled(false);
    m_notes->clear();
    m_title->clear();
}

bool CoachDialog::isFollowing(const QString& sfen, bool playing, bool waiting) const
{
    return !m_review && m_sfen == sfen && m_playing == playing && m_waiting == waiting;
}

void CoachDialog::setCanStart(bool canStart)
{
    m_start->setVisible(canStart);
}

void CoachDialog::follow(const QString& sfen, bool playing, bool waiting, bool canStart)
{
    reset();
    m_review = false;
    m_playing = playing;
    m_waiting = waiting;
    m_sfen = sfen;
    setCanStart(canStart);
    m_hint->setVisible(true);
    m_answer->setVisible(true);
    m_other->setText(tr("試した手"));
    m_board->setFlipped((SfenUtils::sideToMove(sfen) == Turn::White) != waiting);
    m_status->setText(playing ? tr("本番の手はメインの盤で指します。指導中も時計は進みます。")
                              : tr("ここで試した手は棋譜に残りません。"));
    updatePage();
}

void CoachDialog::explain(const MoveLesson& candidate, const std::optional<MoveLesson>& other)
{
    reset();
    m_review = true;
    m_playing = false;
    m_waiting = false;
    m_sfen = candidate.sfens.first();
    m_candidate = candidate;
    m_alternative = other;
    m_level = 4;
    m_board->setFlipped(SfenUtils::sideToMove(m_sfen) == Turn::White);
    m_status->setText(tr("選んだ手の解説です。矢印は次の手、色の付いたマスは注目点です。"));
    m_start->hide();
    m_hint->hide();
    m_answer->hide();
    m_other->setText(tr("実戦の手"));
    updatePage();
}

void CoachDialog::setBusy(bool busy)
{
    m_hint->setEnabled(!busy && !m_waiting);
    m_answer->setEnabled(!busy && !m_waiting);
    m_board->setTrialEnabled(!busy && !m_waiting && !m_review);
    m_start->setEnabled(!busy);
}

void CoachDialog::nextHint()
{
    if (m_level == 4) {
        follow(QString(m_sfen), m_playing, false, !m_start->isHidden());
        return;
    }
    ++m_level;
    if (!m_candidate) search();
    else updatePage();
}

void CoachDialog::showAnswer()
{
    m_level = 4;
    if (!m_candidate) search();
    else updatePage();
}

void CoachDialog::tryMove(const QString& move)
{
    m_level = 4;
    m_trial = move;
    search();
}

void CoachDialog::search()
{
    if (m_sfen.isEmpty() || m_waiting || m_review) return;
    stopReplay();
    m_candidate.reset();
    m_alternative.reset();
    m_score.clear();
    setBusy(true);
    m_tabs->setCurrentIndex(0);
    m_tabs->setTabEnabled(1, false);
    m_chat->setEvidence({});
    m_board->present(m_sfen, nullptr, 0);
    m_title->setText(tr("Shidare で調べています…"));
    m_notes->clear();
    m_best->hide();
    m_other->hide();
    m_play->hide();
    m_example->hide();
    m_analyzer->coach(m_sfen, m_trial);
}

void CoachDialog::onFailure(const QString& message)
{
    m_level = 0;
    setBusy(false);
    m_trial.clear();
    m_hint->setText(tr("ヒント"));
    m_title->setText(tr("解析を完了できませんでした"));
    m_notes->setPlainText(message);
}

void CoachDialog::onResult(const JosekiDeviationAnalyzer::Result& result)
{
    if (result.beforeSfen != m_sfen || m_review || m_waiting) return;
    m_candidate = MoveLesson::make(m_sfen, result.bestPv);
    if (!m_candidate) {
        onFailure(tr("この局面では候補手を取得できません。"));
        return;
    }
    if (!m_trial.isEmpty()) {
        if (m_trial == m_candidate->moves.first()) {
            m_score = tr("試した手は Shidare の候補手と一致しました。");
        } else {
            m_alternative = MoveLesson::make(m_sfen, QStringList{m_trial} + result.refutationPv);
            // 時間で止めた探索の最後の値には、ふつう上限・下限の印が付く。ほかの画面と同じく、目安として出す
            if (!result.beforeScore.isNone() && !result.afterScore.isNone())
                m_score = tr("指した側の評価値（目安）　候補手 %1 ／ 試した手 %2")
                    .arg(ScoreText::fromViewer(result.beforeScore), ScoreText::fromViewer(result.afterScore));
        }
    }
    updatePage();
    if (m_alternative) selectTrial();
}

void CoachDialog::updatePage()
{
    setBusy(false);
    const bool full = m_level == 4 && m_candidate.has_value();
    m_best->setVisible(full && m_alternative.has_value());
    m_other->setVisible(full && m_alternative.has_value());
    m_example->hide();
    m_play->hide();
    m_hint->setText(full ? tr("答えを隠す") : m_level > 0 ? tr("次のヒント") : tr("ヒント"));
    if (full) {
        selectCandidate();
        return;
    }
    m_board->present(m_sfen, m_candidate ? &*m_candidate : nullptr, m_level);
    if (!m_candidate) {
        m_title->setText(m_waiting ? tr("相手の手を待っています") : tr("どの手を指しますか？"));
        m_notes->setPlainText(m_waiting ? QString() :
            tr("この盤で一手試すと、Shidare の候補手と比べられます。\n\n「ヒント」は注目点、動かす駒、行き先の順に表示します。「この手の意味」で手順と解説を確認できます。"));
    } else {
        m_title->setText(tr("ヒント %1 / 3").arg(m_level));
        m_notes->setPlainText(m_level == 1 ? m_candidate->hint : m_level == 2 ? m_candidate->pieceHint
            : tr("青い矢印の手を考えてみましょう。"));
    }
}

void CoachDialog::selectCandidate()
{
    if (!m_candidate) return;
    m_best->setChecked(true);
    m_other->setChecked(false);
    present(*m_candidate);
}

void CoachDialog::selectTrial()
{
    if (!m_alternative) return;
    m_best->setChecked(false);
    m_other->setChecked(true);
    present(*m_alternative);
}

void CoachDialog::present(const MoveLesson& lesson)
{
    stopReplay();
    m_board->present(m_sfen, &lesson, 4);
    m_title->setText(lesson.title);
    QStringList parts{lesson.text()};
    if (m_alternative && m_candidate) {
        auto difference = MoveLesson::compareDefense(*m_candidate, *m_alternative);
        if (difference.isEmpty()) difference = MoveLesson::compareDefense(*m_alternative, *m_candidate);
        if (!difference.isEmpty()) parts << difference;
    }
    if (lesson.moves.size() > 1) parts << tr("想定手順\n%1").arg(lesson.line());
    if (!m_score.isEmpty()) parts << m_score;
    if (!m_review) parts << tr("最初の局面に戻すと、別の手を試せます。");
    m_notes->setPlainText(parts.join(QStringLiteral("\n\n")));
    QString evidence = m_sfen + QLatin1Char('\n') + lesson.title + QLatin1Char('\n')
        + lesson.text() + QLatin1Char('\n') + lesson.line();
    if (m_alternative && m_candidate) {
        const auto& other = m_other->isChecked() ? *m_candidate : *m_alternative;
        evidence += QStringLiteral("\n") + tr("比較する手") + QLatin1Char('\n') + other.title
            + QLatin1Char('\n') + other.text() + QLatin1Char('\n') + other.line();
    }
    m_chat->setEvidence(evidence);
    m_tabs->setTabEnabled(1, true);
    m_tabs->setCurrentIndex(0);
    m_example->setVisible(!lesson.effect.rookDefense.isEmpty());
    m_play->show();
}

void CoachDialog::showExample()
{
    const auto& selected = m_other->isChecked() ? m_alternative : m_candidate;
    if (!selected) return;
    const auto line = MoveLesson::make(m_sfen, QStringList{selected->moves.first()} + selected->effect.rookDefense);
    if (!line) return;
    present(*line);
    m_notes->setPlainText(line->reasons.join(QLatin1Char('\n')));
    toggleReplay();
}

void CoachDialog::toggleReplay()
{
    if (m_timer->isActive()) {
        stopReplay();
    } else {
        if (m_board->currentIndex() + 1 >= m_board->count()) m_board->goFirst();
        m_play->setText(tr("停止"));
        m_timer->start();
        advance();
    }
}

void CoachDialog::advance()
{
    m_board->goForward();
    if (m_board->currentIndex() + 1 >= m_board->count()) stopReplay();
}

void CoachDialog::stopReplay()
{
    m_timer->stop();
    m_play->setText(tr("手順を再生"));
}

CoachSnapshot CoachDialog::snapshot() const
{
    CoachSnapshot snap;
    snap.canCoach = true;
    snap.open = true;
    snap.sfen = m_sfen;
    snap.review = m_review;
    snap.playing = m_playing;

    if (m_waiting) {
        snap.state = CoachSnapshot::State::Waiting;
        return snap;
    }
    if (m_analyzer->isRunning()) {
        snap.state = CoachSnapshot::State::Analyzing;
        return snap;
    }
    if (m_level <= 0 || !m_candidate) {
        snap.state = CoachSnapshot::State::Ready;
        snap.hintLevel = 0;
        return snap;
    }
    if (m_level < 4) {
        snap.state = CoachSnapshot::State::Hint;
        snap.hintLevel = m_level;
        snap.candidate = m_candidate;
        return snap;
    }

    snap.state = CoachSnapshot::State::Explained;
    snap.hintLevel = 4;
    snap.alternativeSelected = m_alternative && m_other->isChecked();
    snap.candidate = m_candidate;
    snap.alternative = m_alternative;
    snap.scoreNote = m_score;
    snap.evidence = m_chat->evidence();
    return snap;
}
