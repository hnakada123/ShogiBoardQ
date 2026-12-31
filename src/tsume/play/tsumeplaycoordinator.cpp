/// @file tsumeplaycoordinator.cpp
/// @brief 詰将棋対局画面のドメインサービス統括コーディネータの実装

#include "tsumeplaycoordinator.h"

#include "boardcoordinates.h"
#include "shogiposition.h"
#include "tsumeanalysisservice.h"
#include "usimove.h"

#include <algorithm>

TsumePlayCoordinator::TsumePlayCoordinator(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_ownedService(sharedService ? nullptr : new TsumeAnalysisService(this))
    , m_service(sharedService ? sharedService : m_ownedService)
    , m_session(new TsumeGameSession(m_service, this))
    , m_replay(new TsumeLineReplay(m_service, this))
    , m_survey(new TsumeReplySurvey(m_service, this))
    , m_hint(new TsumeHint(m_service, this))
    , m_pieceRole(new TsumePieceRole(m_service, this))
{
    connect(m_session, &TsumeGameSession::positionChanged, this, &TsumePlayCoordinator::onSessionPositionChanged);
    connect(m_session, &TsumeGameSession::stateChanged, this, &TsumePlayCoordinator::onSessionStateChanged);
    connect(m_session, &TsumeGameSession::finished, this, &TsumePlayCoordinator::onSessionFinished);
    connect(m_session, &TsumeGameSession::moveRejected, this, &TsumePlayCoordinator::onSessionMoveRejected);
    connect(m_replay, &TsumeLineReplay::positionChanged, this, &TsumePlayCoordinator::onReplayPositionChanged);
    connect(m_replay, &TsumeLineReplay::stateChanged, this, &TsumePlayCoordinator::onReplayStateChanged);
    connect(m_hint, &TsumeHint::changed, this, &TsumePlayCoordinator::onHintChanged);
}

TsumePlayCoordinator::~TsumePlayCoordinator()
{
    cancelAll();
}

void TsumePlayCoordinator::configureProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                                            TsumeEvaluationCache* cache, TsumeProgressRepository* repository,
                                            int timeoutMs)
{
    m_mode = Mode::Playing;
    m_problem = problem;
    m_number = number;
    m_repository = repository;
    m_timeLimitMs = timeoutMs;
    m_lastOutcome.reset();
    m_lastOutcomeRemaining = 0;
    m_moveRejected = false;

    cancelAll();
    if (m_service) m_service->configure(enginePath, cache);

    m_replay->configure(problem.sfen, enginePath, cache);
    m_survey->configure(enginePath, cache);
    m_hint->configure(enginePath, cache);
    m_pieceRole->configure(enginePath, cache);
    m_session->setTimeLimit(timeoutMs);
    m_session->configureEngine(enginePath, cache, repository);
    restartProblem();
}

void TsumePlayCoordinator::restartProblem()
{
    if (m_problem.sfen.isEmpty()) return;
    m_mode = Mode::Playing;
    m_totalPlies = 0;
    m_lastOutcome.reset();
    m_lastOutcomeRemaining = 0;
    m_moveRejected = false;
    m_replay->cancel();
    m_survey->cancel();
    m_pieceRole->cancel();
    m_hint->clear();
    emit reviewWindowsShouldClose();
    // 指せない問題（判定器が読めない局面）は、問題の局面を見せるだけにする（前の問題の盤を残さない）。
    // 局面を先に見せてから始める（始められなかった知らせを、局面の入れ替えで消さない）
    if (!TsumeGameSession::readProblem(m_problem.sfen)) emit boardPositionChanged(m_problem.sfen, {});
    m_session->start(m_problem.sfen);
    emit stateChanged();
}

void TsumePlayCoordinator::setTimeLimitMs(int timeoutMs)
{
    m_timeLimitMs = timeoutMs;
    m_session->setTimeLimit(timeoutMs);
}

void TsumePlayCoordinator::cancelAll()
{
    m_replay->cancel();
    m_survey->cancel();
    m_pieceRole->cancel();
    m_hint->clear();
    m_session->cancel();
}

bool TsumePlayCoordinator::canReview() const
{
    return m_totalPlies > 0 && m_session->state() != TsumeGameSession::State::Thinking;
}

bool TsumePlayCoordinator::acceptsBoardInput() const
{
    return reviewing() ? m_replay->canBranch() : m_session->state() == TsumeGameSession::State::Ready;
}

void TsumePlayCoordinator::beginReviewMode()
{
    m_hint->clear();
    m_mode = Mode::Reviewing;
}

bool TsumePlayCoordinator::enterSolutionReview()
{
    if (!canReview()) return false;
    beginReviewMode();
    m_replay->showSolution(0, m_timeLimitMs);
    emit stateChanged();
    return true;
}

bool TsumePlayCoordinator::enterGameReview()
{
    if (reviewing() || !controlStates().examine) return false;
    beginReviewMode();
    m_replay->showGame(m_session->moves());
    emit stateChanged();
    return true;
}

void TsumePlayCoordinator::returnToGame()
{
    if (!reviewing()) return;
    m_mode = Mode::Playing;
    m_replay->cancel();
    m_survey->cancel();
    m_pieceRole->cancel();
    emit reviewWindowsShouldClose();
    emit boardPositionChanged(m_session->sfen(), {});
    emit stateChanged();
}

void TsumePlayCoordinator::seekReplay(int ply)
{
    if (!reviewing()) return;
    m_replay->seek(ply);
    emit stateChanged();
}

void TsumePlayCoordinator::leaveVariation()
{
    if (!reviewing()) return;
    m_replay->leaveVariation();
}

void TsumePlayCoordinator::chooseReply(int ply, const QString& move)
{
    if (!reviewing()) return;
    if (m_replay->currentPly() == ply + 1 && m_replay->moves().value(ply) == move) return;
    m_replay->playReplyAt(ply, move, m_timeLimitMs, m_survey->result(m_replay->positionAt(ply), move));
}

bool TsumePlayCoordinator::submitMove(const QString& usiMove)
{
    if (reviewing()) {
        const auto known = m_survey->result(m_replay->positionAt(m_replay->currentPly()), usiMove);
        if (m_replay->playReply(usiMove, m_timeLimitMs, known) == TsumeLineReplay::Reply::Rejected) return false;
        emit movePlayed();
        return true;
    }
    return m_session->play(usiMove);
}

void TsumePlayCoordinator::stopSearch()
{
    if (reviewing()) m_replay->cancel();
    else m_session->cancel();
}

void TsumePlayCoordinator::retrySearch()
{
    if (reviewing()) m_replay->retry(m_timeLimitMs);
    else m_session->retry();
}

void TsumePlayCoordinator::requestHint()
{
    if (m_session->state() != TsumeGameSession::State::Ready) return;
    m_hint->request(m_session->sfen(), m_session->knownNextMove(), m_timeLimitMs);
}

void TsumePlayCoordinator::clearHint()
{
    m_hint->clear();
}

void TsumePlayCoordinator::undo()
{
    m_session->undo();
}

bool TsumePlayCoordinator::surveyCurrentReplies()
{
    const int ply = reviewing() ? m_replay->choicePly() : -1;
    if (ply < 0) {
        m_survey->cancel();
        return false;
    }
    m_survey->survey(m_replay->positionAt(ply), m_timeLimitMs,
                     m_replay->moves().value(ply), m_replay->lineResult(ply));
    return true;
}

void TsumePlayCoordinator::cancelSurvey()
{
    m_survey->cancel();
}

TsumePlayCoordinator::PieceRoleCheck TsumePlayCoordinator::pieceRoleCheck(BoardSquare square, BoardSquare* origin) const
{
    const std::optional<Position> shown = Position::fromSfen(
        reviewing() ? m_replay->positionAt(m_replay->currentPly()) : m_session->sfen());
    if (!shown || !square.isValid() || shown->pieceAt(square) == Piece::None) return PieceRoleCheck::NoPiece;
    if (!reviewing() || m_replay->base() != TsumeLineReplay::Base::Solution) return PieceRoleCheck::NotOnSolution;
    if (m_replay->loading() || !m_replay->available()) return PieceRoleCheck::Loading;
    const std::optional<BoardSquare> from = TsumePieceRole::originOf(m_replay->moves(), m_replay->currentPly(), square);
    if (!from) return PieceRoleCheck::NotInStart;
    const std::optional<Position> start = Position::fromSfen(m_replay->positionAt(0));
    if (!start) return PieceRoleCheck::NoPiece;
    if (start->pieceAt(*from) == makePiece(opponent(start->sideToMove()), PieceKind::King))
        return PieceRoleCheck::DefenderKing;
    if (origin) *origin = *from;
    return PieceRoleCheck::Available;
}

bool TsumePlayCoordinator::examinePiece(BoardSquare square)
{
    BoardSquare origin;
    if (pieceRoleCheck(square, &origin) != PieceRoleCheck::Available) return false;
    return m_pieceRole->start(m_replay->positionAt(0), m_replay->baseMoves(), origin, m_timeLimitMs);
}

void TsumePlayCoordinator::cancelPieceRole()
{
    m_pieceRole->cancel();
}

bool TsumePlayCoordinator::choosePieceRoleFinding(int ply, const QString& move)
{
    if (!reviewing() || m_replay->base() != TsumeLineReplay::Base::Solution || m_replay->loading()) return false;
    const TsumePieceRole::Report& report = m_pieceRole->report();
    // 調べた手順と表示中の正解手順が同じときだけ（問題を替えた後の古い結果は使わない）
    if (report.solution != m_replay->baseMoves() || report.startSfen != m_replay->positionAt(0)) return false;
    const auto found = std::find_if(report.findings.cbegin(), report.findings.cend(),
                                    [ply, &move](const TsumePieceRole::Finding& f) { return f.ply == ply && f.move == move; });
    if (found == report.findings.cend() || found->original.kind == TsumePieceRole::Outcome::Kind::Illegal) return false;
    const std::optional<TsumeEvaluation> known = found->originalEvaluation();
    // 分かれた所より後の局面の応手は、元の手順へ戻ってから指す
    const auto& variation = m_replay->variation();
    if (variation && ply > variation->firstPly) m_replay->leaveVariation();
    if (!(m_replay->currentPly() == ply + 1 && m_replay->moves().value(ply) == move))
        m_replay->playReplyAt(ply, move, m_timeLimitMs, known);
    emit stateChanged();
    return true;
}

TsumePlayCoordinator::ControlStates TsumePlayCoordinator::controlStates() const
{
    using State = TsumeGameSession::State;
    const State state = m_session->state();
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

QList<BoardLocation> TsumePlayCoordinator::hintHighlightLocations() const
{
    QList<BoardLocation> locations;
    if (m_hint->state() == TsumeHint::State::Shown) {
        if (const std::optional<UsiMove> move = UsiMove::parse(m_hint->move())) {
            locations.append(BoardCoordinates::fromLocation(
                *move, m_session->attackerIsBlack() ? Turn::Black : Turn::White));
        }
    }
    return locations;
}

bool TsumePlayCoordinator::hintShowingClear() const
{
    const TsumeHint::State state = m_hint->state();
    return state == TsumeHint::State::Searching || state == TsumeHint::State::Shown;
}

void TsumePlayCoordinator::onSessionPositionChanged(const QString& sfen, const QString& move)
{
    m_hint->clear();
    m_moveRejected = false;
    emit boardPositionChanged(sfen, move);
    if (!move.isEmpty()) emit movePlayed();
}

void TsumePlayCoordinator::onSessionStateChanged()
{
    using State = TsumeGameSession::State;
    const State state = m_session->state();
    if (state == State::Ready || state == State::Thinking) {
        m_lastOutcome.reset();
        m_lastOutcomeRemaining = 0;
        m_moveRejected = false;
    }
    if (!reviewing() && state == State::Ready && m_totalPlies == 0) {
        m_totalPlies = m_session->remainingPlies();
    }
    emit stateChanged();
}

void TsumePlayCoordinator::onSessionFinished(TsumeGameSession::Outcome outcome, int remaining)
{
    m_lastOutcome = outcome;
    m_lastOutcomeRemaining = remaining;
    m_moveRejected = false;
    emit stateChanged();
}

void TsumePlayCoordinator::onSessionMoveRejected()
{
    m_moveRejected = true;
    emit stateChanged();
}

void TsumePlayCoordinator::onReplayPositionChanged(const QString& sfen, const QString& move)
{
    emit boardPositionChanged(sfen, move);
}

void TsumePlayCoordinator::onReplayStateChanged()
{
    emit stateChanged();
}

void TsumePlayCoordinator::onHintChanged()
{
    m_moveRejected = false;
    emit hintHighlightsChanged(hintHighlightLocations());
    emit stateChanged();
}
