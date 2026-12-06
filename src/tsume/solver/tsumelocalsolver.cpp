/// @file tsumelocalsolver.cpp
/// @brief 再利用可能な内蔵詰み探索による候補選別・PV 抽出・余詰検出の実装

#include "tsumelocalsolver.h"

#include "matequeryloop.h"
#include "tsumegeneratorlimits.h"
#include "tsumeimmunefilter.h"
#include "tsumepositionops.h"
#include "tsumeproofnumbersearch.h"
#include "tsumesearchlimits.h"
#include "tsumethreadbudget.h"

#include <algorithm>
#include <chrono>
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

TsumeProofNumberSearch& TsumeLocalSolver::proofSearch()
{
    if (!m_proofSearch) {
        TsumeProofNumberSearch::TableLimits limits;
        limits.verdictSlots = std::size_t{1} << 15; // 事前検査用の軽量テーブル
        m_proofSearch = std::make_unique<TsumeProofNumberSearch>(limits);
    }
    return *m_proofSearch;
}

TsumeProofNumberSearch& TsumeLocalSolver::certProofSearch()
{
    if (!m_certProofSearch) {
        m_certProofSearch = std::make_unique<TsumeProofNumberSearch>();
    }
    return *m_certProofSearch;
}

void TsumeLocalSolver::driveCertifier(MateQuerySource& source, int perQueryTimeoutMs,
                                      const std::atomic_bool& stop)
{
    TsumeProofNumberSearch& solver = certProofSearch();
    while (!source.isDone()) {
        if (stop.load(std::memory_order_relaxed)) {
            source.abort();
            return;
        }
        const std::optional<MateQuery> query = source.nextQuery();
        if (!query) {
            if (source.isDone()) break;
            continue;
        }
        const auto t0 = std::chrono::steady_clock::now();
        MateAnswer answer;
        shogi::Position pos;
        if (pos.set_sfen(query->sfen.toStdString(), true)) {
            const int maxPlies = query->maxPlies > 0 ? query->maxPlies : TsumeProofNumberSearch::kNoPlyLimit;
            const int timeoutMs = query->limitMs > 0
                ? (perQueryTimeoutMs > 0 ? std::min(perQueryTimeoutMs, query->limitMs) : query->limitMs)
                : perQueryTimeoutMs;
            const auto res = solver.solveLine(pos, pos.side_to_move(), maxPlies, timeoutMs, stop);
            switch (res.status) {
            case TsumeProofNumberSearch::Status::Mate:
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
            case TsumeProofNumberSearch::Status::NoMate:
                answer.kind = MateAnswer::Kind::NoMate;
                break;
            case TsumeProofNumberSearch::Status::TooLong:
                answer.kind = MateAnswer::Kind::TooLong;
                break;
            case TsumeProofNumberSearch::Status::Unknown:
            case TsumeProofNumberSearch::Status::Cancelled:
                answer.kind = MateAnswer::Kind::Unknown;
                break;
            }
        }
        if (stop.load(std::memory_order_relaxed)) {
            source.abort();
            return;
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        source.submit(answer, elapsed);
    }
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
        if (stop.load(std::memory_order_relaxed) || !move.is_valid()) return {};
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

TsumeLocalSolver::ScreenVerdict TsumeLocalSolver::screenOnce(
    const QString& sfen, int targetMoves, const ScreenLimits& limits, const std::atomic_bool& stop)
{
    // 外部エンジンでの検証と並行するため、候補選別は最大 2 本に制限する
    const TsumeThreadBudget budget(2);
    TsumeLocalSolver solver;
    return solver.screenForTarget(sfen, targetMoves, limits, stop, budget.threads());
}

TsumeLocalSolver::ScreenBatch TsumeLocalSolver::screenBatch(
    const std::function<QString()>& nextSfen, int targetMoves, int count, int maxGenerated,
    const ScreenLimits& limits, const CancelFlag& cancelFlag)
{
    ScreenBatch batch;
    if (!nextSfen) return batch;
    const std::atomic_bool localStop{false};
    const std::atomic_bool& stop = cancelFlag ? *cancelFlag : localStop;

    // バッチ全体で単一の TsumeLocalSolver（shogi::TsumeSearch と置換表）を再利用する
    const TsumeThreadBudget budget(2);
    TsumeLocalSolver solver;

    while (batch.candidates.size() < count && batch.generated < maxGenerated
           && !stop.load(std::memory_order_relaxed)) {
        const QString sfen = nextSfen();
        if (sfen.isEmpty()) continue;
        ++batch.generated;
        switch (solver.screenForTarget(sfen, targetMoves, limits, stop, budget.threads())) {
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

TsumeLocalSolver::ScreenVerdict TsumeLocalSolver::screenForTarget(
    const QString& sfen, int targetMoves, const ScreenLimits& limits,
    const std::atomic_bool& stop, int threads)
{
    using Verdict = ScreenVerdict;
    if (targetMoves < 1 || targetMoves > TsumeSearchLimits::kIterativeMaxPlies || targetMoves % 2 == 0) {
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

    // 目標手数（＋上乗せ）以内で詰む初手を数える。2つ見つかれば余詰として除外する
    int mating = 0;
    bool timedOut = false;
    const int depth = std::min(TsumeSearchLimits::kIterativeMaxPlies, targetMoves - 1 + limits.alternativeExtraPlies);
    for (const auto& move : position.generate_checking_moves()) {
        if (stop.load(std::memory_order_relaxed)) return Verdict::Unknown;
        shogi::Position child = position;
        child.do_move(move);
        const auto reply = m_search.solve(child, attacker, depth, limits.alternativeTimeLimitMs, stop, workerThreads);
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

    if (plies <= TsumeSearchLimits::kIterativeMaxPlies - 2) {
        const int depth = std::min(TsumeSearchLimits::kIterativeMaxPlies, plies + 1);
        for (const auto& move : prioritizeAlternativeChecks(pos, mainMove)) {
            if (stop.load(std::memory_order_relaxed)) return {};
            const QString usi = QString::fromStdString(pos.move_to_usi(move));
            shogi::Position child = pos;
            child.do_move(move);
            if (!child.has_legal_move()) return usi;
            const auto res = m_search.solve(child, attacker, depth, perMoveBudgetMs, stop, 1);
            if (res.status == shogi::TsumeStatus::Mate) return usi;
        }
        return {};
    }

    // 63手超：内蔵 df-pn（255手対応）で短時間予算内の明白な初手余詰を事前検出する
    const auto checks = prioritizeAlternativeChecks(pos, mainMove);
    for (const auto& move : checks) {
        shogi::Position child = pos;
        child.do_move(move);
        if (!child.has_legal_move()) return QString::fromStdString(pos.move_to_usi(move));
    }
    const int depth = std::min(TsumeProof::kMaxDepth, plies + 1);
    const int moveMs = std::max(2, perMoveBudgetMs);
    const int totalBudgetMs = std::clamp(moveMs * 8, 8, 60);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(totalBudgetMs);
    TsumeProofNumberSearch& dfpn = proofSearch();
    TsumeProofNumberSearch::SearchOptions opts = dfpn.searchOptions();
    opts.keepConclusionsAcrossSolves = true;
    dfpn.setSearchOptions(opts);
    dfpn.resetConclusions();
    for (const auto& move : checks) {
        if (stop.load(std::memory_order_relaxed) || std::chrono::steady_clock::now() >= deadline) break;
        shogi::Position child = pos;
        child.do_move(move);
        const auto res = dfpn.solve(child, attacker, depth, moveMs, stop);
        if (res.status == TsumeProofNumberSearch::Status::Mate) {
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
            return {conf.ply, conf.mainMove, conf.cookMove};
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
    if (n > TsumeSearchLimits::kIterativeMaxPlies - 2) {
        TsumeProofNumberSearch& dfpn = proofSearch();
        TsumeProofNumberSearch::SearchOptions opts = dfpn.searchOptions();
        opts.keepConclusionsAcrossSolves = true;
        dfpn.setSearchOptions(opts);
        dfpn.resetConclusions();
        const auto check = TsumePositionOps::validateMateLine(pos, pv);
        if (check.valid) {
            dfpn.seedMainLineProofs(pos, attacker, check.moves);
        }
    }

    for (int i = 0; i < n - 1; ++i) {
        if (stop.load(std::memory_order_relaxed)) return {};
        if (i % 2 == 0) {
            const int remaining = n - i;
            const QString& mainMove = pv.at(i);
            const auto checks = prioritizeAlternativeChecks(pos, mainMove);
            if (remaining <= TsumeSearchLimits::kIterativeMaxPlies - 2) {
                const int depth = std::min(TsumeSearchLimits::kIterativeMaxPlies, remaining);
                for (const auto& move : checks) {
                    if (stop.load(std::memory_order_relaxed)) return {};
                    const QString usi = QString::fromStdString(pos.move_to_usi(move));
                    shogi::Position child = pos;
                    child.do_move(move);
                    if (!child.has_legal_move()) return {i, mainMove, usi};
                    const auto res = m_search.solve(child, attacker, depth, perMoveBudgetMs, stop, 1);
                    if (res.status == shogi::TsumeStatus::Mate) return {i, mainMove, usi};
                }
            } else {
                const int depth = std::min(TsumeProof::kMaxDepth, remaining);
                for (const auto& move : checks) {
                    if (stop.load(std::memory_order_relaxed)) return {};
                    const QString usi = QString::fromStdString(pos.move_to_usi(move));
                    shogi::Position child = pos;
                    child.do_move(move);
                    if (!child.has_legal_move()) return {i, mainMove, usi};
                    if (std::chrono::steady_clock::now() >= dfpnDeadline) continue;
                    const auto res = proofSearch().solve(child, attacker, depth, dfpnMoveMs, stop);
                    if (res.status == TsumeProofNumberSearch::Status::Mate) return {i, mainMove, usi};
                }
            }
        }
        if (!pos.apply_usi_move(pv.at(i).toStdString())) break;
    }
    return {};
}

TsumeLocalSolver::RetrogradeOutcome TsumeLocalSolver::screenForRetrograde(
    const QString& sfen, int targetMoves, int minDesiredPlies, int maxPliesReached,
    bool fromRepair, int stepTimeoutMs, std::mt19937_64& rng,
    const std::atomic_bool& stop, MateAnswer* solvedOut)
{
    using Outcome = RetrogradeOutcome;
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return Outcome::Reject;
    if (pos.side_to_move() != shogi::Color::Black || pos.is_in_check(shogi::Color::White)) {
        return Outcome::Reject;
    }

    const bool hasHighFrontier = (maxPliesReached >= std::max(3, targetMoves - 2));
    const bool dropShallow = (minDesiredPlies >= 9 && minDesiredPlies >= targetMoves - 2);

    if (targetMoves <= 19) {
        const int baseBudget = (targetMoves <= 9) ? 5 : (targetMoves <= 15 ? 5 : (targetMoves <= 17 ? 9 : 15));
        const int budgetMs = std::clamp(baseBudget, 2, std::max(2, stepTimeoutMs));
        const auto res = m_search.solve(pos, shogi::Color::Black, targetMoves, budgetMs, stop, 1);

        if (res.status == shogi::TsumeStatus::NoMate || res.status == shogi::TsumeStatus::Cancelled) {
            return Outcome::Reject;
        }
        if (res.status == shogi::TsumeStatus::Limit) {
            if (hasHighFrontier && targetMoves <= 17) return Outcome::Reject;
            const int deferPct = (dropShallow ? 4 : 15);
            std::uniform_int_distribution<int> pct(0, 99);
            return pct(rng) < deferPct ? Outcome::DeferToEngine : Outcome::Reject;
        }
        if (res.status == shogi::TsumeStatus::Mate) {
            if (dropShallow && res.plies < targetMoves - 2) return Outcome::Reject;
            const QStringList pv = extractPv(pos, shogi::Color::Black, res.plies, res.move,
                                             std::max(10, budgetMs), stop, 1);
            if (pv.size() == res.plies) {
                if (solvedOut) *solvedOut = MateAnswer{MateAnswer::Kind::Mate, pv};
                return Outcome::Solved;
            }
            return Outcome::Reject;
        }
        // Timeout
        if (hasHighFrontier && targetMoves <= 17) return Outcome::Reject;
        if (!hasHighFrontier && fromRepair) return Outcome::DeferToEngine;
        const int deferPct = (targetMoves <= 17) ? 10 : 20;
        std::uniform_int_distribution<int> pct(0, 99);
        return pct(rng) < deferPct ? Outcome::DeferToEngine : Outcome::Reject;
    }

    // 21手以上：15手以下の早詰と確定不詰を 4ms で弾き、真の深手数候補だけを外部エンジンへ送る
    const int earlyDepth = std::min(15, std::max(3, targetMoves - 4));
    const int budgetMs = std::clamp(4, 1, std::max(1, stepTimeoutMs));
    const auto res = m_search.solve(pos, shogi::Color::Black, earlyDepth, budgetMs, stop, 1);
    if (res.status == shogi::TsumeStatus::NoMate || res.status == shogi::TsumeStatus::Cancelled) {
        return Outcome::Reject;
    }
    if (res.status == shogi::TsumeStatus::Mate) {
        if (dropShallow && res.plies < targetMoves - 2) return Outcome::Reject;
        const QStringList pv = extractPv(pos, shogi::Color::Black, res.plies, res.move, 10, stop, 1);
        if (pv.size() == res.plies) {
            if (solvedOut) *solvedOut = MateAnswer{MateAnswer::Kind::Mate, pv};
            return Outcome::Solved;
        }
        return Outcome::Reject;
    }
    if (res.status == shogi::TsumeStatus::Timeout) {
        std::uniform_int_distribution<int> pct(0, 99);
        return pct(rng) < 35 ? Outcome::DeferToEngine : Outcome::Reject;
    }
    return Outcome::DeferToEngine;
}
