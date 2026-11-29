#include "tsumelinereplay.h"

#include "position.h"
#include "tsumepositionanalyzer.h"
#include "tsumepositionops.h"

#include <algorithm>
#include <utility>

namespace {
bool isValidMateEvaluation(const QString& sfen, const TsumeEvaluation& result)
{
    return result.status == TsumeEvaluation::Status::Mate
        && result.pv.size() == result.plies
        && TsumePositionOps::validateMateLine(sfen, result.pv).valid;
}
} // namespace

TsumeLineReplay::TsumeLineReplay(QObject* parent)
    : TsumeLineReplay(nullptr, parent)
{
}

TsumeLineReplay::TsumeLineReplay(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
{
    attachAnalyzer(sharedService ? new TsumePositionAnalyzer(sharedService, this)
                                 : new TsumePositionAnalyzer(this));
}

void TsumeLineReplay::attachAnalyzer(TsumePositionAnalyzer* analyzer)
{
    if (m_analyzer) {
        m_analyzer->cancel();
        m_analyzer->disconnect(this);
        m_analyzer->deleteLater();
    }
    m_analyzer = analyzer;
    connect(m_analyzer, &TsumePositionAnalyzer::finished, this, &TsumeLineReplay::evaluationFinished);
}

void TsumeLineReplay::setSharedService(TsumeAnalysisService* sharedService)
{
    if (m_analyzer) m_analyzer->cancel();
    m_async = AsyncIdle{};
    m_analyzer->setSharedService(sharedService);
    m_analyzer->configure(m_enginePath, m_store);
}

void TsumeLineReplay::configure(const QString& sfen, const QString& enginePath, TsumeProgressStore* store)
{
    m_enginePath = enginePath;
    m_store = store;
    m_analyzer->configure(enginePath, store);
    m_sfen = sfen;
    m_base = Base::Solution;
    m_async = AsyncIdle{};
    m_solution.clear();
    m_baseMoves.clear();
    m_variation.reset();
    m_examinedSolution.clear();
    m_examinedGame.clear();
    setLine({});
    m_ply = m_requested = 0;
}

TsumeLineReplay::Pending TsumeLineReplay::pending() const
{
    if (std::holds_alternative<AsyncLoadingSolution>(m_async)) return Pending::Solution;
    if (std::holds_alternative<AsyncCheckingReply>(m_async)) return Pending::Reply;
    return Pending::None;
}

QString TsumeLineReplay::detail() const
{
    if (const auto* fail = std::get_if<AsyncFailedSolution>(&m_async)) return fail->detail;
    if (const auto* fail = std::get_if<AsyncFailedReply>(&m_async)) return fail->detail;
    return {};
}

const QList<TsumeLineReplay::ExaminedLine>& TsumeLineReplay::examinedLines() const
{
    return m_base == Base::Solution ? m_examinedSolution : m_examinedGame;
}

QString TsumeLineReplay::positionAt(int ply) const
{
    return (ply >= 0 && ply < m_steps.size()) ? m_steps.at(ply).sfen : QString();
}

void TsumeLineReplay::forgetFailure()
{
    if (std::holds_alternative<AsyncFailedSolution>(m_async)
        || std::holds_alternative<AsyncFailedReply>(m_async)) {
        m_async = AsyncIdle{};
    }
}

bool TsumeLineReplay::canRetry() const
{
    if (loading()) return false;
    return std::holds_alternative<AsyncFailedReply>(m_async)
        || (m_base == Base::Solution && !available());
}

void TsumeLineReplay::setLine(const QStringList& moves)
{
    m_moves.clear();
    m_steps.clear();
    ++m_lineRevision;
    shogi::Position position;
    if (moves.isEmpty() || !position.set_sfen(m_sfen.toStdString(), true)) return;
    m_steps.reserve(moves.size() + 1);
    m_steps.append(Step{QString::fromStdString(position.to_sfen()), false});
    for (const QString& move : moves) {
        // 正解手順は検証済み、対局の手順は対局で指した手。指せない手があれば、その手前までを出す
        if (!position.apply_usi_move(move.toStdString())) break;
        m_moves.append(move);
        const int ply = static_cast<int>(m_moves.size());
        const bool hasReplies = (ply % 2 == 1) && position.has_legal_move();
        m_steps.append(Step{QString::fromStdString(position.to_sfen()), hasReplies});
    }
    if (m_moves.isEmpty()) m_steps.clear();
}

std::optional<TsumeLineReplay::ReplyMate> TsumeLineReplay::replyMate() const
{
    // 別の応手を確かめている間、表示中の手順はまだ前の変化のまま
    if (loading() || !m_variation || !m_variation->mate) return std::nullopt;
    const int after = m_variation->replyPly + 1;
    if (after >= m_steps.size()) return std::nullopt;
    return ReplyMate{m_steps.at(after).sfen, m_moves.at(after - 1), m_moves.mid(after)};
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
    return ply >= 0 && ply < m_steps.size() && m_steps.at(ply).hasReplies;
}

void TsumeLineReplay::display(int ply)
{
    m_ply = std::clamp(ply, 0, totalPlies());
    emit positionChanged(m_steps.at(m_ply).sfen, m_ply ? m_moves.at(m_ply - 1) : QString());
    emit stateChanged();
}

void TsumeLineReplay::showSolution(int ply, int milliseconds)
{
    if (m_sfen.isEmpty()) return;
    m_requested = std::max(0, ply);
    if (std::holds_alternative<AsyncLoadingSolution>(m_async)) return;
    m_analyzer->cancel();
    m_async = AsyncIdle{};
    m_base = Base::Solution;
    m_variation.reset();
    m_baseMoves = m_solution;
    setLine(m_solution);
    if (available()) {
        display(m_requested);
        return;
    }
    m_async = AsyncLoadingSolution{};
    emit positionChanged(m_sfen, {});
    emit stateChanged();
    m_analyzer->evaluate(m_sfen, milliseconds, true);
}

void TsumeLineReplay::showGame(const QStringList& moves)
{
    if (m_sfen.isEmpty()) return;
    m_analyzer->cancel();
    m_async = AsyncIdle{};
    m_base = Base::Game;
    m_variation.reset();
    m_baseMoves = moves;
    setLine(moves);
    if (!available()) {
        m_ply = m_requested = 0;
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

TsumeLineReplay::Reply TsumeLineReplay::playReply(const QString& move, int milliseconds,
                                                  const std::optional<TsumeEvaluation>& known)
{
    if (!canBranch()) return Reply::Rejected;
    return playReplyAt(m_ply, move, milliseconds, known);
}

TsumeLineReplay::Reply TsumeLineReplay::playReplyAt(int ply, const QString& move, int milliseconds,
                                                    const std::optional<TsumeEvaluation>& known)
{
    if (loading() || !available() || !defenderCanReplyAt(ply)) return Reply::Rejected;
    shogi::Position position;
    if (!position.set_sfen(m_steps.at(ply).sfen.toStdString(), true)) return Reply::Rejected;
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
    if (ply < totalPlies() && m_moves.at(ply) == move) {
        display(ply + 1);
        return Reply::Shown;
    }
    // 元の手順と分かれた局面で元の手順の応手を指したら、元の手順に戻して1手進める
    if (m_variation && m_variation->firstPly == ply && ply < m_baseMoves.size() && m_baseMoves.at(ply) == move) {
        m_variation.reset();
        setLine(m_baseMoves);
        display(ply + 1);
        return Reply::Shown;
    }
    const ReplyCheck check{ply, move, QString::fromStdString(position.to_sfen())};
    if (known && known->status != TsumeEvaluation::Status::Unknown) {
        if (isValidMateEvaluation(check.sfen, *known)) {
            commitVariation(check, true, known->plies, known->pv);
            return Reply::Branched;
        }
        if (known->status == TsumeEvaluation::Status::NoMate) {
            commitVariation(check, false, 0, {});
            return Reply::Branched;
        }
        // 不正な known 結果（破損 PV 等）は採用せず通常探索へフォールバックする
    }
    startReplyCheck(check, milliseconds);
    return Reply::Checking;
}

void TsumeLineReplay::startReplyCheck(const ReplyCheck& reply, int milliseconds)
{
    m_async = AsyncCheckingReply{reply};
    // 盤は応手を指した局面を出す。確かめられなければ、応手を指す前の局面に戻す
    emit positionChanged(reply.sfen, reply.move);
    emit stateChanged();
    m_analyzer->evaluate(reply.sfen, milliseconds, true);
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
    if (const auto* fail = std::get_if<AsyncFailedReply>(&m_async)) {
        const ReplyCheck reply = fail->reply;
        m_async = AsyncIdle{};
        startReplyCheck(reply, milliseconds);
        return;
    }
    showSolution(m_requested, milliseconds);
}

void TsumeLineReplay::cancel()
{
    m_analyzer->cancel();
    if (std::holds_alternative<AsyncLoadingSolution>(m_async)) {
        m_async = AsyncFailedSolution{tr("正解手順の確認を中断しました。「再判定」でやり直せます。")};
        emit stateChanged();
    } else if (const auto* checking = std::get_if<AsyncCheckingReply>(&m_async)) {
        const ReplyCheck reply = checking->reply;
        m_async = AsyncFailedReply{reply, tr("応手の確認を中断しました。「再判定」でやり直せます。")};
        display(reply.ply);
    }
}

void TsumeLineReplay::evaluationFinished(const TsumeEvaluation& result)
{
    if (std::holds_alternative<AsyncLoadingSolution>(m_async)) {
        m_async = AsyncIdle{};
        solutionLoaded(result);
    } else if (const auto* checking = std::get_if<AsyncCheckingReply>(&m_async)) {
        const ReplyCheck reply = checking->reply;
        m_async = AsyncIdle{};
        replyChecked(reply, result);
    }
}

void TsumeLineReplay::solutionLoaded(const TsumeEvaluation& result)
{
    if (!isValidMateEvaluation(m_sfen, result)) {
        QString msg = result.status == TsumeEvaluation::Status::NoMate
            ? tr("この局面には詰み手順がありません。")
            : tr("正解手順を確認できませんでした。判定時間を増やして「再判定」してください。");
        if (!result.detail.isEmpty()) msg += QLatin1Char('\n') + result.detail;
        m_async = AsyncFailedSolution{msg};
        emit stateChanged();
        return;
    }
    m_solution = result.pv;
    m_baseMoves = m_solution;
    setLine(m_solution);
    display(m_requested);
}

void TsumeLineReplay::replyChecked(const ReplyCheck& reply, const TsumeEvaluation& result)
{
    const bool mate = isValidMateEvaluation(reply.sfen, result);
    if (!mate && result.status != TsumeEvaluation::Status::NoMate) {
        // 確かめられなかった応手では手順を変えず、応手を指す前の局面に戻す
        QString msg = tr("この応手の後の詰みを確認できませんでした。判定時間を増やして「再判定」してください。");
        if (!result.detail.isEmpty()) msg += QLatin1Char('\n') + result.detail;
        m_async = AsyncFailedReply{reply, msg};
        display(reply.ply);
        return;
    }
    commitVariation(reply, mate, mate ? result.plies : 0, mate ? result.pv : QStringList{});
}

void TsumeLineReplay::commitVariation(const ReplyCheck& reply, bool mate, int plies, const QStringList& pv)
{
    QStringList moves = m_moves.mid(0, reply.ply);
    moves.append(reply.move);
    if (mate) moves += pv;
    Variation variation;
    variation.firstPly = m_variation ? std::min(m_variation->firstPly, reply.ply) : reply.ply;
    variation.replyPly = reply.ply;
    variation.mate = mate;
    variation.plies = mate ? plies : 0;
    m_variation = variation;
    setLine(moves);
    // 表示した変化を元手順（Solution / Game）ごとに覚える（同じ手順を何度表示しても1つ）
    QList<ExaminedLine>& bucket = (m_base == Base::Solution) ? m_examinedSolution : m_examinedGame;
    const bool known = std::any_of(bucket.cbegin(), bucket.cend(), [this](const ExaminedLine& line) {
        return line.moves == m_moves;
    });
    if (!known) bucket.append({m_moves, variation});
    display(reply.ply + 1);
}
