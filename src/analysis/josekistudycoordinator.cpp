/// @file josekistudycoordinator.cpp
/// @brief 定跡学習の進行の実装

#include "josekistudycoordinator.h"

#include <algorithm>
#include <utility>

namespace {
constexpr int kReplyDelayMs = 350;
}

JosekiStudyCoordinator::JosekiStudyCoordinator(QObject* parent)
    : QObject(parent)
    , m_session(new JosekiStudySession(this))
    , m_analyzer(new JosekiDeviationAnalyzer(this))
{
    m_replyTimer.setSingleShot(true);
    m_replyTimer.setInterval(kReplyDelayMs);
    connect(&m_replyTimer, &QTimer::timeout, this, &JosekiStudyCoordinator::onReplyTimeout);

    connect(m_session, &JosekiStudySession::boardUpdated, this, &JosekiStudyCoordinator::onSessionBoardUpdated);
    connect(m_session, &JosekiStudySession::feedbackChanged, this, &JosekiStudyCoordinator::onSessionFeedbackChanged);
    connect(m_session, &JosekiStudySession::stateChanged, this, &JosekiStudyCoordinator::stateChanged);
    connect(m_session, &JosekiStudySession::opponentReplyPending,
            this, &JosekiStudyCoordinator::onOpponentReplyPending);
    connect(m_session, &JosekiStudySession::lessonCompleted,
            this, &JosekiStudyCoordinator::onSessionLessonCompleted);

    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisStarted, this, &JosekiStudyCoordinator::onAnalysisStarted);
    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisReady, this, &JosekiStudyCoordinator::onAnalysisReady);
    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisFailed, this, &JosekiStudyCoordinator::onAnalysisFailed);
}

JosekiStudyCoordinator::~JosekiStudyCoordinator()
{
    stopBackgroundWork();
}

// ---- 教材を始める ----

void JosekiStudyCoordinator::startCourse(const JosekiCourse& course, const QString& lessonId,
                                         JosekiStudyProgressRepository* progressRepo, const QString& localeCode)
{
    resetTransientState();
    m_origin = Origin::Course;
    m_review.reset();
    m_course = course;
    m_progressRepo = progressRepo;
    m_localeCode = localeCode;
    const auto lesson = std::find_if(m_course.lessons.cbegin(), m_course.lessons.cend(),
                                     [&lessonId](const JosekiLesson& l) { return l.id == lessonId; });
    m_lessonIndex = lesson == m_course.lessons.cend()
        ? 0 : static_cast<int>(lesson - m_course.lessons.cbegin());
    // 画面は使い回すので、前回ドリルで終えていても解説から始める
    m_session->setMode(JosekiStudySession::Mode::Guided);
    selectLesson(m_lessonIndex);
}

void JosekiStudyCoordinator::startBook(std::unique_ptr<JosekiStudySource> source,
                                       JosekiStudyProgressRepository* progressRepo, JosekiStudySession::Mode mode)
{
    if (!source) return;
    resetTransientState();
    m_origin = Origin::Book;
    m_review.reset();
    m_progressRepo = progressRepo;
    m_session->setMode(mode);
    showSource(std::move(source));
}

void JosekiStudyCoordinator::startDueReview(const QList<JosekiReview::Item>& items,
                                            JosekiStudyProgressRepository* progressRepo)
{
    if (items.isEmpty()) return;
    m_origin = Origin::DueReview;
    m_lessonToResume.reset();
    m_progressRepo = progressRepo;
    m_review.emplace(items);
    showQuestion();
}

void JosekiStudyCoordinator::startPracticalDrill(const QList<JosekiReview::Item>& items,
                                                 JosekiStudyProgressRepository* progressRepo)
{
    if (items.isEmpty()) return;
    m_origin = Origin::PracticalDrill;
    m_lessonToResume.reset();
    m_progressRepo = progressRepo;
    m_review.emplace(items);
    showQuestion();
}

void JosekiStudyCoordinator::selectLesson(int index)
{
    if (m_origin != Origin::Course || index < 0 || index >= m_course.lessons.size()) return;
    resetTransientState();
    m_review.reset();
    m_lessonIndex = index;
    showSource(std::make_shared<CoursePackStudySource>(m_course, m_course.lessons.at(index).id, m_localeCode));
}

bool JosekiStudyCoordinator::hasNextLesson() const
{
    return m_origin == Origin::Course && m_lessonIndex + 1 < m_course.lessons.size();
}

void JosekiStudyCoordinator::goToNextLesson()
{
    if (!hasNextLesson()) return;
    resetTransientState();
    m_review.reset();
    // 初めてのレッスンなので解説から始める
    m_session->setMode(JosekiStudySession::Mode::Guided);
    selectLesson(m_lessonIndex + 1);
}

void JosekiStudyCoordinator::showSource(std::shared_ptr<const JosekiStudySource> source)
{
    m_session->setSource(std::move(source), m_progressRepo);
    emit sourceChanged();
}

void JosekiStudyCoordinator::stopBackgroundWork()
{
    m_replyTimer.stop();
    m_analyzer->cancel();
}

void JosekiStudyCoordinator::resetTransientState()
{
    m_replyTimer.stop();
    clearOffBookMove();
    leaveRefutation();
}

void JosekiStudyCoordinator::clearOffBookMove()
{
    m_offBookBeforeSfen.clear();
    m_offBookMoveUsi.clear();
    m_analysis.reset();
    if (m_analyzer->isRunning()) m_analyzer->cancel();
}

// ---- モードと解説の手順 ----

void JosekiStudyCoordinator::setMode(JosekiStudySession::Mode mode)
{
    if (mode == m_session->mode()) {
        // 選んであるモードを押しただけなら、学習はそのまま続ける（相手の応手も止めない）
        leaveRefutation();
        return;
    }
    resetTransientState();
    m_session->setMode(mode);
}

void JosekiStudyCoordinator::restart()
{
    resetTransientState();
    m_session->restart();
}

void JosekiStudyCoordinator::goFirst() { leaveRefutation(); m_session->goFirst(); }
void JosekiStudyCoordinator::goPrevious() { leaveRefutation(); m_session->goPrevious(); }
void JosekiStudyCoordinator::goNext() { leaveRefutation(); m_session->goNext(); }
void JosekiStudyCoordinator::goLast() { leaveRefutation(); m_session->goLast(); }
void JosekiStudyCoordinator::seekPly(int ply) { leaveRefutation(); m_session->seekPly(ply); }
void JosekiStudyCoordinator::enterDetour(const QString& usiMove) { leaveRefutation(); m_session->enterDetour(usiMove); }
void JosekiStudyCoordinator::leaveDetour() { leaveRefutation(); m_session->leaveDetour(); }

void JosekiStudyCoordinator::stepBack()
{
    if (m_refutation.isActive()) refutationBack();
    else if (controlStates().previous) goPrevious();
}

void JosekiStudyCoordinator::stepForward()
{
    if (m_refutation.isActive()) refutationForward();
    else if (m_review) goToNextQuestion();
    else if (controlStates().next) goNext();
}

// ---- ドリル ----

bool JosekiStudyCoordinator::submitMove(const UsiMove& move)
{
    using Outcome = JosekiStudySession::MoveOutcome;
    const QString beforeSfen = m_session->currentSfen();
    clearOffBookMove();
    const Outcome outcome = m_session->submitMove(move).outcome;
    if (outcome == Outcome::OffBook) {
        m_offBookBeforeSfen = beforeSfen;
        m_offBookMoveUsi = move.toString();
        emit stateChanged();
        if (m_autoAnalyze && m_analyzer->isAvailable()) analyzeOffBookMove();
    }
    return outcome == Outcome::Correct || outcome == Outcome::CorrectAlternative || outcome == Outcome::Transposition;
}

void JosekiStudyCoordinator::onOpponentReplyPending()
{
    if (!m_refutation.isActive()) m_replyTimer.start();
}

void JosekiStudyCoordinator::onReplyTimeout()
{
    if (!m_refutation.isActive()) m_session->applyOpponentReply();
}

void JosekiStudyCoordinator::onSessionBoardUpdated(const QString& sfen, const QString& lastMoveUsi, bool playSound)
{
    if (!m_refutation.isActive()) emit boardChanged(sfen, lastMoveUsi, playSound);
}

void JosekiStudyCoordinator::onSessionFeedbackChanged(const JosekiStudySession::Feedback& feedback)
{
    leaveRefutation();
    m_refutation.setLine(feedback.refutationStartSfen, feedback.refutationPv, JosekiRefutationReplay::Origin::Lesson);
    emit feedbackChanged(feedback);
}

void JosekiStudyCoordinator::onSessionLessonCompleted()
{
    if (m_review) m_review->answer(m_session->missedPositions().isEmpty());
    emit lessonCompleted();
}

// ---- 定跡外の手の解析 ----

void JosekiStudyCoordinator::setAnalyzerEngine(const QString& enginePath, int thinkMs)
{
    m_analyzer->setEnginePathOverride(enginePath);
    m_analyzer->setThinkMs(thinkMs);
    emit stateChanged();
}

void JosekiStudyCoordinator::analyzeOffBookMove()
{
    if (m_offBookBeforeSfen.isEmpty() || m_offBookMoveUsi.isEmpty()) return;
    m_analyzer->start(m_offBookBeforeSfen, m_offBookMoveUsi);
}

bool JosekiStudyCoordinator::hasUnrevealedBestMove() const
{
    return m_analysis && !m_bestMoveRevealed && !m_analysis->bestMoveUsi.isEmpty();
}

void JosekiStudyCoordinator::revealBestMove()
{
    m_bestMoveRevealed = true;
    emit stateChanged();
}

void JosekiStudyCoordinator::onAnalysisStarted()
{
    m_analysis.reset();
    emit analysisStarted();
    emit stateChanged();
}

void JosekiStudyCoordinator::onAnalysisReady(const JosekiDeviationAnalyzer::Result& result)
{
    m_analysis = result;
    m_bestMoveRevealed = false;
    if (!result.refutationPv.isEmpty()) {
        leaveRefutation();
        m_refutation.setLine(result.afterSfen, result.refutationPv, JosekiRefutationReplay::Origin::Engine);
    }
    emit analysisReady(result);
    emit stateChanged();
}

void JosekiStudyCoordinator::onAnalysisFailed(const QString& reason)
{
    emit analysisFailed(reason);
    emit stateChanged();
}

// ---- 復習 ----

void JosekiStudyCoordinator::showQuestion()
{
    if (!m_review || m_review->isFinished()) return;
    resetTransientState();
    m_review->next();
    m_session->setMode(JosekiStudySession::Mode::Drill);
    showSource(std::make_shared<JosekiReview::QuestionSource>(m_review->current()));
}

bool JosekiStudyCoordinator::canGoToNextQuestion() const
{
    return m_review && m_review->isAnswered() && !m_review->isFinished();
}

void JosekiStudyCoordinator::goToNextQuestion()
{
    if (canGoToNextQuestion()) showQuestion();
}

void JosekiStudyCoordinator::retryMissed()
{
    const auto lesson = m_session->sharedSource();
    QList<JosekiReview::Item> items;
    const QList<JosekiStudySession::MissedPosition> missedPositions = m_session->missedPositions();
    for (const JosekiStudySession::MissedPosition& missed : missedPositions) {
        items.append({lesson, missed.position, missed.precedingMoveUsi});
    }
    if (items.isEmpty()) return;
    m_lessonToResume = lesson;
    m_review.emplace(items);
    showQuestion();
}

void JosekiStudyCoordinator::leaveReview()
{
    if (!m_review || !m_lessonToResume) return;
    resetTransientState();
    m_review.reset();
    showSource(std::exchange(m_lessonToResume, nullptr));
}

// ---- 反撃手順の再生 ----

void JosekiStudyCoordinator::playRefutation()
{
    if (!m_refutation.start()) return;
    m_replyTimer.stop();
    showRefutationPosition(true);
}

void JosekiStudyCoordinator::refutationBack()
{
    if (m_refutation.goBack()) showRefutationPosition(false);
}

void JosekiStudyCoordinator::refutationForward()
{
    if (m_refutation.goForward()) showRefutationPosition(true);
}

void JosekiStudyCoordinator::showRefutationPosition(bool playSound)
{
    emit boardChanged(m_refutation.currentSfen(), m_refutation.lastMoveUsi(), playSound);
    emit stateChanged();
}

void JosekiStudyCoordinator::leaveRefutation()
{
    if (!m_refutation.isActive()) return;
    m_refutation.stop();
    if (m_session->hasSource()) emit boardChanged(m_session->currentSfen(), m_session->lastMoveUsi(), false);
    emit stateChanged();
}

// ---- 操作できるもの ----

JosekiStudyCoordinator::ControlStates JosekiStudyCoordinator::controlStates() const
{
    ControlStates states;
    const bool guided = m_session->mode() == JosekiStudySession::Mode::Guided;
    const bool replaying = m_refutation.isActive();
    const bool detour = m_session->isInDetour();
    const int ply = m_session->currentPly();

    if (guided && !replaying) {
        const int length = m_session->guidedLineLength();
        states.first = states.previous = ply > 0 || detour;
        states.next = !detour && ply < length;
        states.last = detour || ply < length;
    }
    if (!guided) {
        states.hint = !replaying && m_session->acceptsLearnerMove() && m_session->hintLevel() < 2;
        states.restart = m_session->hasSource();
        states.analyze = !replaying && !m_offBookBeforeSfen.isEmpty() && !m_offBookMoveUsi.isEmpty()
            && m_analyzer->isAvailable() && !m_analyzer->isRunning();
    }
    states.nextQuestion = !replaying && canGoToNextQuestion();
    states.leaveReview = !replaying && m_review && m_lessonToResume;
    states.stepBackKey = guided || replaying;
    states.stepForwardKey = guided || replaying || canGoToNextQuestion();

    const bool lessonEnded = guided
        ? (!detour && !m_session->isInBranch() && m_session->mainLineLength() > 0 && ply == m_session->mainLineLength())
        : m_session->isCompleted();
    if (lessonEnded && !replaying && (!m_review || m_review->isFinished())) {
        // 解説を見終えたら、次のレッスンより先に、同じ手順を盤で指す練習を勧める
        states.startDrill = guided;
        states.nextLesson = hasNextLesson();
        if (!m_review) states.retryMissed = m_session->missedPositions().size();
    }
    return states;
}
