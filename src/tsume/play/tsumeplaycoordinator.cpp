/// @file tsumeplaycoordinator.cpp
/// @brief 詰将棋対局画面のドメインサービス統括コーディネータの実装

#include "tsumeplaycoordinator.h"

#include "boardcoordinates.h"
#include "shogiposition.h"
#include "tsumeanalysisservice.h"
#include "tsumeprogressrepository.h"
#include "usimove.h"

#include <QCoreApplication>

#include <algorithm>

TsumePlayCoordinator::TsumePlayCoordinator(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_session(new TsumeGameSession(sharedService, this))
    , m_replay(new TsumeLineReplay(sharedService, this))
    , m_survey(new TsumeReplySurvey(sharedService, this))
    , m_hint(new TsumeHint(sharedService, this))
    , m_pieceRole(new TsumePieceRole(sharedService, this))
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
    m_lastOutcomeMessage.clear();
    m_moveRejected = false;

    m_replay->configure(problem.sfen, enginePath, cache);
    m_survey->configure(enginePath, cache);
    m_hint->configure(enginePath, cache);
    m_pieceRole->configure(enginePath, cache);
    m_session->cancel();
    m_session->setTimeLimit(timeoutMs);
    m_session->configureEngine(enginePath, cache, repository);
    restartProblem();
}

void TsumePlayCoordinator::restartProblem()
{
    if (m_problem.sfen.isEmpty()) return;
    m_mode = Mode::Playing;
    m_totalPlies = 0;
    m_lastOutcomeMessage.clear();
    m_moveRejected = false;
    m_replay->cancel();
    m_survey->cancel();
    m_pieceRole->cancel();
    m_hint->clear();
    emit reviewWindowsShouldClose();
    // 指せない問題（判定器が読めない局面）は、問題の局面を見せるだけにする（前の問題の盤を残さない）。
    // 局面を先に見せてから始める（始められなかった知らせを、局面の入れ替えで消さない）
    if (!TsumeGameSession::readProblem(m_problem.sfen)) emit boardPositionChanged(m_problem.sfen, {}, false);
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
    emit boardPositionChanged(m_session->sfen(), {}, false);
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
        return m_replay->playReply(usiMove, m_timeLimitMs, known) != TsumeLineReplay::Reply::Rejected;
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

void TsumePlayCoordinator::surveyCurrentReplies(bool listWindowOpen)
{
    if (!listWindowOpen) return;
    const int ply = reviewing() ? m_replay->choicePly() : -1;
    if (ply < 0) {
        m_survey->cancel();
        return;
    }
    m_survey->survey(m_replay->positionAt(ply), m_timeLimitMs,
                     m_replay->moves().value(ply), m_replay->lineResult(ply));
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

QList<QPoint> TsumePlayCoordinator::hintHighlightSquares() const
{
    QList<QPoint> squares;
    if (m_hint->state() == TsumeHint::State::Shown) {
        if (const std::optional<UsiMove> move = UsiMove::parse(m_hint->move())) {
            squares.append(BoardCoordinates::fromSquare(
                *move, m_session->attackerIsBlack() ? Turn::Black : Turn::White));
        }
    }
    return squares;
}

bool TsumePlayCoordinator::hintShowingClear() const
{
    const TsumeHint::State state = m_hint->state();
    return state == TsumeHint::State::Searching || state == TsumeHint::State::Shown;
}

QString TsumePlayCoordinator::hintStatusText() const
{
    switch (m_hint->state()) {
    case TsumeHint::State::Idle: return {};
    case TsumeHint::State::Searching:
        return QLatin1Char('\n') + QCoreApplication::translate("TsumeHintControl", "ヒントを探しています…");
    case TsumeHint::State::Shown: {
        const std::optional<UsiMove> move = UsiMove::parse(m_hint->move());
        return QLatin1Char('\n') + (move && move->isDrop()
            ? QCoreApplication::translate("TsumeHintControl", "ヒント: 光っている持ち駒を打ちます。")
            : QCoreApplication::translate("TsumeHintControl", "ヒント: 光っている駒を動かします。"));
    }
    case TsumeHint::State::Failed: {
        QString text = QLatin1Char('\n')
            + QCoreApplication::translate(
                  "TsumeHintControl",
                  "ヒントを見つけられませんでした。判定時間を増やして、もう一度「ヒント」を押してください。");
        if (!m_hint->detail().isEmpty()) text += QLatin1Char('\n') + m_hint->detail();
        return text;
    }
    }
    return {};
}

QString TsumePlayCoordinator::headerText() const
{
    if (m_totalPlies > 0) {
        return QCoreApplication::translate("TsumePlayDialog", "第%1問 — %2手詰 ／ 玉方: コンピューター")
            .arg(m_number).arg(m_totalPlies);
    }
    if (m_number > 0) {
        return QCoreApplication::translate("TsumePlayDialog", "第%1問 — 詰み手数を確認しています…").arg(m_number);
    }
    return {};
}

QString TsumePlayCoordinator::historyText() const
{
    if (!m_repository || m_problem.sfen.isEmpty()) return {};
    const auto progress = m_repository->progress(TsumeCollection::positionId(m_problem.sfen));
    if (!m_repository->error().isEmpty()) {
        return QCoreApplication::translate("TsumePlayDialog", "履歴を保存できません: %1").arg(m_repository->error());
    }
    return progress.text();
}

QString TsumePlayCoordinator::gameStatusText() const
{
    using State = TsumeGameSession::State;
    switch (m_session->state()) {
    case State::Ready:
        if (m_moveRejected) {
            return QCoreApplication::translate(
                "TsumePlayDialog", "王手になる合法手を指してください。二歩・打ち歩詰め・自玉の王手放置はできません。");
        }
        return QCoreApplication::translate("TsumePlayDialog", "あなたの手番です。残り%1手以内で詰ませてください。")
                   .arg(m_session->remainingPlies()) + hintStatusText();
    case State::Thinking:
        return QCoreApplication::translate("TsumePlayDialog", "詰みと玉方の応手を確認しています…");
    case State::Paused:
        return !m_lastOutcomeMessage.isEmpty()
            ? m_lastOutcomeMessage
            : QCoreApplication::translate(
                  "TsumePlayDialog", "判定を中断しました。判定時間を増やして「再判定」するか、一手戻してください。");
    case State::Solved:
    case State::Failed:
        return m_lastOutcomeMessage;
    case State::Empty:
        return {};
    }
    return {};
}

QString TsumePlayCoordinator::formatOutcomeMessage(TsumeGameSession::Outcome outcome, int remaining) const
{
    using Outcome = TsumeGameSession::Outcome;
    switch (outcome) {
    case Outcome::Solved:
        return QCoreApplication::translate("TsumePlayDialog", "正解です。玉方を詰ませました！");
    case Outcome::NoMate:
        return QCoreApplication::translate("TsumePlayDialog", "この応手で詰みを防がれました。王手を続けても詰みません。");
    case Outcome::TooLong:
        return QCoreApplication::translate(
                   "TsumePlayDialog", "この応手により、残り%1手以内では詰みません。一手戻して考え直してください。")
            .arg(remaining);
    case Outcome::Inconclusive: {
        QString msg = QCoreApplication::translate(
            "TsumePlayDialog", "判定が完了していません。不正解とは判定していません。時間を増やして再判定してください。");
        if (!m_session->detail().isEmpty()) msg += QLatin1Char('\n') + m_session->detail();
        return msg;
    }
    case Outcome::InvalidProblem:
        return QCoreApplication::translate("TsumePlayDialog", "この局面は王手の連続で詰ませられません。別の問題を選んでください。");
    }
    return {};
}

void TsumePlayCoordinator::onSessionPositionChanged(const QString& sfen, const QString& move)
{
    m_hint->clear();
    m_moveRejected = false;
    emit boardPositionChanged(sfen, move, !move.isEmpty());
}

void TsumePlayCoordinator::onSessionStateChanged()
{
    using State = TsumeGameSession::State;
    const State state = m_session->state();
    if (state == State::Ready || state == State::Thinking) {
        m_lastOutcomeMessage.clear();
        m_moveRejected = false;
    }
    if (!reviewing() && state == State::Ready && m_totalPlies == 0) {
        m_totalPlies = m_session->remainingPlies();
    }
    emit stateChanged();
}

void TsumePlayCoordinator::onSessionFinished(TsumeGameSession::Outcome outcome, int remaining)
{
    m_lastOutcomeMessage = formatOutcomeMessage(outcome, remaining);
    m_moveRejected = false;
    emit stateChanged();
    emit outcomeReady(outcome, remaining, m_lastOutcomeMessage);
}

void TsumePlayCoordinator::onSessionMoveRejected()
{
    m_moveRejected = true;
    emit stateChanged();
}

void TsumePlayCoordinator::onReplayPositionChanged(const QString& sfen, const QString& move)
{
    emit boardPositionChanged(sfen, move, false);
}

void TsumePlayCoordinator::onReplayStateChanged()
{
    emit stateChanged();
}

void TsumePlayCoordinator::onHintChanged()
{
    m_moveRejected = false;
    emit hintHighlightsChanged(hintHighlightSquares());
    emit stateChanged();
}
