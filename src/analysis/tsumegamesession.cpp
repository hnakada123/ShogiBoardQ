#include "tsumegamesession.h"

#include "tsumecollection.h"
#include "tsumedefensesearch.h"
#include "tsumepositionanalyzer.h"
#include "tsumeprogressstore.h"

#include <algorithm>
#include <utility>

TsumeGameSession::TsumeGameSession(QObject* parent)
    : TsumeGameSession(nullptr, parent)
{
}

TsumeGameSession::TsumeGameSession(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
{
    attachAnalyzer(sharedService ? new TsumePositionAnalyzer(sharedService, this)
                                 : new TsumePositionAnalyzer(this));
    m_replyEvaluator = new TsumeReplyBatchEvaluator(sharedService, this);
    connect(m_replyEvaluator, &TsumeReplyBatchEvaluator::itemEvaluated,
            this, &TsumeGameSession::onDefenseEvaluated);
    connect(m_replyEvaluator, &TsumeReplyBatchEvaluator::finished,
            this, &TsumeGameSession::onDefenseBatchFinished);
    m_defenseSearch = new TsumeDefenseSearch(this);
    connect(m_defenseSearch, &TsumeDefenseSearch::finished, this, &TsumeGameSession::searchFinished);
    m_knownReplyTimer.setSingleShot(true);
    connect(&m_knownReplyTimer, &QTimer::timeout, this, &TsumeGameSession::playKnownReply);
}

TsumeGameSession::~TsumeGameSession()
{
    stopWorker();
}

void TsumeGameSession::attachAnalyzer(TsumePositionAnalyzer* analyzer)
{
    if (m_analyzer) {
        m_analyzer->cancel();
        m_analyzer->disconnect(this);
        m_analyzer->deleteLater();
    }
    m_analyzer = analyzer;
    connect(m_analyzer, &TsumePositionAnalyzer::finished, this, &TsumeGameSession::evaluationFinished);
}

void TsumeGameSession::setSharedService(TsumeAnalysisService* sharedService)
{
    const bool wasThinking = (m_state == State::Thinking);
    const bool wasInitializing = std::holds_alternative<PhaseInitializing>(m_phase);
    stopWorker();
    m_analyzer->setSharedService(sharedService);
    m_analyzer->configure(m_enginePath, m_store);
    m_replyEvaluator->setSharedService(sharedService);
    m_replyEvaluator->configure(m_enginePath, m_store);
    if (wasThinking) {
        m_phase = PhasePaused{wasInitializing};
        setState(State::Paused);
    }
}

void TsumeGameSession::stopWorker()
{
    m_knownReplyTimer.stop();
    if (m_analyzer) m_analyzer->cancel();
    if (m_replyEvaluator) m_replyEvaluator->stop();
    if (m_defenseSearch) m_defenseSearch->cancel();
}

void TsumeGameSession::configureEngine(const QString& path, TsumeProgressStore* store)
{
    const bool wasThinking = (m_state == State::Thinking);
    const bool wasInitializing = std::holds_alternative<PhaseInitializing>(m_phase);
    stopWorker();
    m_enginePath = path;
    m_store = store;
    m_analyzer->configure(path, store);
    m_replyEvaluator->configure(path, store);
    if (wasThinking) {
        m_phase = PhasePaused{wasInitializing};
        setState(State::Paused);
    }
}

void TsumeGameSession::setState(State state)
{
    m_state = state;
    // 記録は知らせる前に付ける（受け手が履歴を読み直すため）。DB 記録失敗時は確定扱いにしない。
    if (state == State::Ready && !m_attemptRecorded) {
        if (!m_store || m_store->recordAttempt(m_problemId)) m_attemptRecorded = true;
    } else if (state == State::Solved && !m_solvedRecorded) {
        if (!m_store || m_store->recordSolved(m_problemId)) m_solvedRecorded = true;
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
        // 指せない問題では、前の問題の局面・手順のまま続けない（指せる状態を残すと、前の問題を新しい問題として指せる）
        stopWorker();
        m_problemId.clear();
        m_history.clear();
        m_knownLine.clear();
        m_moves.clear();
        m_remaining = 0;
        m_detail.clear();
        m_phase = PhaseFinished{false};
        setState(State::Failed);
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
    m_position.do_move(move);
    m_moves.append(usi);
    emit positionChanged(sfen(), usi);
}

bool TsumeGameSession::play(const QString& text)
{
    if (m_state != State::Ready) return false;
    for (const auto& move : m_position.generate_legal_moves()) {
        if (m_position.move_to_usi(move) != text.toStdString()) continue;
        // 詰将棋では攻め方は必ず王手。打ち歩詰め等は合法手生成で除外済み。
        if (!m_position.gives_check(move)) break;
        m_history.push_back({m_position, m_remaining, m_moves.size(), m_knownLine});
        --m_remaining;
        m_phase = PhaseEvaluatingDefense{};
        setState(State::Thinking);
        apply(move);
        search();
        return true;
    }
    emit moveRejected();
    return false;
}

void TsumeGameSession::search()
{
    stopWorker();
    m_detail.clear();
    setState(State::Thinking);
    if (std::holds_alternative<PhaseInitializing>(m_phase)) {
        m_analyzer->evaluate(sfen(), m_timeLimit);
        return;
    }
    if (knownReply()) {
        // 応手が分かっている間は探索しない。盤は着手の処理の後で直前の手を示すので、応手は play() から戻った後に指す
        m_knownReplyTimer.start(0);
        return;
    }
    searchDefense();
}

std::optional<shogi::Move> TsumeGameSession::knownReply() const
{
    // 玉方の手番で、ここまでに指した手がすべて手順と同じで、手順に続きがあるときだけ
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
    if (m_state != State::Ready || m_position.side_to_move() != m_attacker || played >= m_knownLine.size()
        || !std::equal(m_moves.cbegin(), m_moves.cend(), m_knownLine.cbegin())) return std::nullopt;
    return m_knownLine.at(played);
}

void TsumeGameSession::playKnownReply()
{
    if (m_state != State::Thinking || std::holds_alternative<PhaseInitializing>(m_phase)) return;
    if (!m_position.has_legal_move()) {
        m_remaining = 0;
        m_phase = PhaseFinished{true};
        setState(State::Solved);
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
    m_phase = PhaseAwaitingMove{};
    setState(State::Ready);
}

void TsumeGameSession::searchDefense()
{
    // 応手ゼロ（即詰み）は探索せず Solved へ遷移する。
    // 内蔵判定では play() 呼出し元（タイマーやクリック処理）へ一度戻してから通知する。
    if (!m_position.has_legal_move()) {
        if (!m_enginePath.isEmpty()) {
            m_remaining = 0;
            m_phase = PhaseFinished{true};
            setState(State::Solved);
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
    m_defenseSearch->start(m_position, m_attacker, m_remaining, m_timeLimit);
}

void TsumeGameSession::beginDefenseEvaluation()
{
    // 応手生成・適用には Hayanagi を使用。外部判定には各応手後の攻方手番だけを送る。
    std::vector<shogi::Move> defenses = m_position.generate_legal_moves();
    if (defenses.empty()) {
        m_remaining = 0;
        m_phase = PhaseFinished{true};
        setState(State::Solved);
        emit finished(Outcome::Solved, 0);
        return;
    }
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
    if (m_state != State::Thinking || !eval) return;
    if (index < 0 || static_cast<std::size_t>(index) >= eval->defenses.size()) return;
    m_detail = result.detail;

    using Status = TsumeEvaluation::Status;
    const shogi::Move move = eval->defenses[static_cast<std::size_t>(index)];
    if (result.status == Status::NoMate || (result.status == Status::Mate && result.plies > m_remaining - 1)) {
        m_replyEvaluator->stop();
        apply(move);
        m_phase = PhaseFinished{false};
        setState(State::Failed);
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
    if (m_state != State::Thinking || !eval) return;

    if (m_remaining <= 0) {
        // 残り 0 手で合法応手があるため詰み不能は確定（NoMate 未確認なら手数超過扱い）
        if (!eval->defenses.empty()) apply(eval->defenses.front());
        m_phase = PhaseFinished{false};
        setState(State::Failed);
        emit finished(Outcome::TooLong, 0);
        return;
    }
    if (timedOut) {
        m_detail = tr("すべての応手を時間内に確認できませんでした。時間を増やして再判定できます。");
        m_phase = PhasePaused{false};
        setState(State::Paused);
        emit finished(Outcome::Inconclusive, m_remaining);
        return;
    }
    if (eval->unresolved || !eval->bestDefense.is_valid()) {
        m_phase = PhasePaused{false};
        setState(State::Paused);
        emit finished(Outcome::Inconclusive, m_remaining);
        return;
    }
    const shogi::Move bestDefense = eval->bestDefense;
    const int longest = eval->longest;
    const QStringList bestPv = std::move(eval->bestPv);
    apply(bestDefense);
    // 外部エンジンが返した最長応手後の詰み手順を既知手順へ引き継ぎ、以降のヒント・応手を即時化
    if (longest > 0 && bestPv.size() == longest) {
        m_knownLine = m_moves + bestPv;
    }
    m_remaining = longest;
    m_phase = PhaseAwaitingMove{};
    setState(State::Ready);
}

void TsumeGameSession::evaluationFinished(const TsumeEvaluation& result)
{
    if (m_state != State::Thinking || !std::holds_alternative<PhaseInitializing>(m_phase)) return;
    m_detail = result.detail;
    using Status = TsumeEvaluation::Status;
    if (result.status == Status::Mate) {
        m_remaining = result.plies;
        // 詰みまでの手順が付いていれば覚える（同梱の検証済みの正解手順か、判定器が返した最短の手順）
        if (result.plies > 0 && result.pv.size() == result.plies) m_knownLine = result.pv;
        m_phase = PhaseAwaitingMove{};
        setState(State::Ready);
    } else if (result.status == Status::NoMate) {
        m_phase = PhaseFinished{false};
        setState(State::Failed);
        emit finished(Outcome::InvalidProblem, 0);
    } else {
        m_phase = PhasePaused{true};
        setState(State::Paused);
        emit finished(Outcome::Inconclusive, 0);
    }
}

void TsumeGameSession::searchFinished(const shogi::TsumeResult& result)
{
    if (m_state != State::Thinking || !std::holds_alternative<PhaseEvaluatingDefense>(m_phase)) return;
    using Status = shogi::TsumeStatus;
    if (result.status == Status::Timeout || result.status == Status::Cancelled) {
        if (result.status == Status::Timeout) {
            m_detail = tr("内蔵判定の制限時間に達しました。判定時間を増やすか、問題一覧でKomoringHeightsを選択して再判定できます。");
        }
        m_phase = PhasePaused{false};
        setState(State::Paused);
        emit finished(Outcome::Inconclusive, m_remaining);
        return;
    }
    if (result.status == Status::Mate && result.plies == 0) {
        m_remaining = 0;
        m_phase = PhaseFinished{true};
        setState(State::Solved);
        emit finished(Outcome::Solved, 0);
        return;
    }
    auto reply = result.move;
    if (!reply.is_valid()) {
        // 最終手でまだ応手がある場合（残り0手）、盤上に逃れを示す。
        const auto legal = m_position.generate_legal_moves();
        if (!legal.empty()) reply = legal.front();
    }
    if (reply.is_valid()) apply(reply);
    if (result.status == Status::Mate) {
        m_remaining = result.plies - 1;
        m_phase = PhaseAwaitingMove{};
        setState(State::Ready);
    } else {
        m_phase = PhaseFinished{false};
        setState(State::Failed);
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
    setState(State::Ready);
}

void TsumeGameSession::retry()
{
    const auto* paused = std::get_if<PhasePaused>(&m_phase);
    if (m_state != State::Paused || !paused) return;
    if (paused->wasInitializing) {
        m_phase = PhaseInitializing{};
    } else {
        m_phase = PhaseEvaluatingDefense{};
    }
    search();
}

void TsumeGameSession::cancel()
{
    if (m_state != State::Thinking) return;
    const bool wasInit = std::holds_alternative<PhaseInitializing>(m_phase);
    stopWorker();
    m_phase = PhasePaused{wasInit};
    setState(State::Paused);
}
