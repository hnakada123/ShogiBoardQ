/// @file tsumelocalsolver.cpp
/// @brief 再利用可能な内蔵詰み探索による候補選別・PV 抽出・余詰検出の実装

#include "tsumelocalsolver.h"

#include "matebackend.h"
#include "matequeryloop.h"
#include "tsumegeneratorlimits.h"
#include "tsumeimmunefilter.h"
#include "tsumepositionops.h"
#include "tsumethreadbudget.h"

#include <tsume_dfpn.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace {

/// 主手順 mainMove と成/不成だけが異なる別王手（ゼロモード最有力余詰）を先頭に寄せる
std::vector<shogi::Move> prioritizeAlternativeChecks(const shogi::Position& pos, const QString& mainMove)
{
    std::vector<shogi::Move> promoPair;
    std::vector<shogi::Move> others;
    const QString mainBase = mainMove.endsWith(QLatin1Char('+')) ? mainMove.chopped(1) : mainMove;
    for (const shogi::Move& move : pos.generate_checking_moves()) {
        const QString usi = QString::fromStdString(pos.move_to_usi(move));
        if (usi == mainMove) continue;
        const QString base = usi.endsWith(QLatin1Char('+')) ? usi.chopped(1) : usi;
        if (base == mainBase && !mainBase.contains(QLatin1Char('*'))) {
            promoPair.push_back(move);
        } else {
            others.push_back(move);
        }
    }
    promoPair.insert(promoPair.end(), others.begin(), others.end());
    return promoPair;
}

} // namespace

TsumeLocalSolver::TsumeLocalSolver() = default;
TsumeLocalSolver::~TsumeLocalSolver() = default;

shogi::TsumeDfpnSearch& TsumeLocalSolver::proofSearch()
{
    if (!m_proofSearch) {
        shogi::TsumeDfpnSearch::TableLimits limits;
        limits.verdict_slots = std::size_t{1} << 15; // 事前検査用の軽量テーブル
        m_proofSearch = std::make_unique<shogi::TsumeDfpnSearch>(limits);
    }
    return *m_proofSearch;
}

shogi::TsumeDfpnSearch& TsumeLocalSolver::certProofSearch()
{
    if (!m_certProofSearch) {
        m_certProofSearch = std::make_unique<shogi::TsumeDfpnSearch>();
        shogi::TsumeDfpnSearch::SearchOptions opts = m_certProofSearch->search_options();
        opts.keep_conclusions_across_solves = true;
        m_certProofSearch->set_search_options(opts);
    }
    return *m_certProofSearch;
}

TsumeLocalSolver::MaterialSignature TsumeLocalSolver::materialSignatureOf(const shogi::Position& pos) noexcept
{
    MaterialSignature sig;
    sig.attacker = pos.side_to_move();
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        const int encoded = pos.piece_at(sq);
        if (shogi::is_empty(encoded)) continue;
        const shogi::PieceType base = shogi::unpromote(shogi::piece_type(encoded));
        const int kind = static_cast<int>(base) - 1;
        if (kind >= 0 && kind < 7) ++sig.counts[static_cast<std::size_t>(kind)];
    }
    for (int kind = 0; kind < 7; ++kind) {
        const auto pt = static_cast<shogi::PieceType>(kind + 1);
        sig.counts[static_cast<std::size_t>(kind)] +=
            pos.hand_count(shogi::Color::Black, pt) + pos.hand_count(shogi::Color::White, pt);
    }
    sig.valid = true;
    return sig;
}

MateAnswer TsumeLocalSolver::queryMate(const QString& sfen, int maxPlies, int timeLimitMs,
                                       const std::atomic_bool& stop)
{
    MateAnswer answer;
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return answer;

    shogi::TsumeDfpnSearch& dfpn = certProofSearch();
    const MaterialSignature sig = materialSignatureOf(pos);
    // 盤＋両者の持駒の7駒種総数が一致する同一問題群の連続問い合わせでは Proof/Refutation を再利用し、
    // 駒構成や攻方が変わったときのみ結論表をリセットする（証明駒・反証駒の支配関係の健全性を維持）
    if (m_certMaterialSig.valid && m_certMaterialSig != sig) {
        dfpn.reset_conclusions();
    }
    m_certMaterialSig = sig;

    const int limitPlies = maxPlies > 0 ? maxPlies : shogi::TsumeDfpnSearch::kNoPlyLimit;
    const int limitMs = std::max(0, timeLimitMs);
    const auto res = dfpn.solve_line(pos, pos.side_to_move(), limitPlies, limitMs, stop);
    switch (res.status) {
    case shogi::TsumeDfpnSearch::Status::Mate:
        if (res.exact && static_cast<int>(res.line.size()) == res.plies) {
            shogi::Position cur = pos;
            QStringList pv;
            pv.reserve(static_cast<qsizetype>(res.line.size()));
            bool ok = true;
            for (const shogi::Move& mv : res.line) {
                pv.append(QString::fromStdString(cur.move_to_usi(mv)));
                if (!cur.do_move(mv)) {
                    ok = false;
                    break;
                }
            }
            if (ok) answer = MateAnswer{MateAnswer::Kind::Mate, std::move(pv)};
        }
        break;
    case shogi::TsumeDfpnSearch::Status::NoMate:
        answer.kind = MateAnswer::Kind::NoMate;
        break;
    case shogi::TsumeDfpnSearch::Status::TooLong:
        answer.kind = MateAnswer::Kind::TooLong;
        break;
    case shogi::TsumeDfpnSearch::Status::Unknown:
    case shogi::TsumeDfpnSearch::Status::Cancelled:
        answer.kind = MateAnswer::Kind::Unknown;
        break;
    }
    return answer;
}

void TsumeLocalSolver::driveCertifier(MateQuerySource& source, int perQueryTimeoutMs,
                                      const std::atomic_bool& stop)
{
    LocalDfpnBackend backend(*this, perQueryTimeoutMs);
    SyncMateQueryDriver driver(backend);
    driver.drive(source, stop);
}

QStringList TsumeLocalSolver::extractPv(const shogi::Position& start, shogi::Color attacker, int plies,
                                        shogi::Move firstMove, int stepBudgetMs,
                                        const std::atomic_bool& stop, int threads)
{
    if (plies <= 0 || !firstMove.is_valid()) return {};
    QStringList pv;
    pv.reserve(plies);
    shogi::Position cur = start;
    shogi::Move move = firstMove;
    for (int rem = plies; rem > 0; --rem) {
        if (stop.load(std::memory_order_relaxed) || !move.is_valid() || !cur.is_legal_move(move)) return {};
        pv.append(QString::fromStdString(cur.move_to_usi(move)));
        if (!cur.do_move(move)) return {};
        if (rem > 1) {
            const auto next = m_search.solve(cur, attacker, rem - 1, std::max(1, stepBudgetMs), stop, threads);
            if (next.status != shogi::TsumeStatus::Mate || !next.move.is_valid()) return {};
            move = next.move;
        }
    }
    return pv.size() == plies ? pv : QStringList{};
}

TsumeLocalSolver::ScreenBatch TsumeLocalSolver::screenBatch(
    const std::function<QString()>& nextSfen, int targetMoves, int count, int maxGenerated,
    const ScreenLimits& limits, const CancelFlag& cancelFlag)
{
    ScreenBatch batch;
    if (!nextSfen || count <= 0 || maxGenerated <= 0) return batch;
    const std::atomic_bool localStop{false};
    const std::atomic_bool& stop = cancelFlag ? *cancelFlag : localStop;
    if (stop.load(std::memory_order_relaxed)) return batch;

    // 候補間並列で各ワーカーが独立した TsumeLocalSolver（置換表）を再利用する
    const TsumeThreadBudget budget(4);
    const int workerCount = std::min(budget.threads(), std::max(1, maxGenerated));
    if (workerCount <= 1 || maxGenerated <= 4) {
        TsumeLocalSolver solver;
        while (batch.candidates.size() < count && batch.generated < maxGenerated
               && !stop.load(std::memory_order_relaxed)) {
            const QString sfen = nextSfen();
            if (sfen.isEmpty()) continue;
            ++batch.generated;
            switch (solver.screenForTarget(sfen, targetMoves, limits, stop, 1)) {
            case ScreenVerdict::Unknown:
                ++batch.unknown;
                batch.candidates.append(sfen);
                break;
            case ScreenVerdict::Candidate:
                batch.candidates.append(sfen);
                break;
            case ScreenVerdict::MultipleFirstMoves:
                ++batch.multipleFirstMoves;
                break;
            case ScreenVerdict::NotMateInTarget:
                break;
            }
        }
        return batch;
    }

    std::mutex mu;
    std::atomic_bool done{false};
    auto workerFn = [&]() {
        TsumeLocalSolver solver;
        while (!done.load(std::memory_order_relaxed) && !stop.load(std::memory_order_relaxed)) {
            QString sfen;
            {
                std::lock_guard<std::mutex> lock(mu);
                if (done.load(std::memory_order_relaxed) || stop.load(std::memory_order_relaxed)
                    || batch.candidates.size() >= count || batch.generated >= maxGenerated) {
                    done.store(true, std::memory_order_relaxed);
                    break;
                }
                sfen = nextSfen();
                if (sfen.isEmpty()) continue;
                ++batch.generated;
            }
            const ScreenVerdict verdict = solver.screenForTarget(sfen, targetMoves, limits, stop, 1);
            std::lock_guard<std::mutex> lock(mu);
            switch (verdict) {
            case ScreenVerdict::Unknown:
                if (batch.candidates.size() < count) {
                    ++batch.unknown;
                    batch.candidates.append(sfen);
                }
                break;
            case ScreenVerdict::Candidate:
                if (batch.candidates.size() < count) {
                    batch.candidates.append(sfen);
                }
                break;
            case ScreenVerdict::MultipleFirstMoves:
                ++batch.multipleFirstMoves;
                break;
            case ScreenVerdict::NotMateInTarget:
                break;
            }
            if (batch.candidates.size() >= count) {
                done.store(true, std::memory_order_relaxed);
            }
        }
    };

    std::vector<std::thread> workers;
    workers.reserve(static_cast<std::size_t>(workerCount - 1));
    for (int i = 1; i < workerCount; ++i) {
        workers.emplace_back(workerFn);
    }
    workerFn();
    for (std::thread& t : workers) t.join();
    return batch;
}

TsumeLocalSolver::ScreenVerdict TsumeLocalSolver::screenForTarget(
    const QString& sfen, int targetMoves, const ScreenLimits& limits,
    const std::atomic_bool& stop, int threads)
{
    using Verdict = ScreenVerdict;
    if (targetMoves < 1 || targetMoves > shogi::TsumeSearch::kMaxPlies || targetMoves % 2 == 0) {
        return Verdict::Unknown;
    }

    shogi::Position position;
    if (!position.set_sfen(sfen.toStdString(), true)) return Verdict::Unknown;
    const shogi::Color attacker = position.side_to_move();
    const int workerThreads = std::max(1, threads);

    const auto result = m_search.solve(position, attacker, targetMoves, limits.timeLimitMs, stop, workerThreads);
    switch (result.status) {
    case shogi::TsumeStatus::Mate:
        // 目標より短く詰む局面はエンジンも短い PV を返すので候補にしない
        if (result.plies != targetMoves) return Verdict::NotMateInTarget;
        break;
    case shogi::TsumeStatus::NoMate:
    case shogi::TsumeStatus::Limit:
        // Limit は目標手数以内の詰みがないことを表す（探索は深さ内で網羅的）
        return Verdict::NotMateInTarget;
    case shogi::TsumeStatus::Timeout:
    case shogi::TsumeStatus::Cancelled:
        return Verdict::Unknown;
    }

    // 発見済みの初手 result.move を除外した1回の探索で別初手余詰を調べる（TT世代を共有し短手余詰を即検出）
    std::vector<shogi::Move> checks;
    position.generate_checking_moves(checks);
    if (checks.size() <= 1) return Verdict::Candidate;

    if (result.move.is_valid()) {
        const std::vector<shogi::Move> excluded{result.move};
        shogi::TsumeRunOptions altOpts;
        altOpts.excluded_root_moves = &excluded;
        const int altMaxPlies = std::min(shogi::TsumeSearch::kMaxPlies, targetMoves + limits.alternativeExtraPlies);
        const int altCount = static_cast<int>(checks.size()) - 1;
        const int altTimeMs = limits.alternativeTimeLimitMs <= 0
            ? 0
            : static_cast<int>(std::min<std::int64_t>(
                  static_cast<std::int64_t>(limits.alternativeTimeLimitMs) * static_cast<std::int64_t>(altCount),
                  60000));
        const auto alt = m_search.solve(position, attacker, altMaxPlies, altTimeMs, stop, workerThreads,
                                        nullptr, altOpts);
        switch (alt.status) {
        case shogi::TsumeStatus::Mate:
            return Verdict::MultipleFirstMoves;
        case shogi::TsumeStatus::NoMate:
        case shogi::TsumeStatus::Limit:
            return Verdict::Candidate;
        case shogi::TsumeStatus::Timeout:
        case shogi::TsumeStatus::Cancelled:
            return Verdict::Unknown;
        }
    }

    int mating = 0;
    bool timedOut = false;
    const int depth = std::min(shogi::TsumeSearch::kMaxPlies, targetMoves - 1 + limits.alternativeExtraPlies);
    for (const auto& move : checks) {
        if (stop.load(std::memory_order_relaxed)) return Verdict::Unknown;
        shogi::MoveUndo undo;
        position.make_move(move, undo);
        const auto reply = m_search.solve(position, attacker, depth, limits.alternativeTimeLimitMs, stop, workerThreads);
        position.unmake_move(move, undo);
        if (reply.status == shogi::TsumeStatus::Cancelled) return Verdict::Unknown;
        if (reply.status == shogi::TsumeStatus::Mate && ++mating >= 2) return Verdict::MultipleFirstMoves;
        if (reply.status == shogi::TsumeStatus::Timeout) timedOut = true;
    }
    return timedOut ? Verdict::Unknown : Verdict::Candidate;
}

QString TsumeLocalSolver::quickCookCheck(const QString& sfen, const QString& mainMove, int plies,
                                         int perMoveBudgetMs, const std::atomic_bool& stop)
{
    if (plies < 1 || plies > TsumeGeneratorLimits::kMaxTargetMoves) return {};
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {};
    const shogi::Color attacker = pos.side_to_move();

    if (plies <= shogi::TsumeSearch::kMaxPlies - 2) {
        const int depth = std::min(shogi::TsumeSearch::kMaxPlies, plies + 1);
        for (const auto& move : prioritizeAlternativeChecks(pos, mainMove)) {
            if (stop.load(std::memory_order_relaxed)) return {};
            const QString usi = QString::fromStdString(pos.move_to_usi(move));
            shogi::MoveUndo undo;
            pos.make_move(move, undo);
            const bool immediateMate = !pos.has_legal_move();
            const auto res = immediateMate
                ? shogi::TsumeResult{shogi::TsumeStatus::Mate, {}, 0, 0}
                : m_search.solve(pos, attacker, depth, perMoveBudgetMs, stop, 1);
            pos.unmake_move(move, undo);
            if (res.status == shogi::TsumeStatus::Mate) return usi;
        }
        return {};
    }

    // 63手超：Shidare の df-pn（4096手対応）で短時間予算内の明白な初手余詰を事前検出する
    const auto checks = prioritizeAlternativeChecks(pos, mainMove);
    for (const auto& move : checks) {
        shogi::MoveUndo undo;
        pos.make_move(move, undo);
        const bool immediateMate = !pos.has_legal_move();
        pos.unmake_move(move, undo);
        if (immediateMate) return QString::fromStdString(pos.move_to_usi(move));
    }
    const int depth = std::min(shogi::TsumeDfpnSearch::kMaxPlies, plies + 1);
    const int moveMs = std::max(2, perMoveBudgetMs);
    const int totalBudgetMs = std::clamp(moveMs * 8, 8, 60);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(totalBudgetMs);
    shogi::TsumeDfpnSearch& dfpn = proofSearch();
    shogi::TsumeDfpnSearch::SearchOptions opts = dfpn.search_options();
    opts.keep_conclusions_across_solves = true;
    dfpn.set_search_options(opts);
    dfpn.reset_conclusions();
    for (const auto& move : checks) {
        if (stop.load(std::memory_order_relaxed) || std::chrono::steady_clock::now() >= deadline) break;
        shogi::MoveUndo undo;
        pos.make_move(move, undo);
        const auto res = dfpn.solve(pos, attacker, depth, moveMs, stop);
        pos.unmake_move(move, undo);
        if (res.status == shogi::TsumeDfpnSearch::Status::Mate) {
            return QString::fromStdString(pos.move_to_usi(move));
        }
    }
    return {};
}

TsumeLocalSolver::MainLineCook TsumeLocalSolver::quickMainLineCookCheck(
    const QString& sfen, const QStringList& pv, int perMoveBudgetMs, const std::atomic_bool& stop)
{
    const int n = static_cast<int>(pv.size());
    if (n < 3 || n > TsumeGeneratorLimits::kMaxTargetMoves || n % 2 == 0) return {};

    // 自然免疫（約0.5ms・数学的100%健全）：長手数（15手以上）の 1-ply非限定/成不成・2-ply手順前後/遠回り合流を探索前に即検出
    if (n >= 15) {
        const TsumeImmuneFilter::ConfluenceCook conf = TsumeImmuneFilter::detectSoundConfluence(sfen, pv, true, true);
        if (conf.ply >= 0 && !conf.cookMove.isEmpty()) {
            return conf;
        }
    }

    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {};
    const shogi::Color attacker = pos.side_to_move();

    // 63手超の序盤〜中盤フェーズで使う内蔵 df-pn は、同一問題内の全別王手で Proof/Refutation を継承し、
    // さらに主手順上の全局面を証明表へ事前注入して合流余詰・重複不詰探索を大幅に削減する
    const int dfpnMoveMs = std::max(2, perMoveBudgetMs);
    const int dfpnTotalMs = std::clamp(dfpnMoveMs * 16, 20, 120);
    const auto dfpnDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(dfpnTotalMs);
    if (n > shogi::TsumeSearch::kMaxPlies - 2) {
        shogi::TsumeDfpnSearch& dfpn = proofSearch();
        shogi::TsumeDfpnSearch::SearchOptions opts = dfpn.search_options();
        opts.keep_conclusions_across_solves = true;
        dfpn.set_search_options(opts);
        dfpn.reset_conclusions();
        const auto check = TsumePositionOps::validateMateLine(pos, pv);
        if (check.valid) {
            dfpn.seed_main_line_proofs(pos, attacker, check.moves);
        }
    }

    for (int i = 0; i < n - 1; ++i) {
        if (stop.load(std::memory_order_relaxed)) return {};
        if (i % 2 == 0) {
            const int remaining = n - i;
            const QString& mainMove = pv.at(i);
            const auto checks = prioritizeAlternativeChecks(pos, mainMove);
            if (remaining <= shogi::TsumeSearch::kMaxPlies - 2) {
                const int depth = std::min(shogi::TsumeSearch::kMaxPlies, remaining);
                for (const auto& move : checks) {
                    if (stop.load(std::memory_order_relaxed)) return {};
                    const QString usi = QString::fromStdString(pos.move_to_usi(move));
                    shogi::MoveUndo undo;
                    pos.make_move(move, undo);
                    const bool immediateMate = !pos.has_legal_move();
                    const auto res = immediateMate
                        ? shogi::TsumeResult{shogi::TsumeStatus::Mate, {}, 0, 0}
                        : m_search.solve(pos, attacker, depth, perMoveBudgetMs, stop, 1);
                    pos.unmake_move(move, undo);
                    if (res.status == shogi::TsumeStatus::Mate) return MainLineCook::atPly(i, mainMove, usi);
                }
            } else {
                const int depth = std::min(shogi::TsumeDfpnSearch::kMaxPlies, remaining);
                for (const auto& move : checks) {
                    if (stop.load(std::memory_order_relaxed)) return {};
                    const QString usi = QString::fromStdString(pos.move_to_usi(move));
                    shogi::MoveUndo undo;
                    pos.make_move(move, undo);
                    const bool immediateMate = !pos.has_legal_move();
                    if (immediateMate) {
                        pos.unmake_move(move, undo);
                        return MainLineCook::atPly(i, mainMove, usi);
                    }
                    if (std::chrono::steady_clock::now() >= dfpnDeadline) {
                        pos.unmake_move(move, undo);
                        continue;
                    }
                    const auto res = proofSearch().solve(pos, attacker, depth, dfpnMoveMs, stop);
                    pos.unmake_move(move, undo);
                    if (res.status == shogi::TsumeDfpnSearch::Status::Mate) return MainLineCook::atPly(i, mainMove, usi);
                }
            }
        }
        if (!TsumePositionOps::tryApplyUsiMove(pos, pv.at(i))) break;
    }
    return {};
}

shogi::TsumeResult TsumeLocalSolver::solveBounded(const shogi::Position& pos, shogi::Color attacker,
                                                  int maxPlies, int timeLimitMs,
                                                  const std::atomic_bool& stop, int threads)
{
    return m_search.solve(pos, attacker, maxPlies, timeLimitMs, stop, threads);
}
