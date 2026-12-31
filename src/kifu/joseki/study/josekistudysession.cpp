/// @file josekistudysession.cpp
/// @brief 定跡学習（解説モード・ドリルモード）の状態機械実装

#include "josekistudysession.h"

#include "enginemovevalidator.h"
#include "josekistudyprogressrepository.h"

#include <algorithm>
#include <limits>

JosekiStudySession::JosekiStudySession(QObject* parent)
    : QObject(parent)
    , m_startPosition(Position::hirate())
    , m_rng(std::random_device{}())
{
}

void JosekiStudySession::setSource(std::shared_ptr<const JosekiStudySource> source,
                                   JosekiStudyProgressRepository* progressRepo)
{
    m_source = std::move(source);
    m_progressRepo = progressRepo;
    m_startPosition = Position::hirate();
    m_mainLinePositions.clear();
    if (m_source) {
        if (const auto parsed = Position::fromSfen(m_source->startSfen())) m_startPosition = *parsed;
        m_mainLinePositions = EngineMoveValidator::legalPositions(m_startPosition, m_source->mainLine());
    }
    restart();
}

void JosekiStudySession::setMode(Mode mode)
{
    if (m_mode == mode) return;
    m_mode = mode;
    restart();
}

void JosekiStudySession::setReplySelectionMode(ReplySelectionMode replyMode)
{
    m_replyMode = replyMode;
}

void JosekiStudySession::restart()
{
    const bool leavesBranch = m_guided.isInBranch();
    m_guided.reset(m_startPosition, m_source ? m_source->mainLine() : QStringList(), m_mainLinePositions);
    m_drill.reset(m_startPosition, m_source ? m_source->precedingMoveUsi() : QString());
    m_feedback = Feedback{};
    if (leavesBranch) emit guidedLineChanged();

    if (!m_source) {
        emit boardUpdated(currentSfen(), {}, false);
        emit feedbackChanged(m_feedback);
        emit stateChanged();
        return;
    }

    if (m_mode == Mode::Guided) {
        refreshGuidedPresentation(false);
        return;
    }

    if (const auto node = m_source->positionNode(currentPositionKey())) {
        m_feedback.message = m_source->translate(node->positionNoteKey);
    }
    emit boardUpdated(currentSfen(), lastMoveUsi(), false);
    emit feedbackChanged(m_feedback);
    emit stateChanged();
    if (needsOpponentReply()) {
        emit opponentReplyPending();
    }
}

QString JosekiStudySession::lastMoveUsi() const
{
    return m_mode == Mode::Guided ? m_guided.lastMove() : m_drill.lastMove();
}

int JosekiStudySession::currentPly() const
{
    return m_mode == Mode::Guided ? m_guided.shownPly() : m_drill.ply();
}

bool JosekiStudySession::acceptsLearnerMove() const
{
    return m_source && m_mode == Mode::Drill && !m_drill.isCompleted()
        && currentPosition().sideToMove() == m_source->learnerSide();
}

bool JosekiStudySession::needsOpponentReply() const
{
    if (!m_source || m_mode != Mode::Drill || m_drill.isCompleted()) return false;
    if (currentPosition().sideToMove() == m_source->learnerSide()) return false;
    const auto node = m_source->positionNode(currentPositionKey());
    return node.has_value() && !node->opponentReplies.isEmpty();
}

QList<JosekiStudySession::DrillStep> JosekiStudySession::drillSteps() const
{
    QList<DrillStep> steps;
    if (!m_source || m_mode != Mode::Drill) return steps;
    const QList<bool> missedMoves = m_drill.missedByMove();
    for (const bool missed : missedMoves) steps.append(missed ? DrillStep::Missed : DrillStep::Clean);
    const int remainingPlies = m_source->maxPlies() - currentPly();
    if (m_drill.isCompleted() || remainingPlies <= 0) return steps;

    const auto node = m_source->positionNode(currentPositionKey());
    if (!node) return steps;
    const bool learnerToMove = currentPosition().sideToMove() == m_source->learnerSide();
    QString next;
    if (learnerToMove) next = primaryMoveOf(*node);
    else if (!node->opponentReplies.isEmpty()) next = node->opponentReplies.first().move;
    QStringList moves;
    QList<Position> positions{currentPosition()};
    extendToGoal(moves, positions, next, remainingPlies);
    for (qsizetype i = 0; i < moves.size(); ++i) {
        if (positions.at(i).sideToMove() != m_source->learnerSide()) continue;
        steps.append(i == 0 ? DrillStep::Current : DrillStep::Upcoming);
    }
    return steps;
}

QList<JosekiStudySession::DetourOption> JosekiStudySession::detourOptions() const
{
    QList<DetourOption> options;
    if (!m_source || m_mode != Mode::Guided || m_guided.isInDetour()) return options;
    const auto node = m_source->positionNode(currentPositionKey());
    if (!node) return options;

    const QString lineNext = m_guided.nextMove();

    if (currentPosition().sideToMove() == m_source->learnerSide()) {
        for (const JosekiAcceptedMove& am : node->acceptedMoves) {
            // 手順前後はドリルで正解にするだけで、変化としては見せない（同じ形に戻る）
            if (am.move == lineNext || am.transposition) continue;
            options.append({am.move, false, am.primary, m_source->translate(am.noteKey)});
        }
        for (const JosekiCommonMistake& cm : node->commonMistakes) {
            options.append({cm.move, true, false, m_source->translate(cm.reasonKey)});
        }
    } else {
        for (const JosekiOpponentReply& rep : node->opponentReplies) {
            if (rep.move == lineNext) continue;
            options.append({rep.move, false, false, m_source->translate(rep.noteKey)});
        }
    }
    return options;
}

void JosekiStudySession::goFirst() { seekPly(0); }
void JosekiStudySession::goPrevious() { if (isInDetour()) leaveDetour(); else seekPly(m_guided.ply() - 1); }
void JosekiStudySession::goNext() { if (isInDetour()) leaveDetour(); seekPly(m_guided.ply() + 1); }
void JosekiStudySession::goLast() { seekPly(guidedLineLength()); }

void JosekiStudySession::seekPly(int ply)
{
    if (!m_source || m_mode != Mode::Guided) return;
    const bool wasInDetour = isInDetour();
    const int before = m_guided.ply();
    if (m_guided.seek(ply)) emit guidedLineChanged();
    if (m_guided.takeFirstArrivalAtMainEnd() && m_progressRepo) {
        m_progressRepo->recordGuidedView(m_source->courseId(), m_source->lessonId());
    }
    refreshGuidedPresentation(!wasInDetour && m_guided.ply() == before + 1);
}

bool JosekiStudySession::enterDetour(const QString& usiMove)
{
    if (!m_source || m_mode != Mode::Guided || isInDetour()) return false;
    const Position base = m_guided.position();
    const auto node = m_source->positionNode(base.positionKey());
    const auto parsedMove = UsiMove::parse(usiMove);
    if (!node || !parsedMove) return false;

    Position next = base;
    if (!EngineMoveValidator::applyIfLegal(next, *parsedMove)) return false;
    const bool isMistake = std::any_of(node->commonMistakes.cbegin(), node->commonMistakes.cend(),
                                       [&usiMove](const JosekiCommonMistake& cm) { return cm.move == usiMove; });
    if (!isMistake) return enterBranch(usiMove);

    m_guided.enterDetour(usiMove, next);
    m_feedback = Feedback{};
    m_feedback.playedMoveUsi = usiMove;

    for (const JosekiCommonMistake& cm : node->commonMistakes) {
        if (cm.move == usiMove) {
            m_feedback.outcome = MoveOutcome::CommonMistake;
            m_feedback.message = m_source->translate(cm.reasonKey);
            m_feedback.refutationPv = cm.refutationPv;
            m_feedback.refutationStartSfen = next.toSfen();
            m_feedback.arrows = cm.arrows;
            break;
        }
    }

    emit boardUpdated(currentSfen(), usiMove, true);
    emit feedbackChanged(m_feedback);
    emit stateChanged();
    return true;
}

void JosekiStudySession::extendToGoal(QStringList& moves, QList<Position>& positions, QString next,
                                      int maxMoves) const
{
    while (!next.isEmpty()) {
        Position position = positions.last();
        const auto move = UsiMove::parse(next);
        if (!move || !EngineMoveValidator::applyIfLegal(position, *move)) break;
        moves.append(next);
        positions.append(position);
        next.clear();
        const QString key = position.positionKey();
        if (m_source->isGoal(key) || moves.size() >= maxMoves) break;
        const auto node = m_source->positionNode(key);
        if (!node) break;
        if (position.sideToMove() != m_source->learnerSide()) {
            if (!node->opponentReplies.isEmpty()) next = node->opponentReplies.first().move;
        } else {
            next = primaryMoveOf(*node);
        }
    }
}

bool JosekiStudySession::enterBranch(const QString& usiMove)
{
    QStringList moves = m_guided.movesSoFar();
    QList<Position> positions = m_guided.positionsSoFar();
    const qsizetype known = positions.size();
    // 選んだ手の後は、推奨手と相手の筆頭の応手でゴールまで進める
    extendToGoal(moves, positions, usiMove, JosekiCourseLimits::kMaxLessonPlies);
    if (positions.size() <= known) return false;

    m_guided.enterBranch(moves, positions);
    emit guidedLineChanged();
    seekPly(m_guided.ply() + 1);
    return true;
}

void JosekiStudySession::leaveDetour()
{
    if (m_mode != Mode::Guided) return;
    if (isInDetour()) {
        m_guided.leaveDetour();
        refreshGuidedPresentation(false);
    } else if (isInBranch()) {
        seekPly(branchPly());
    }
}

void JosekiStudySession::refreshGuidedPresentation(bool playSound)
{
    m_feedback = Feedback{};
    if (!m_source) return;

    const Position* previous = m_guided.previousPosition();
    if (!previous) {
        if (const auto node = m_source->positionNode(currentPositionKey())) {
            m_feedback.message = m_source->translate(node->positionNoteKey);
        }
    } else {
        const QString moveUsi = m_guided.lastMove();
        m_feedback.playedMoveUsi = moveUsi;
        if (const auto prevNode = m_source->positionNode(previous->positionKey())) {
            for (const JosekiAcceptedMove& am : prevNode->acceptedMoves) {
                if (am.move == moveUsi) {
                    updateFeedbackForMove(am.noteKey, am.arrows, am.highlights, MoveOutcome::Correct, moveUsi);
                    break;
                }
            }
            for (const JosekiOpponentReply& rep : prevNode->opponentReplies) {
                if (rep.move == moveUsi) {
                    updateFeedbackForMove(rep.noteKey, rep.arrows, rep.highlights, MoveOutcome::Correct, moveUsi);
                    break;
                }
            }
        }
        if (m_feedback.message.isEmpty()) {
            if (const auto curNode = m_source->positionNode(currentPositionKey())) {
                m_feedback.message = m_source->translate(curNode->positionNoteKey);
            }
        }
    }

    emit boardUpdated(currentSfen(), lastMoveUsi(), playSound);
    emit feedbackChanged(m_feedback);
    emit stateChanged();
}

void JosekiStudySession::updateFeedbackForMove(const QString& noteKey, const QList<JosekiArrowAnnotation>& arrows,
                                               const QList<BoardSquare>& highlights, MoveOutcome outcome,
                                               const QString& moveUsi)
{
    m_feedback.outcome = outcome;
    m_feedback.playedMoveUsi = moveUsi;
    m_feedback.message = m_source ? m_source->translate(noteKey) : QString();
    m_feedback.arrows = arrows;
    m_feedback.highlights = highlights;
}

JosekiStudySession::Feedback JosekiStudySession::submitMove(const UsiMove& move)
{
    Feedback fb;
    if (!acceptsLearnerMove()) {
        fb.outcome = MoveOutcome::NotAcceptingInput;
        return fb;
    }

    Position next = currentPosition();
    if (!move.isValid() || !EngineMoveValidator::applyIfLegal(next, move)) {
        fb.outcome = MoveOutcome::Illegal;
        return fb;
    }

    const QString posKey = currentPositionKey();
    const QString usiStr = move.toString();
    fb.playedMoveUsi = usiStr;
    fb.playedFromSfen = currentSfen();
    const auto node = m_source->positionNode(posKey);

    // 1. 正解手（主線・別解・手順前後合流を含む）
    if (node) {
        for (const JosekiAcceptedMove& am : node->acceptedMoves) {
            if (am.move != usiStr) continue;
            recordAttempt(*node, posKey, m_drill.playLearnerMove(usiStr, next));

            if (am.transposition) {
                fb.outcome = MoveOutcome::Transposition;
                fb.usualMoveUsi = primaryMoveOf(*node);
            } else {
                fb.outcome = am.primary ? MoveOutcome::Correct : MoveOutcome::CorrectAlternative;
            }
            fb.message = m_source->translate(am.noteKey);
            fb.arrows = am.arrows;
            fb.highlights = am.highlights;
            m_feedback = fb;

            checkGoalAndAdvance(true);
            return m_feedback;
        }

        // 2. よくある悪手（ワナ）
        for (const JosekiCommonMistake& cm : node->commonMistakes) {
            if (cm.move != usiStr) continue;
            m_drill.markMissed();
            recordAttempt(*node, posKey, false);

            fb.outcome = MoveOutcome::CommonMistake;
            fb.message = m_source->translate(cm.reasonKey);
            fb.refutationPv = cm.refutationPv;
            fb.refutationStartSfen = next.toSfen();
            fb.arrows = cm.arrows;
            m_feedback = fb;
            emit feedbackChanged(m_feedback);
            emit stateChanged();
            return m_feedback;
        }
    }

    // 3. 登録外の合法手
    m_drill.markMissed();
    recordAttempt(node.value_or(JosekiPositionNode{}), posKey, false);
    fb.outcome = MoveOutcome::OffBook;
    m_feedback = fb;
    emit feedbackChanged(m_feedback);
    emit stateChanged();
    return m_feedback;
}

void JosekiStudySession::recordAttempt(const JosekiPositionNode& node, const QString& posKey, bool clean)
{
    if (m_progressRepo && !node.transposed) m_progressRepo->recordPositionAttempt(m_source->courseId(), posKey, clean);
}

QString JosekiStudySession::primaryMoveOf(const JosekiPositionNode& node)
{
    for (const JosekiAcceptedMove& am : node.acceptedMoves) {
        if (am.primary) return am.move;
    }
    return node.acceptedMoves.isEmpty() ? QString() : node.acceptedMoves.first().move;
}

void JosekiStudySession::checkGoalAndAdvance(bool playSound)
{
    const QString curKey = currentPositionKey();
    const bool reachedGoal = m_source->isGoal(curKey);
    const bool reachedMax = (currentPly() >= m_source->maxPlies());
    const bool noReply = (currentPosition().sideToMove() != m_source->learnerSide() && !needsOpponentReply());

    if (reachedGoal || reachedMax || noReply) {
        m_drill.complete();
        const int acc = drillAccuracyPercent();
        if (m_progressRepo) {
            m_progressRepo->recordDrillResult(m_source->courseId(), m_source->lessonId(), true, acc);
        }
        emit boardUpdated(currentSfen(), lastMoveUsi(), playSound);
        emit feedbackChanged(m_feedback);
        emit stateChanged();
        emit lessonCompleted(acc);
        return;
    }

    emit boardUpdated(currentSfen(), lastMoveUsi(), playSound);
    emit feedbackChanged(m_feedback);
    emit stateChanged();
    if (needsOpponentReply()) {
        emit opponentReplyPending();
    }
}

QString JosekiStudySession::expectedMainLineMoveAtCurrentPosition() const
{
    if (!m_source) return {};
    const QString curKey = currentPositionKey();
    for (int i = 0; i < mainLineLength(); ++i) {
        if (m_mainLinePositions.at(i).positionKey() == curKey) {
            return m_source->mainLine().at(i);
        }
    }
    return {};
}

std::optional<JosekiOpponentReply> JosekiStudySession::pickOpponentReply(const JosekiPositionNode& node)
{
    if (node.opponentReplies.isEmpty()) return std::nullopt;
    if (node.opponentReplies.size() == 1) return node.opponentReplies.first();

    if (m_replyMode == ReplySelectionMode::MainLineOnly) {
        const QString expected = expectedMainLineMoveAtCurrentPosition();
        for (const JosekiOpponentReply& rep : node.opponentReplies) {
            if (rep.move == expected) return rep;
        }
        return node.opponentReplies.first();
    }

    if (m_replyMode == ReplySelectionMode::ReviewPriority && m_progressRepo) {
        int bestIndex = 0;
        int bestScore = std::numeric_limits<int>::min();
        for (qsizetype i = 0; i < node.opponentReplies.size(); ++i) {
            Position sim = currentPosition();
            const auto mv = UsiMove::parse(node.opponentReplies.at(i).move);
            if (!mv || !EngineMoveValidator::applyIfLegal(sim, *mv)) continue;
            const auto mastery = m_progressRepo->positionMastery(m_source->courseId(), sim.positionKey());
            int priority = 0;
            if (mastery.attempts == 0) priority = 1000;
            else if (m_progressRepo->isDue(mastery)) priority = 500 - mastery.streak * 10;
            else priority = 100 - mastery.streak * 10;
            if (priority > bestScore) {
                bestScore = priority;
                bestIndex = static_cast<int>(i);
            }
        }
        return node.opponentReplies.at(bestIndex);
    }

    // WeightedRandom
    int totalWeight = 0;
    for (const JosekiOpponentReply& rep : node.opponentReplies) totalWeight += qMax(1, rep.weight);
    std::uniform_int_distribution<int> dist(1, totalWeight);
    int roll = dist(m_rng);
    for (const JosekiOpponentReply& rep : node.opponentReplies) {
        roll -= qMax(1, rep.weight);
        if (roll <= 0) return rep;
    }
    return node.opponentReplies.first();
}

bool JosekiStudySession::applyOpponentReply()
{
    if (!needsOpponentReply()) return false;
    const auto node = m_source->positionNode(currentPositionKey());
    if (!node) return false;
    const auto chosen = pickOpponentReply(*node);
    if (!chosen) return false;

    const auto mv = UsiMove::parse(chosen->move);
    Position next = currentPosition();
    if (!mv || !EngineMoveValidator::applyIfLegal(next, *mv)) return false;

    // 相手がすぐに応じても自分の手の解説を読めるように、相手の手の解説と別に残す
    if (m_drill.lastMoveByLearner()) {
        m_feedback.learnerMessage = m_feedback.message;
        m_feedback.learnerMoveUsi = m_feedback.playedMoveUsi;
        m_feedback.learnerFromSfen = m_feedback.playedFromSfen;
        m_feedback.learnerUsualMoveUsi = m_feedback.usualMoveUsi;
        m_feedback.usualMoveUsi.clear();
    }
    m_feedback.message = m_source->translate(chosen->noteKey);
    m_feedback.playedMoveUsi = chosen->move;
    m_feedback.playedFromSfen = currentSfen();
    m_drill.playOpponentMove(chosen->move, next);
    m_feedback.arrows = chosen->arrows;
    m_feedback.highlights = chosen->highlights;

    checkGoalAndAdvance(true);
    return true;
}

void JosekiStudySession::requestHint()
{
    if (!acceptsLearnerMove()) return;
    const auto node = m_source->positionNode(currentPositionKey());
    if (!node || node->acceptedMoves.isEmpty()) return;

    const auto mv = UsiMove::parse(primaryMoveOf(*node));
    if (!mv) return;

    m_drill.advanceHint(*mv);
    emit stateChanged();
}
