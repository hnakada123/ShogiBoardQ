/// @file tsumepiecerole.cpp
/// @brief 詰将棋対局の「この駒の働きを調べる」の実装

#include "tsumepiecerole.h"

#include "position.h"
#include "tsumepositionops.h"

#include <QMap>

#include <algorithm>
#include <array>

namespace {
/// 局面 sfen を読む（読めなければ false）
bool readPosition(const QString& sfen, shogi::Position* out)
{
    return out->set_sfen(sfen.toStdString(), true);
}

/// 局面 position で手 usi を指す（合法手でなければ false。局面は変えない）
bool playMove(shogi::Position& position, const QString& usi)
{
    return TsumePositionOps::tryApplyUsiMove(position, usi);
}

/// 局面 position の合法手と、指した後の局面
QMap<QString, QString> legalReplies(const shogi::Position& source)
{
    QMap<QString, QString> replies;
    shogi::Position position = source;
    for (const auto& move : position.generate_legal_moves()) {
        shogi::MoveUndo undo;
        const QString usi = QString::fromStdString(position.move_to_usi(move));
        position.make_move(move, undo);
        replies.insert(usi, QString::fromStdString(position.to_sfen()));
        position.unmake_move(move, undo);
    }
    return replies;
}

/// 駒を除いた局面（攻め方の手番）。toHand なら玉方の持駒にする（成駒は元の駒）
TsumePieceRole::Removal makeRemoval(const shogi::Position& start, int sq, bool toHand)
{
    TsumePieceRole::Removal removal;
    if (sq < 0 || sq >= shogi::kSquareCount) return removal;
    const int encoded = start.piece_at(sq);
    if (shogi::is_empty(encoded)) return removal;
    const shogi::PieceType pt = shogi::piece_type(encoded);
    if (toHand && pt == shogi::PieceType::King) return removal;
    shogi::Position edited = start;
    edited.set_piece(sq, shogi::Color::Black, shogi::PieceType::Empty);
    if (toHand) {
        const shogi::Color defender = shogi::opposite(start.side_to_move());
        const shogi::PieceType base = shogi::unpromote(pt);
        if (!edited.set_hand_count(defender, base, edited.hand_count(defender, base) + 1)) {
            return removal;
        }
    }
    removal.applicable = true;
    removal.sfen = QString::fromStdString(edited.to_sfen());
    removal.exposesKing = edited.is_in_check(shogi::opposite(edited.side_to_move()));
    return removal;
}

/// 除いた局面を確かめるか（作れて、玉に王手がかからない）
bool evaluable(const TsumePieceRole::Removal& removal)
{
    return removal.applicable && !removal.exposesKing;
}
} // namespace

std::optional<TsumeEvaluation> TsumePieceRole::Finding::originalEvaluation() const
{
    if (original.kind == Outcome::Kind::Mate)
        return TsumeEvaluation{TsumeEvaluation::Status::Mate, original.plies, original.line, {}};
    if (original.kind == Outcome::Kind::NoMate) return TsumeEvaluation{TsumeEvaluation::Status::NoMate, 0, {}, {}};
    return std::nullopt;
}

TsumePieceRole::TsumePieceRole(QObject* parent)
    : TsumePieceRole(nullptr, parent)
{
}

TsumePieceRole::TsumePieceRole(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_evaluator(new TsumeReplyBatchEvaluator(sharedService, this))
{
    // 盤で指した応手・手順の再生・応手の一覧を先にする
    m_evaluator->setPriority(TsumeAnalysisService::Priority::Background);
    connect(m_evaluator, &TsumeReplyBatchEvaluator::itemEvaluated, this, &TsumePieceRole::onItemEvaluated);
    connect(m_evaluator, &TsumeReplyBatchEvaluator::finished, this, &TsumePieceRole::onBatchFinished);
    m_stageTimer.setSingleShot(true);
    m_stageTimer.setInterval(0);
    connect(&m_stageTimer, &QTimer::timeout, this, &TsumePieceRole::advanceStage);
}

void TsumePieceRole::configure(const QString& enginePath, TsumeEvaluationCache* cache)
{
    cancel();
    m_evaluator->configure(enginePath, cache);
    m_report = Report{};
    m_stage = Stage::Idle;
    m_originalPositions.clear();
    m_removedPositions.clear();
    m_pieceSquareAtPly.clear();
    m_candidates.clear();
    m_solutionKeys.clear();
    ++m_reportRevision;
    ++m_findingsRevision;
    emit changed();
}

QString TsumePieceRole::positionSfenAt(int ply, bool removed) const
{
    const auto& list = removed ? m_removedPositions : m_originalPositions;
    if (ply < 0 || static_cast<std::size_t>(ply) >= list.size()) return {};
    return list[static_cast<std::size_t>(ply)].sfen;
}

std::optional<BoardSquare> TsumePieceRole::originOf(const QStringList& moves, int ply, BoardSquare square)
{
    // 盤の各マスの駒が、開始局面のどのマスにあったか（打った駒は無効なマス）
    std::array<BoardSquare, 81> origin;
    for (int file = 1; file <= 9; ++file)
        for (int rank = 1; rank <= 9; ++rank) origin[static_cast<std::size_t>((rank - 1) * 9 + file - 1)] = {file, rank};
    const auto slot = [](BoardSquare s) { return static_cast<std::size_t>((s.rank - 1) * 9 + s.file - 1); };
    const int count = std::min(ply, static_cast<int>(moves.size()));
    for (int i = 0; i < count; ++i) {
        const std::optional<UsiMove> move = UsiMove::parse(moves.at(i));
        if (!move || !move->isValid()) return std::nullopt;
        if (move->isDrop()) {
            origin[slot(move->to)] = BoardSquare{};
            continue;
        }
        origin[slot(move->to)] = origin[slot(move->from)];
        origin[slot(move->from)] = BoardSquare{};
    }
    if (!square.isValid()) return std::nullopt;
    const BoardSquare found = origin[slot(square)];
    if (!found.isValid()) return std::nullopt;
    return found;
}

bool TsumePieceRole::start(const QString& startSfen, const QStringList& solution, BoardSquare square, int milliseconds)
{
    cancel();
    shogi::Position start;
    if (!readPosition(startSfen, &start) || !square.isValid() || solution.isEmpty()
        || solution.size() > TsumePositionOps::kMaxMateLinePlies) {
        return false;
    }
    const int sq = TsumePositionOps::toShogiSquare(square);
    const int encoded = start.piece_at(sq);
    const Piece piece = TsumePositionOps::fromShogiPiece(encoded);
    const Turn defender = start.side_to_move() == shogi::Color::Black ? Turn::White : Turn::Black;
    if (piece == Piece::None || piece == makePiece(defender, PieceKind::King)) return false;

    // 正解手順の局面（Position と SFEN を 1 回だけ構築）
    shogi::Position position = start;
    std::vector<CachedPosition> originalPositions;
    originalPositions.reserve(static_cast<std::size_t>(solution.size()) + 1);
    originalPositions.push_back(CachedPosition{position, QString::fromStdString(position.to_sfen())});
    for (const QString& move : solution) {
        if (!playMove(position, move)) return false;
        originalPositions.push_back(CachedPosition{position, QString::fromStdString(position.to_sfen())});
    }

    m_report = Report{};
    m_report.startSfen = startSfen;
    m_report.solution = solution;
    m_report.square = square;
    m_report.piece = piece;
    m_pieceSquareAtPly.clear();
    m_pieceSquareAtPly.reserve(solution.size() + 1);
    BoardSquare current = square;
    m_pieceSquareAtPly.append(current);
    for (qsizetype i = 0; i < solution.size(); ++i) {
        if (current.isValid()) {
            const UsiMove move = UsiMove::fromString(solution.at(i));
            if (!move.isDrop() && move.from == current) {
                m_report.movedAt.append(static_cast<int>(i) + 1);
                current = move.to;
            } else if (move.to == current) {
                m_report.capturedAt = static_cast<int>(i) + 1;
                current = BoardSquare{};
            }
        }
        m_pieceSquareAtPly.append(current);
    }
    m_report.toDefenderHand = makeRemoval(start, sq, true);
    m_report.removed = makeRemoval(start, sq, false);

    m_milliseconds = std::clamp(milliseconds, 1, 300'000);
    m_replyDetailPhase = false;
    m_originalPositions = std::move(originalPositions);
    m_removedPositions.clear();
    m_candidates.clear();
    m_solutionKeys.clear();
    m_solutionKeys.reserve(m_originalPositions.size());
    for (const CachedPosition& solPos : m_originalPositions) {
        m_solutionKeys.insert(solPos.position.position_key());
    }
    ++m_reportRevision;
    ++m_findingsRevision;

    QList<Job> jobs;
    QList<TsumeReplyBatchEvaluator::Item> items;
    if (evaluable(m_report.toDefenderHand)) {
        jobs.append(Job{Job::Target::HandRemoval});
        items.append({{}, m_report.toDefenderHand.sfen});
    }
    if (evaluable(m_report.removed)) {
        jobs.append(Job{Job::Target::BoxRemoval});
        items.append({{}, m_report.removed.sfen});
    }
    if (jobs.isEmpty()) {
        finish(Stage::Done);
        return true;
    }
    // 1. 駒を除いた局面は手数・詰み有無だけあれば十分（手順復元を省いて高速化）
    startJobs(Stage::Removal, jobs, items, false);
    return true;
}

void TsumePieceRole::cancel()
{
    m_stageTimer.stop();
    if (!running()) return;
    m_evaluator->stop();
    finish(Stage::Cancelled);
}

void TsumePieceRole::startJobs(Stage stage, const QList<Job>& jobs,
                               const QList<TsumeReplyBatchEvaluator::Item>& items, bool requireLine)
{
    m_stage = stage;
    m_jobs = jobs;
    m_checked = 0;
    emit changed();
    m_evaluator->start(items, m_milliseconds, TsumeReplyBatchEvaluator::BudgetMode::PerItem, requireLine);
}

void TsumePieceRole::finish(Stage stage)
{
    m_stage = stage;
    m_replyDetailPhase = false;
    m_jobs.clear();
    m_checked = 0;
    emit changed();
}

bool TsumePieceRole::needsDetailLine(const Outcome& outcome)
{
    return outcome.kind == Outcome::Kind::Mate && outcome.line.size() != outcome.plies;
}

TsumePieceRole::Outcome TsumePieceRole::outcomeOf(const TsumeEvaluation& result)
{
    Outcome outcome;
    switch (result.status) {
    case TsumeEvaluation::Status::Mate:
        outcome.kind = Outcome::Kind::Mate;
        outcome.plies = result.plies;
        outcome.line = result.pv;
        break;
    case TsumeEvaluation::Status::NoMate:
        outcome.kind = Outcome::Kind::NoMate;
        break;
    case TsumeEvaluation::Status::Unknown:
        outcome.kind = Outcome::Kind::Unknown;
        outcome.detail = result.detail;
        break;
    }
    return outcome;
}

void TsumePieceRole::onItemEvaluated(int index, const TsumeReplyBatchEvaluator::Item& /*item*/,
                                     const TsumeEvaluation& result, int /*triedMs*/)
{
    if (!running() || index < 0 || index >= m_jobs.size()) return;
    ++m_checked;
    const Job job = m_jobs.at(index);
    const Outcome outcome = outcomeOf(result);
    if (outcome.kind == Outcome::Kind::Unknown
        && job.target != Job::Target::OriginalDetail
        && job.target != Job::Target::RemovedDetail) {
        ++m_report.unknownCount;
    }
    const int total = static_cast<int>(m_report.solution.size());
    switch (job.target) {
    case Job::Target::HandRemoval:
        m_report.toDefenderHand.outcome = outcome;
        break;
    case Job::Target::BoxRemoval:
        m_report.removed.outcome = outcome;
        break;
    case Job::Target::Line:
        // 確かめられなかった局面は、詰まなくなったとは数えない
        if (outcome.kind != Outcome::Kind::Unknown
            && !(outcome.kind == Outcome::Kind::Mate && outcome.plies == total - job.ply)) {
            m_report.lastFailingPly = std::max(m_report.lastFailingPly, job.ply);
        }
        break;
    case Job::Target::Original: {
        CandidateState& state = m_candidates[job.candidate];
        state.finding.original = outcome;
        if (!needsDetailLine(state.finding.original) && !needsDetailLine(state.finding.removed)) {
            judgeCandidate(job.candidate);
        }
        break;
    }
    case Job::Target::Removed: {
        CandidateState& state = m_candidates[job.candidate];
        state.finding.removed = outcome;
        if (!needsDetailLine(state.finding.original) && !needsDetailLine(state.finding.removed)) {
            judgeCandidate(job.candidate);
        }
        break;
    }
    case Job::Target::OriginalDetail: {
        CandidateState& state = m_candidates[job.candidate];
        if (outcome.kind == Outcome::Kind::Mate && outcome.line.size() == outcome.plies) {
            state.finding.original = outcome;
        }
        if (state.pendingDetailJobs > 0 && --state.pendingDetailJobs == 0) {
            judgeCandidate(job.candidate);
        }
        break;
    }
    case Job::Target::RemovedDetail: {
        CandidateState& state = m_candidates[job.candidate];
        if (outcome.kind == Outcome::Kind::Mate && outcome.line.size() == outcome.plies) {
            state.finding.removed = outcome;
        }
        if (state.pendingDetailJobs > 0 && --state.pendingDetailJobs == 0) {
            judgeCandidate(job.candidate);
        }
        break;
    }
    }
    emit changed();
}

void TsumePieceRole::onBatchFinished(bool /*timedOut*/)
{
    if (running()) m_stageTimer.start();
}

void TsumePieceRole::advanceStage()
{
    if (!running()) return;
    switch (m_stage) {
    case Stage::Removal: {
        const Removal& primary = m_report.compared();
        const int total = static_cast<int>(m_report.solution.size());
        if (!evaluable(primary)) {
            finish(Stage::Done);
            return;
        }
        if (primary.outcome.kind == Outcome::Kind::Mate && primary.outcome.plies == total) {
            m_report.sameLength = true;
            finish(Stage::Done);
            return;
        }
        startLineStage();
        return;
    }
    case Stage::Line:
        finishLineStage();
        return;
    case Stage::Replies:
        if (!m_replyDetailPhase && startReplyDetailPhase()) return;
        m_report.repliesChecked = true;
        finish(Stage::Done);
        return;
    default:
        return;
    }
}

void TsumePieceRole::startLineStage()
{
    const Removal& primary = m_report.compared();
    const int total = static_cast<int>(m_report.solution.size());
    // 除いた局面でも正解手順を指せる所まで（駒を動かす手の前まで）
    shogi::Position position;
    if (!readPosition(primary.sfen, &position)) {
        finish(Stage::Done);
        return;
    }
    m_removedPositions.clear();
    m_removedPositions.reserve(static_cast<std::size_t>(m_report.solution.size()) + 1);
    m_removedPositions.push_back(CachedPosition{position, QString::fromStdString(position.to_sfen())});
    for (const QString& move : std::as_const(m_report.solution)) {
        if (!playMove(position, move)) break;
        m_removedPositions.push_back(CachedPosition{position, QString::fromStdString(position.to_sfen())});
    }
    m_report.comparablePlies = static_cast<int>(m_removedPositions.size()) - 1;
    // 開始局面（0手）は 1. で確かめた
    const Outcome& first = primary.outcome;
    if (first.kind != Outcome::Kind::Unknown && !(first.kind == Outcome::Kind::Mate && first.plies == total))
        m_report.lastFailingPly = 0;

    QList<Job> jobs;
    QList<TsumeReplyBatchEvaluator::Item> items;
    for (int ply = 2; ply < total && ply <= m_report.comparablePlies; ply += 2) {
        Job job{Job::Target::Line};
        job.ply = ply;
        jobs.append(job);
        items.append({{}, m_removedPositions[static_cast<std::size_t>(ply)].sfen});
    }
    if (jobs.isEmpty()) {
        finishLineStage();
        return;
    }
    // 2. 正解手順上の局面は手数の一致だけ見れば十分（手順復元を省いて高速化）
    startJobs(Stage::Line, jobs, items, false);
}

void TsumePieceRole::finishLineStage()
{
    m_report.lineChecked = true;
    startRepliesStage();
}

void TsumePieceRole::startRepliesStage()
{
    const int total = static_cast<int>(m_report.solution.size());
    QList<Job> jobs;
    QList<TsumeReplyBatchEvaluator::Item> items;
    m_replyDetailPhase = false;
    m_candidates.clear();
    constexpr qsizetype kMaxReplyJobs = 300;
    for (int ply = 1; ply < total && ply <= m_report.comparablePlies && jobs.size() < kMaxReplyJobs; ply += 2) {
        const std::size_t uPly = static_cast<std::size_t>(ply);
        const QMap<QString, QString> original = legalReplies(m_originalPositions[uPly].position);
        const QMap<QString, QString> removed = legalReplies(m_removedPositions[uPly].position);
        QStringList moves = original.keys();
        for (auto it = removed.cbegin(); it != removed.cend(); ++it)
            if (!original.contains(it.key())) moves.append(it.key());
        for (const QString& move : std::as_const(moves)) {
            if (jobs.size() >= kMaxReplyJobs) break;
            if (move == m_report.solution.at(ply)) continue;
            CandidateState state;
            state.finding.ply = ply;
            state.finding.move = move;
            const int index = static_cast<int>(m_candidates.size());
            state.finding.originalAfterSfen = original.value(move);
            if (state.finding.originalAfterSfen.isEmpty()) {
                state.finding.original.kind = Outcome::Kind::Illegal;
            } else {
                Job job{Job::Target::Original};
                job.candidate = index;
                jobs.append(job);
                items.append({move, state.finding.originalAfterSfen});
            }
            state.finding.removedAfterSfen = removed.value(move);
            if (state.finding.removedAfterSfen.isEmpty()) {
                state.finding.removed.kind = Outcome::Kind::Illegal;
            } else {
                Job job{Job::Target::Removed};
                job.candidate = index;
                jobs.append(job);
                items.append({move, state.finding.removedAfterSfen});
            }
            m_candidates.append(std::move(state));
        }
    }
    if (jobs.isEmpty()) {
        m_report.repliesChecked = true;
        finish(Stage::Done);
        return;
    }
    // 第1段階は手数のみ（LengthOnly）で高速に全応手を振るい分け、差が出た応手だけ第2段階で手順を取得する
    startJobs(Stage::Replies, jobs, items, false);
}

bool TsumePieceRole::startReplyDetailPhase()
{
    using Kind = Outcome::Kind;
    QList<Job> jobs;
    QList<TsumeReplyBatchEvaluator::Item> items;
    for (qsizetype i = 0; i < m_candidates.size(); ++i) {
        CandidateState& state = m_candidates[i];
        state.pendingDetailJobs = 0;
        const Finding& cand = state.finding;
        if (cand.original.kind == Kind::Pending || cand.removed.kind == Kind::Pending) continue;
        if (cand.original.kind == Kind::Unknown || cand.removed.kind == Kind::Unknown) continue;
        if (cand.original.sameAs(cand.removed)) continue;
        if (needsDetailLine(cand.original) && !cand.originalAfterSfen.isEmpty()) {
            Job job{Job::Target::OriginalDetail};
            job.candidate = static_cast<int>(i);
            jobs.append(job);
            items.append({cand.move, cand.originalAfterSfen});
            ++state.pendingDetailJobs;
        }
        if (needsDetailLine(cand.removed) && !cand.removedAfterSfen.isEmpty()) {
            Job job{Job::Target::RemovedDetail};
            job.candidate = static_cast<int>(i);
            jobs.append(job);
            items.append({cand.move, cand.removedAfterSfen});
            ++state.pendingDetailJobs;
        }
    }
    if (jobs.isEmpty()) return false;
    m_replyDetailPhase = true;
    startJobs(Stage::Replies, jobs, items, true);
    return true;
}

void TsumePieceRole::judgeCandidate(int index)
{
    CandidateState& state = m_candidates[index];
    if (state.judged) return;
    const Finding& candidate = state.finding;
    using Kind = Outcome::Kind;
    if (candidate.original.kind == Kind::Pending || candidate.removed.kind == Kind::Pending) return;
    // 確かめられなかった応手は比べない（数は unknownCount に入れてある）
    if (candidate.original.kind == Kind::Unknown || candidate.removed.kind == Kind::Unknown) return;
    state.judged = true;
    if (candidate.original.sameAs(candidate.removed)) return;
    // 原図で正解手順の局面に合流する応手は、正解手順と同じ所で効いている
    if (candidate.original.kind == Kind::Mate
        && joinsSolution(candidate.originalAfterSfen, candidate.original.line)) {
        return;
    }
    Finding finding = candidate;
    if (finding.original.kind == Kind::Mate && finding.ply >= 0 && finding.ply < m_pieceSquareAtPly.size()) {
        const BoardSquare current = m_pieceSquareAtPly.at(finding.ply);
        finding.pieceMoves = current.isValid() && pieceMovesIn(current, finding.move, finding.original.line);
    }
    // 手数の順に並べる（局面は手数の順に確かめるが、同じ局面の応手は確かめ終えた順になる）
    const auto at = std::upper_bound(m_report.findings.begin(), m_report.findings.end(), finding.ply,
                                     [](int ply, const Finding& other) { return ply < other.ply; });
    m_report.findings.insert(at, std::move(finding));
    ++m_findingsRevision;
}

bool TsumePieceRole::joinsSolution(const QString& afterSfen, const QStringList& line) const
{
    shogi::Position position;
    if (!readPosition(afterSfen, &position)) return false;
    const auto matchesSolution = [this](const shogi::Position& pos) {
        if (m_solutionKeys.count(pos.position_key()) == 0) return false;
        for (const CachedPosition& sol : m_originalPositions) {
            if (TsumePositionOps::samePosition(pos, sol.position)) return true;
        }
        return false;
    };
    if (matchesSolution(position)) return true;
    // 詰んだ局面（最後の手の後）で同じになるだけなら、合流とは呼ばない
    for (qsizetype i = 0; i + 1 < line.size(); ++i) {
        if (!playMove(position, line.at(i))) return false;
        if (matchesSolution(position)) return true;
    }
    return false;
}

bool TsumePieceRole::pieceMovesIn(BoardSquare from, const QString& reply, const QStringList& line)
{
    BoardSquare current = from;
    QStringList moves{reply};
    moves += line;
    for (const QString& text : std::as_const(moves)) {
        const UsiMove move = UsiMove::fromString(text);
        if (!move.isDrop() && move.from == current) return true;
        if (move.to == current) return false;
    }
    return false;
}
