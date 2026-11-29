#include "tsumelinereplay.h"
#include "position.h"
#include "tsumecollection.h"
#include "tsumepositionanalyzer.h"
#include <algorithm>

TsumeLineReplay::TsumeLineReplay(QObject* parent)
    : QObject(parent)
    , m_analyzer(new TsumePositionAnalyzer(this))
{
    connect(m_analyzer, &TsumePositionAnalyzer::finished, this, &TsumeLineReplay::evaluationFinished);
}

void TsumeLineReplay::configure(const QString& sfen, const QString& enginePath, TsumeProgressStore* store)
{
    m_analyzer->configure(enginePath, store);
    m_sfen = sfen;
    m_base = Base::Solution;
    m_pending = Pending::None;
    m_solution.clear();
    m_baseMoves.clear();
    m_variation.reset();
    m_examined.clear();
    forgetFailure();
    setLine({});
    m_ply = m_requested = 0;
    m_canBranch = false;
}

void TsumeLineReplay::forgetFailure()
{
    m_replyFailed = false;
    m_detail.clear();
}

bool TsumeLineReplay::canRetry() const
{
    if (loading()) return false;
    return m_replyFailed || (m_base == Base::Solution && !available());
}

void TsumeLineReplay::setLine(const QStringList& moves)
{
    m_moves.clear();
    m_positions.clear();
    ++m_lineRevision;
    shogi::Position position;
    if (moves.isEmpty() || !position.set_sfen(m_sfen.toStdString(), true)) return;
    m_positions.append(QString::fromStdString(position.to_sfen()));
    for (const QString& move : moves) {
        // 正解手順は検証済み、対局の手順は対局で指した手。指せない手があれば、その手前までを出す
        if (!position.apply_usi_move(move.toStdString())) break;
        m_moves.append(move);
        m_positions.append(QString::fromStdString(position.to_sfen()));
    }
    if (m_moves.isEmpty()) m_positions.clear();
}

std::optional<TsumeLineReplay::ReplyMate> TsumeLineReplay::replyMate() const
{
    // 別の応手を確かめている間、表示中の手順はまだ前の変化のまま
    if (loading() || !m_variation || !m_variation->mate) return std::nullopt;
    const int after = m_variation->replyPly + 1;
    if (after >= m_positions.size()) return std::nullopt;
    return ReplyMate{m_positions.at(after), m_moves.at(after - 1), m_moves.mid(after)};
}

int TsumeLineReplay::choicePly() const
{
    if (!available()) return -1;
    for (int ply = m_ply; ply > 0; --ply) {
        if (defenderCanReplyAt(ply)) return ply;
    }
    return -1;
}

std::optional<TsumeEvaluation> TsumeLineReplay::lineResult(int ply) const
{
    if (ply < 0 || ply >= totalPlies()) return std::nullopt;
    // 手順 line の ply 手目の応手の後の、詰みまでの手順
    const auto mateAfter = [ply](const QStringList& line) {
        return TsumeEvaluation{TsumeEvaluation::Status::Mate, static_cast<int>(line.size()) - ply - 1, line.mid(ply + 1), {}};
    };
    if (!m_variation) {
        if (m_base == Base::Solution) return mateAfter(m_moves);
        return std::nullopt;   // 対局の手順の応手の後は、最短の詰みとは限らない
    }
    // 最後の応手とその後の手は、判定器が返した詰みまでの手順（詰まない応手は、その応手で手順が終わる）
    if (ply >= m_variation->replyPly) {
        if (m_variation->mate) return mateAfter(m_moves);
        return TsumeEvaluation{TsumeEvaluation::Status::NoMate, 0, {}, {}};
    }
    // 元の手順と分かれる前の手は、元の手順の手
    if (ply < m_variation->firstPly && m_base == Base::Solution) return mateAfter(m_baseMoves);
    return std::nullopt;
}

bool TsumeLineReplay::defenderCanReplyAt(int ply) const
{
    // 手順は攻め方の手から始まるので、奇数手を指した局面が玉方の手番
    if (ply % 2 == 0 || ply < 0 || ply >= m_positions.size()) return false;
    shogi::Position position;
    return position.set_sfen(m_positions.at(ply).toStdString(), true) && position.has_legal_move();
}

void TsumeLineReplay::display(int ply)
{
    m_ply = std::clamp(ply, 0, totalPlies());
    m_canBranch = defenderCanReplyAt(m_ply);
    emit positionChanged(m_positions.at(m_ply), m_ply ? m_moves.at(m_ply - 1) : QString());
    emit stateChanged();
}

void TsumeLineReplay::showSolution(int ply, int milliseconds)
{
    if (m_sfen.isEmpty()) return;
    m_requested = std::max(0, ply);
    if (m_pending == Pending::Solution) return;
    m_analyzer->cancel();
    m_pending = Pending::None;
    m_base = Base::Solution;
    m_variation.reset();
    forgetFailure();
    m_baseMoves = m_solution;
    setLine(m_solution);
    if (available()) {
        display(m_requested);
        return;
    }
    m_pending = Pending::Solution;
    emit positionChanged(m_sfen, {});
    emit stateChanged();
    m_analyzer->evaluate(m_sfen, milliseconds, true);
}

void TsumeLineReplay::showGame(const QStringList& moves)
{
    if (m_sfen.isEmpty()) return;
    m_analyzer->cancel();
    m_pending = Pending::None;
    m_base = Base::Game;
    m_variation.reset();
    forgetFailure();
    m_baseMoves = moves;
    setLine(moves);
    if (!available()) {
        m_ply = m_requested = 0;
        m_canBranch = false;
        emit stateChanged();
        return;
    }
    int ply = totalPlies();
    for (int candidate = totalPlies(); candidate > 0; --candidate) {
        if (!defenderCanReplyAt(candidate)) continue;
        ply = candidate;
        break;
    }
    m_requested = ply;
    display(ply);
}

void TsumeLineReplay::seek(int ply)
{
    m_requested = std::max(0, ply);
    if (loading() || !available()) return;
    forgetFailure();
    display(m_requested);
}

TsumeLineReplay::Reply TsumeLineReplay::playReplyAt(int ply, const QString& move, int milliseconds,
                                                     const std::optional<TsumeEvaluation>& known)
{
    if (loading() || !defenderCanReplyAt(ply)) return Reply::Rejected;
    const int shown = m_ply;
    m_ply = ply;
    m_canBranch = true;
    const Reply reply = playReply(move, milliseconds, known);
    if (reply == Reply::Rejected) {
        m_ply = shown;
        m_canBranch = defenderCanReplyAt(shown);
    }
    return reply;
}

TsumeLineReplay::Reply TsumeLineReplay::playReply(const QString& move, int milliseconds,
                                                  const std::optional<TsumeEvaluation>& known)
{
    if (!canBranch()) return Reply::Rejected;
    shogi::Position position;
    if (!position.set_sfen(m_positions.at(m_ply).toStdString(), true)) return Reply::Rejected;
    const std::string text = move.toStdString();
    bool legal = false;
    for (const auto& candidate : position.generate_legal_moves()) {
        if (position.move_to_usi(candidate) != text) continue;
        position.do_move(candidate);
        legal = true;
        break;
    }
    if (!legal) return Reply::Rejected;
    forgetFailure();
    // 表示中の手順の応手は、探索せずに1手進める
    if (m_ply < totalPlies() && m_moves.at(m_ply) == move) {
        display(m_ply + 1);
        return Reply::Shown;
    }
    // 元の手順と分かれた局面で元の手順の応手を指したら、元の手順に戻して1手進める
    if (m_variation && m_variation->firstPly == m_ply && m_ply < m_baseMoves.size() && m_baseMoves.at(m_ply) == move) {
        const int ply = m_ply + 1;
        m_variation.reset();
        setLine(m_baseMoves);
        display(ply);
        return Reply::Shown;
    }
    m_reply = {m_ply, move, QString::fromStdString(position.to_sfen())};
    if (known && known->status != TsumeEvaluation::Status::Unknown) {
        replyChecked(*known);
        return Reply::Branched;
    }
    startReplyCheck(milliseconds);
    return Reply::Checking;
}

void TsumeLineReplay::startReplyCheck(int milliseconds)
{
    m_pending = Pending::Reply;
    // 盤は応手を指した局面を出す。確かめられなければ、応手を指す前の局面に戻す
    emit positionChanged(m_reply.sfen, m_reply.move);
    emit stateChanged();
    m_analyzer->evaluate(m_reply.sfen, milliseconds, true);
}

void TsumeLineReplay::leaveVariation()
{
    if (loading() || !m_variation) return;
    const int ply = m_variation->firstPly;
    m_variation.reset();
    forgetFailure();
    setLine(m_baseMoves);
    display(ply);
}

void TsumeLineReplay::retry(int milliseconds)
{
    if (!canRetry()) return;
    if (m_replyFailed) {
        forgetFailure();
        startReplyCheck(milliseconds);
        return;
    }
    showSolution(m_requested, milliseconds);
}

void TsumeLineReplay::cancel()
{
    m_analyzer->cancel();
    const Pending pending = m_pending;
    m_pending = Pending::None;
    if (pending == Pending::Solution) {
        m_detail = tr("正解手順の確認を中断しました。「再判定」でやり直せます。");
        emit stateChanged();
    } else if (pending == Pending::Reply) {
        m_replyFailed = true;
        m_detail = tr("応手の確認を中断しました。「再判定」でやり直せます。");
        display(m_reply.ply);
    }
}

void TsumeLineReplay::evaluationFinished(const TsumeEvaluation& result)
{
    const Pending pending = m_pending;
    m_pending = Pending::None;
    if (pending == Pending::Solution) solutionLoaded(result);
    else if (pending == Pending::Reply) replyChecked(result);
}

void TsumeLineReplay::solutionLoaded(const TsumeEvaluation& result)
{
    if (result.status != TsumeEvaluation::Status::Mate || result.pv.size() != result.plies
        || !TsumeCollection::validMateLine(m_sfen, result.pv)) {
        m_detail = result.status == TsumeEvaluation::Status::NoMate
            ? tr("この局面には詰み手順がありません。")
            : tr("正解手順を確認できませんでした。判定時間を増やして「再判定」してください。");
        if (!result.detail.isEmpty()) m_detail += QLatin1Char('\n') + result.detail;
        emit stateChanged();
        return;
    }
    m_solution = result.pv;
    m_baseMoves = m_solution;
    setLine(m_solution);
    display(m_requested);
}

void TsumeLineReplay::replyChecked(const TsumeEvaluation& result)
{
    using Status = TsumeEvaluation::Status;
    const bool mate = result.status == Status::Mate && result.pv.size() == result.plies
        && TsumeCollection::validMateLine(m_reply.sfen, result.pv);
    if (!mate && result.status != Status::NoMate) {
        // 確かめられなかった応手では手順を変えず、応手を指す前の局面に戻す
        m_replyFailed = true;
        m_detail = tr("この応手の後の詰みを確認できませんでした。判定時間を増やして「再判定」してください。");
        if (!result.detail.isEmpty()) m_detail += QLatin1Char('\n') + result.detail;
        display(m_reply.ply);
        return;
    }
    QStringList moves = m_moves.mid(0, m_reply.ply);
    moves.append(m_reply.move);
    if (mate) moves += result.pv;
    Variation variation;
    variation.firstPly = m_variation ? std::min(m_variation->firstPly, m_reply.ply) : m_reply.ply;
    variation.replyPly = m_reply.ply;
    variation.mate = mate;
    variation.plies = mate ? result.plies : 0;
    m_variation = variation;
    setLine(moves);
    // 表示した変化を覚える（同じ手順を何度表示しても1つ）
    const bool known = std::any_of(m_examined.cbegin(), m_examined.cend(), [this](const ExaminedLine& line) {
        return line.moves == m_moves;
    });
    if (!known) m_examined.append({m_moves, variation});
    display(m_reply.ply + 1);
}
