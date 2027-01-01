/// @file coachsession.cpp
/// @brief 指導盤で1つの局面を考える進行の実装

#include "coachsession.h"

#include <utility>

namespace {

const MoveLesson* pointerTo(const std::optional<MoveLesson>& lesson)
{
    return lesson ? &*lesson : nullptr;
}

} // namespace

CoachSession::CoachSession(QObject* parent)
    : QObject(parent)
    , m_analyzer(new JosekiDeviationAnalyzer(this))
{
    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisReady, this, &CoachSession::onResult);
    connect(m_analyzer, &JosekiDeviationAnalyzer::analysisFailed, this, &CoachSession::onFailure);
}

void CoachSession::restart(const QString& sfen, bool review, bool playing, bool waiting)
{
    m_analyzer->cancel();
    m_progress = {};
    m_sfen = sfen;
    m_review = review;
    m_playing = playing;
    m_waiting = waiting;
    emit restarted();
}

void CoachSession::follow(const QString& sfen, bool playing, bool waiting)
{
    restart(sfen, false, playing, waiting);
    emit changed();
}

bool CoachSession::isFollowing(const QString& sfen, bool playing, bool waiting) const
{
    return !m_review && m_sfen == sfen && m_playing == playing && m_waiting == waiting;
}

void CoachSession::explain(const MoveLesson& candidate, const std::optional<MoveLesson>& other)
{
    restart(candidate.sfens.first(), true, false, false);
    m_progress.candidate = candidate;
    m_progress.alternative = other;
    m_progress.level = CoachSnapshot::kAnswerLevel;
    emit changed();
}

void CoachSession::reset()
{
    m_analyzer->cancel();
    m_progress = {};
    m_sfen.clear();
    emit changed();
}

void CoachSession::nextHint()
{
    if (m_progress.level == CoachSnapshot::kAnswerLevel) follow(QString(m_sfen), m_playing, false);
    else showLevel(m_progress.level + 1);
}

void CoachSession::showAnswer()
{
    showLevel(CoachSnapshot::kAnswerLevel);
}

void CoachSession::showLevel(int level)
{
    if (!m_progress.candidate) {
        search(level);
        return;
    }
    m_progress.level = level;
    select(false);
}

void CoachSession::tryMove(const QString& move)
{
    search(CoachSnapshot::kAnswerLevel, move);
}

void CoachSession::search(int level, const QString& trial)
{
    if (m_sfen.isEmpty() || m_waiting || m_review) return;
    m_progress = {};
    m_progress.level = level;
    m_progress.trial = trial;
    m_progress.searching = true;
    emit changed();
    m_analyzer->coach(m_sfen, trial);
}

void CoachSession::onFailure(const QString& message)
{
    m_progress = {};
    m_progress.failure = message;
    emit changed();
}

void CoachSession::onResult(const JosekiDeviationAnalyzer::Result& result)
{
    if (result.beforeSfen != m_sfen || m_review || m_waiting) return;
    auto candidate = MoveLesson::make(m_sfen, result.bestPv);
    if (!candidate) {
        onFailure(tr("この局面では候補手を取得できません。"));
        return;
    }
    m_progress.searching = false;
    m_progress.trialMatches = m_progress.trial == candidate->moves.first();
    m_progress.candidate = std::move(candidate);
    if (!m_progress.trial.isEmpty() && !m_progress.trialMatches) {
        m_progress.alternative = MoveLesson::make(m_sfen, QStringList{m_progress.trial} + result.refutationPv);
        m_progress.alternativeSelected = m_progress.alternative.has_value();
        m_progress.candidateScore = result.beforeScore;
        m_progress.trialScore = result.afterScore;
    }
    emit changed();
}

void CoachSession::selectCandidate()
{
    if (m_progress.candidate) select(false);
}

void CoachSession::selectAlternative()
{
    if (m_progress.alternative) select(true);
}

void CoachSession::select(bool alternative)
{
    m_progress.alternativeSelected = alternative;
    m_progress.example.reset();
    emit changed();
}

bool CoachSession::showExample()
{
    const MoveLesson* selected = selectedLesson();
    if (!selected) return false;
    auto line = MoveLesson::make(m_sfen, QStringList{selected->moves.first()} + selected->effect.rookDefense);
    if (!line) return false;
    m_progress.example = std::move(line);
    emit changed();
    return true;
}

const MoveLesson* CoachSession::candidate() const
{
    return pointerTo(m_progress.candidate);
}

const MoveLesson* CoachSession::alternative() const
{
    return pointerTo(m_progress.alternative);
}

const MoveLesson* CoachSession::selectedLesson() const
{
    return m_progress.alternativeSelected ? alternative() : candidate();
}

const MoveLesson* CoachSession::shownLesson() const
{
    if (m_progress.level != CoachSnapshot::kAnswerLevel) return nullptr;
    return m_progress.example ? pointerTo(m_progress.example) : selectedLesson();
}

CoachSnapshot CoachSession::snapshot() const
{
    using State = CoachSnapshot::State;
    CoachSnapshot snap;
    snap.canCoach = true;
    snap.open = true;
    snap.sfen = m_sfen;
    snap.review = m_review;
    snap.playing = m_playing;
    if (m_waiting) {
        snap.state = State::Waiting;
    } else if (m_progress.searching) {
        snap.state = State::Analyzing;
    } else if (!m_progress.candidate) {
        snap.state = State::Ready;
    } else {
        snap.state = shownLesson() ? State::Explained : State::Hint;
        snap.hintLevel = m_progress.level;
        snap.candidate = m_progress.candidate;
        if (shownLesson()) {
            snap.alternative = m_progress.alternative;
            snap.alternativeSelected = m_progress.alternativeSelected;
        }
    }
    return snap;
}
