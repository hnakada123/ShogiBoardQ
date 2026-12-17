#include "tsumegamesession.h"

#include "tsumecollection.h"
#include "tsumepositionops.h"
#include "tsumeprogressrepository.h"

#include <algorithm>
#include <type_traits>
#include <utility>

TsumeGameSession::TsumeGameSession(QObject* parent)
    : TsumeGameSession(nullptr, parent)
{
}

TsumeGameSession::TsumeGameSession(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_slot(sharedService)
{
    m_replyEvaluator = new TsumeReplyBatchEvaluator(sharedService, this);
    connect(m_replyEvaluator, &TsumeReplyBatchEvaluator::itemEvaluated,
            this, &TsumeGameSession::onDefenseEvaluated);
    connect(m_replyEvaluator, &TsumeReplyBatchEvaluator::finished,
            this, &TsumeGameSession::onDefenseBatchFinished);
    m_knownReplyTimer.setSingleShot(true);
    connect(&m_knownReplyTimer, &QTimer::timeout, this, &TsumeGameSession::playKnownReply);
}

TsumeGameSession::~TsumeGameSession()
{
    stopWorker();
}

TsumeGameSession::State TsumeGameSession::state() const
{
    return std::visit(
        [](const auto& phase) -> State {
            using T = std::decay_t<decltype(phase)>;
            if constexpr (std::is_same_v<T, PhaseIdle>) {
                return State::Empty;
            } else if constexpr (std::is_same_v<T, PhaseInitializing> || std::is_same_v<T, PhaseEvaluatingDefense>) {
                return State::Thinking;
            } else if constexpr (std::is_same_v<T, PhaseAwaitingMove>) {
                return State::Ready;
            } else if constexpr (std::is_same_v<T, PhasePaused>) {
                return State::Paused;
            } else {
                return phase.solved ? State::Solved : State::Failed;
            }
        },
        m_phase);
}

void TsumeGameSession::setSharedService(TsumeAnalysisService* sharedService)
{
    const bool wasThinking = (state() == State::Thinking);
    const bool wasInitializing = std::holds_alternative<PhaseInitializing>(m_phase);
    stopWorker();
    m_slot.setSharedService(sharedService);
    m_slot.configure(m_enginePath, m_cache);
    m_replyEvaluator->setSharedService(sharedService);
    m_replyEvaluator->configure(m_enginePath, m_cache);
    if (wasThinking) transitionTo(PhasePaused{wasInitializing});
}

void TsumeGameSession::stopWorker()
{
    m_knownReplyTimer.stop();
    m_slot.cancel();
    if (m_replyEvaluator) m_replyEvaluator->stop();
}

void TsumeGameSession::configureEngine(const QString& path, TsumeEvaluationCache* cache,
                                       TsumeProgressRepository* repository)
{
    const bool wasThinking = (state() == State::Thinking);
    const bool wasInitializing = std::holds_alternative<PhaseInitializing>(m_phase);
    stopWorker();
    m_enginePath = path;
    m_cache = cache;
    m_repository = repository;
    m_slot.configure(path, cache);
    m_replyEvaluator->configure(path, cache);
    if (wasThinking) transitionTo(PhasePaused{wasInitializing});
}

void TsumeGameSession::transitionTo(Phase nextPhase)
{
    m_phase = std::move(nextPhase);
    const State current = state();
    // 記録は知らせる前に付ける（受け手が履歴を読み直すため）。DB 記録失敗時は確定扱いにしない。
    if (current == State::Ready && !m_attemptRecorded) {
        if (!m_repository || m_repository->recordAttempt(m_problemId)) m_attemptRecorded = true;
    } else if (current == State::Solved && !m_solvedRecorded) {
        if (!m_repository || m_repository->recordSolved(m_problemId)) m_solvedRecorded = true;
    }
    emit stateChanged();
}

void TsumeGameSession::setTimeLimit(int milliseconds)
{
    m_timeLimit = std::clamp(milliseconds, 100, 600000);
}

bool TsumeGameSession::readProblem(const QString& sfenText, shogi::Position* out)
{
    shogi::Position position;
    if (!position.set_sfen(sfenText.toStdString(), true)
        || position.find_king(shogi::opposite(position.side_to_move())) < 0
        || position.is_in_check(shogi::opposite(position.side_to_move()))) {
        return false;
    }
    if (out) *out = std::move(position);
    return true;
}

bool TsumeGameSession::start(const QString& sfenText)
{
    shogi::Position position;
    if (!readProblem(sfenText, &position)) {
        stopWorker();
        m_problemId.clear();
        m_history.clear();
        m_knownLine.clear();
        m_moves.clear();
        m_remaining = 0;
        m_detail.clear();
        transitionTo(PhaseFinished{false});
        emit finished(Outcome::InvalidProblem, 0);
        return false;
    }
    stopWorker();
    m_position = position;
    m_attacker = position.side_to_move();
    m_problemId = TsumeCollection::positionId(sfenText);
    m_attemptRecorded = false;
    m_solvedRecorded = false;
    m_phase = PhaseInitializing{};
    m_history.clear();
    m_knownLine.clear();
    m_moves.clear();
    m_remaining = 0;
    m_detail.clear();
    emit positionChanged(sfen(), {});
    search();
    return true;
}

QString TsumeGameSession::sfen() const
{
    return QString::fromStdString(m_position.to_sfen());
}

void TsumeGameSession::apply(const shogi::Move& move)
{
    const QString usi = QString::fromStdString(m_position.move_to_usi(move));
    shogi::MoveUndo undo;
    m_position.make_move(move, undo);
    m_moves.append(usi);
    emit positionChanged(sfen(), usi);
}

bool TsumeGameSession::play(const QString& text)
{
    if (state() != State::Ready) return false;
    const std::optional<shogi::Move> move = TsumePositionOps::parseUsiMove(m_position, text);
    if (move) {
        shogi::Position probe = m_position;
        shogi::MoveUndo undo;
        const shogi::Color defender = shogi::opposite(m_position.side_to_move());
        if (TsumePositionOps::tryApplyLegalMove(probe, *move, undo) && probe.is_in_check(defender)) {
            m_history.push_back({m_position, m_remaining, m_moves.size(), m_knownLine});
            --m_remaining;
            transitionTo(PhaseEvaluatingDefense{});
            apply(*move);
            search();
            return true;
        }
    }
    emit moveRejected();
    return false;
}

void TsumeGameSession::search()
{
    stopWorker();
    m_detail.clear();
    emit stateChanged();
    if (std::holds_alternative<PhaseInitializing>(m_phase)) {
        m_slot.evaluate(sfen(), m_timeLimit, false,
                        [this](const TsumeEvaluation& result) { evaluationFinished(result); });
        return;
    }
    if (knownReply()) {
        m_knownReplyTimer.start(0);
        return;
    }
    searchDefense();
}

std::optional<shogi::Move> TsumeGameSession::knownReply() const
{
    const qsizetype played = m_moves.size();
    if (m_position.side_to_move() == m_attacker || played >= m_knownLine.size()
        || !std::equal(m_moves.cbegin(), m_moves.cend(), m_knownLine.cbegin())) return std::nullopt;
    const std::string reply = m_knownLine.at(played).toStdString();
    for (const auto& move : m_position.generate_legal_moves()) {
        if (m_position.move_to_usi(move) == reply) return move;
    }
    return std::nullopt;
}

std::optional<QString> TsumeGameSession::knownNextMove() const
{
    const qsizetype played = m_moves.size();
    if (state() != State::Ready || m_position.side_to_move() != m_attacker || played >= m_knownLine.size()
        || !std::equal(m_moves.cbegin(), m_moves.cend(), m_knownLine.cbegin())) return std::nullopt;
    return m_knownLine.at(played);
}

void TsumeGameSession::playKnownReply()
{
    if (state() != State::Thinking || std::holds_alternative<PhaseInitializing>(m_phase)) return;
    if (!m_position.has_legal_move()) {
        m_remaining = 0;
        transitionTo(PhaseFinished{true});
        emit finished(Outcome::Solved, 0);
        return;
    }
    const auto reply = knownReply();
    if (!reply) {
        searchDefense();
        return;
    }
    apply(*reply);
    m_remaining = static_cast<int>(m_knownLine.size() - m_moves.size());
    transitionTo(PhaseAwaitingMove{});
}

void TsumeGameSession::searchDefense()
{
    if (!m_position.has_legal_move()) {
        if (!m_enginePath.isEmpty()) {
            m_remaining = 0;
            transitionTo(PhaseFinished{true});
            emit finished(Outcome::Solved, 0);
            return;
        }
        m_knownReplyTimer.start(0);
        return;
    }
    if (!m_enginePath.isEmpty()) {
        beginDefenseEvaluation();
        return;
    }
    m_phase = PhaseEvaluatingDefense{};
    m_slot.evaluateDefense(
        m_position, m_attacker, m_remaining, m_timeLimit, TsumeAnalysisService::Priority::Interactive,
        [this](const shogi::TsumeResult& result) { defenseSearchFinished(result); });
}

void TsumeGameSession::beginDefenseEvaluation()
{
    std::vector<shogi::Move> defenses = m_position.generate_legal_moves();
    if (defenses.empty()) {
        m_remaining = 0;
        transitionTo(PhaseFinished{true});
        emit finished(Outcome::Solved, 0);
        return;
    }
    // 玉取り・玉逃げ等の反駁になりやすい応手を先に評価して不詰・長手数判定を早期確定する
    std::stable_sort(defenses.begin(), defenses.end(), [this](const shogi::Move& a, const shogi::Move& b) {
        return TsumePositionOps::defenseRefutationPriority(m_position, a)
            < TsumePositionOps::defenseRefutationPriority(m_position, b);
    });
    QList<TsumeReplyBatchEvaluator::Item> items;
    items.reserve(static_cast<qsizetype>(defenses.size()));
    shogi::Position probe = m_position;
    for (const auto& move : defenses) {
        const QString usi = QString::fromStdString(probe.move_to_usi(move));
        shogi::MoveUndo undo;
        probe.make_move(move, undo);
        items.append({usi, QString::fromStdString(probe.to_sfen())});
        probe.unmake_move(move, undo);
    }
    PhaseEvaluatingDefense eval;
    eval.defenses = std::move(defenses);
    m_phase = std::move(eval);
    m_replyEvaluator->start(items, m_timeLimit, TsumeReplyBatchEvaluator::BudgetMode::TotalTurn, true);
}

void TsumeGameSession::onDefenseEvaluated(int index, const TsumeReplyBatchEvaluator::Item& /*item*/,
                                          const TsumeEvaluation& result, int /*triedMs*/)
{
    auto* eval = std::get_if<PhaseEvaluatingDefense>(&m_phase);
    if (!eval) return;
    if (index < 0 || static_cast<std::size_t>(index) >= eval->defenses.size()) return;
    m_detail = result.detail;

    using Status = TsumeEvaluation::Status;
    const shogi::Move move = eval->defenses[static_cast<std::size_t>(index)];
    if (result.status == Status::NoMate || (result.status == Status::Mate && result.plies > m_remaining - 1)) {
        m_replyEvaluator->stop();
        apply(move);
        transitionTo(PhaseFinished{false});
        emit finished(result.status == Status::NoMate ? Outcome::NoMate : Outcome::TooLong,
                      std::max(0, m_remaining - 1));
        return;
    }
    if (result.status == Status::Mate && result.plies > eval->longest) {
        eval->bestDefense = move;
        eval->longest = result.plies;
        eval->bestPv = (result.pv.size() == result.plies) ? result.pv : QStringList{};
    }
    eval->unresolved |= (result.status == Status::Unknown);
}

void TsumeGameSession::onDefenseBatchFinished(bool timedOut)
{
    auto* eval = std::get_if<PhaseEvaluatingDefense>(&m_phase);
    if (!eval) return;

    if (m_remaining <= 0) {
        if (!eval->defenses.empty()) apply(eval->defenses.front());
        transitionTo(PhaseFinished{false});
        emit finished(Outcome::TooLong, 0);
        return;
    }
    if (timedOut) {
        m_detail = tr("すべての応手を時間内に確認できませんでした。時間を増やして再判定できます。");
        transitionTo(PhasePaused{false});
        emit finished(Outcome::Inconclusive, m_remaining);
        return;
    }
    if (eval->unresolved || !eval->bestDefense.is_valid()) {
        transitionTo(PhasePaused{false});
        emit finished(Outcome::Inconclusive, m_remaining);
        return;
    }
    const shogi::Move bestDefense = eval->bestDefense;
    const int longest = eval->longest;
    const QStringList bestPv = std::move(eval->bestPv);
    apply(bestDefense);
    if (longest > 0 && bestPv.size() == longest) {
        m_knownLine = m_moves + bestPv;
    }
    m_remaining = longest;
    transitionTo(PhaseAwaitingMove{});
}

void TsumeGameSession::evaluationFinished(const TsumeEvaluation& result)
{
    if (!std::holds_alternative<PhaseInitializing>(m_phase)) return;
    m_detail = result.detail;
    using Status = TsumeEvaluation::Status;
    if (result.status == Status::Mate) {
        m_remaining = result.plies;
        if (result.plies > 0 && result.pv.size() == result.plies) m_knownLine = result.pv;
        transitionTo(PhaseAwaitingMove{});
    } else if (result.status == Status::NoMate) {
        transitionTo(PhaseFinished{false});
        emit finished(Outcome::InvalidProblem, 0);
    } else {
        transitionTo(PhasePaused{true});
        emit finished(Outcome::Inconclusive, 0);
    }
}

void TsumeGameSession::defenseSearchFinished(const shogi::TsumeResult& result)
{
    if (!std::holds_alternative<PhaseEvaluatingDefense>(m_phase)) return;
    using Status = shogi::TsumeStatus;
    if (result.status == Status::Timeout || result.status == Status::Cancelled) {
        if (result.status == Status::Timeout) {
            m_detail = tr("内蔵判定の制限時間に達しました。判定時間を増やすか、問題一覧でKomoringHeightsを選択して再判定できます。");
        }
        transitionTo(PhasePaused{false});
        emit finished(Outcome::Inconclusive, m_remaining);
        return;
    }
    if (result.status == Status::Mate && result.plies == 0) {
        m_remaining = 0;
        transitionTo(PhaseFinished{true});
        emit finished(Outcome::Solved, 0);
        return;
    }
    auto reply = result.move;
    if (!reply.is_valid() || !m_position.is_legal_move(reply)) {
        reply = shogi::Move{};
        const auto legal = m_position.generate_legal_moves();
        if (!legal.empty()) reply = legal.front();
    }
    if (reply.is_valid()) apply(reply);
    if (result.status == Status::Mate) {
        m_remaining = result.plies - 1;
        transitionTo(PhaseAwaitingMove{});
    } else {
        transitionTo(PhaseFinished{false});
        emit finished(result.status == Status::NoMate ? Outcome::NoMate : Outcome::TooLong,
                      std::max(0, m_remaining - 1));
    }
}

void TsumeGameSession::undo()
{
    if (m_history.empty()) return;
    stopWorker();
    const Snapshot& snap = m_history.back();
    m_position = snap.position;
    m_remaining = snap.remaining;
    m_moves.resize(snap.moves);
    m_knownLine = snap.knownLine;
    m_history.pop_back();
    m_detail.clear();
    m_phase = PhaseAwaitingMove{};
    emit positionChanged(sfen(), {});
    transitionTo(PhaseAwaitingMove{});
}

void TsumeGameSession::retry()
{
    const auto* paused = std::get_if<PhasePaused>(&m_phase);
    if (!paused) return;
    if (paused->wasInitializing) {
        m_phase = PhaseInitializing{};
    } else {
        m_phase = PhaseEvaluatingDefense{};
    }
    search();
}

void TsumeGameSession::cancel()
{
    if (state() != State::Thinking) return;
    const bool wasInit = std::holds_alternative<PhaseInitializing>(m_phase);
    stopWorker();
    transitionTo(PhasePaused{wasInit});
}
