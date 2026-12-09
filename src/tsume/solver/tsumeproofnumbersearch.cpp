/// @file tsumeproofnumbersearch.cpp
/// @brief 証明数探索（df-pn）コア・最短手順確定リゾルバの実装

#include "tsumeproofnumbersearch.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>

namespace {

using Clock = std::chrono::steady_clock;
using Child = TsumeProofNumberSearch::ChildSlot;
using Result = TsumeProofNumberSearch::Result;
using SearchOptions = TsumeProofNumberSearch::SearchOptions;
using Status = TsumeProofNumberSearch::Status;
using Workspace = TsumeProofNumberSearch::Workspace;

using TsumeProof::Dependencies;
using TsumeProof::Disproof;
using TsumeProof::Hand;
using TsumeProof::Numbers;
using TsumeProof::Proof;
using TsumeProof::ProofTable;
using TsumeProof::Refutation;
using TsumeProof::Site;
using TsumeProof::StopGroup;
using TsumeProof::Verdict;
using TsumeProof::saturated;

namespace Dom = TsumeProof::HandDominanceCalculator;

/// 玉方の合駒の反証数初期値の重み（攻め方に渡して困らない安い駒から調べる）
constexpr std::uint32_t kDropWeight = 4;
/// 攻め方の最後の王手がこの数以上ある局面は、余裕（dn しきい値）が無くてもその場で全部確かめる
constexpr std::size_t kEagerLastChecks = 8;
/// 手数を限らない探索へ配分する予算比と下限
constexpr int kUnlimitedShare = 4;
constexpr int kUnlimitedMinMs = 100;

std::uint64_t tieHash(std::uint64_t key, std::uint64_t seed)
{
    std::uint64_t x = key ^ seed;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    return x;
}

/// 子ノード選択の有効コスト評価戦略（通常 df-pn と空間ピグー混雑課金を単一関数に統一）
std::uint64_t childSelectionCost(const Child& child, bool attack, Numbers limit,
                                 const SearchOptions& options, bool usePigou)
{
    const std::uint32_t value = attack ? child.numbers.pn : child.numbers.dn;
    if (!usePigou) return value;
    const std::uint32_t limitVal = attack ? limit.pn : limit.dn;
    if (value >= limitVal) {
        // 閾値到達済みの子は選ばない（停止性保証）
        return std::uint64_t{TsumeProof::kInfinite} * 8ULL + value;
    }
    if (value > 0 && value < TsumeProof::kInfinite) {
        if (const std::uint32_t active = options.parallel.congestion->load(child.key); active > 0) {
            return std::uint64_t{value} * (1ULL + std::uint64_t{active} * options.parallel.pigouMult)
                + std::uint64_t{active} * options.parallel.pigouAdd;
        }
    }
    return value;
}

struct Visit {
    Numbers numbers;
    int length = 0;
    Hand proofHand;
    Hand disproofHand;
    Disproof disproof;
};

struct Tally {
    Numbers numbers;
    std::size_t best = 0;
    Numbers bestNumbers;
    std::uint32_t second = 0;
    int length = 0;
    std::size_t shortest = 0;
    std::size_t longest = 0;
    std::size_t refuter = 0;
    Hand disproofHand;
    Disproof disproof;
};

enum class Settled {
    Exact,
    Unverified,
    Cancelled,
};

/**
 * @brief 1 回の探索呼び出しに閉じた df-pn 実行コンテキスト（永続 ProofTable とスクラッチを借用）
 */
class DfpnCore
{
public:
    DfpnCore(ProofTable& table, Workspace& workspace, const SearchOptions& options,
             const shogi::Position& rootPos, shogi::Color attacker, const StopGroup& stops)
        : m_table(table)
        , m_ws(workspace)
        , m_options(options)
        , m_pos(rootPos)
        , m_attacker(attacker)
        , m_stops(stops)
    {
        m_table.beginSearch(m_options.keepConclusionsAcrossSolves);
        m_ws.moves.resize(static_cast<std::size_t>(TsumeProof::kMaxDepth) + 1);
        m_ws.children.resize(static_cast<std::size_t>(TsumeProof::kMaxDepth) + 1);
        m_ws.syncState.reset();
    }

    Result runAt(const shogi::Position& startPos, int maxPlies, Clock::time_point deadline, bool fromSettle)
    {
        const bool prevBounded = m_prevRunMaxPlies >= 0 && m_prevRunMaxPlies < TsumeProof::kUnlimited;
        const bool nowBounded = maxPlies >= 0 && maxPlies < TsumeProof::kUnlimited;
        const bool keepPrev = m_options.useSettlePrevPnPrior && fromSettle && prevBounded && nowBounded;

        m_pos = startPos;
        m_maxPlies = maxPlies;
        m_deadline = deadline;
        m_usePrevEst = keepPrev;
        m_table.beginRun(keepPrev);
        m_aborted = false;
        m_cancelled = false;
        m_rootBoundTightened = false;
        m_rootReply = shogi::Move{};
        if (m_options.parallel.lemmaHub) {
            m_ws.syncState.syncInto(*m_options.parallel.lemmaHub, m_options.parallel.workerId, m_table);
        }

        Result result;
        checkLimits();
        const Visit root = m_aborted
            ? Visit{}
            : visit({TsumeProof::kInfinite, TsumeProof::kInfinite}, 0, Dom::siteOf(m_pos, m_attacker), shogi::Move{});
        m_prevRunMaxPlies = maxPlies;
        if (m_cancelled) {
            result.status = Status::Cancelled;
        } else if (m_aborted) {
            result.status = Status::Unknown;
        } else if (root.numbers.dn == 0 && root.disproof.dependencies.none()) {
            result.status = root.disproof.limited ? Status::TooLong : Status::NoMate;
            result.move = m_rootReply;
            if (!result.move.is_valid() && m_pos.side_to_move() != m_attacker) {
                std::vector<shogi::Move> replies;
                m_pos.generate_legal_moves(replies);
                if (!replies.empty()) result.move = replies.front();
            }
        } else if (root.numbers.pn == 0 && root.length < TsumeProof::kAssumedLength) {
            result.status = Status::Mate;
            result.plies = root.length;
            result.move = m_rootReply;
        }
        return result;
    }

    int provenLength(const shogi::Position& position) const
    {
        const Proof* proof = m_table.findProof(Dom::siteOf(position, m_attacker), TsumeProof::kUnlimited);
        return proof ? proof->length : TsumeProof::kNoLength;
    }

    void publishBestPlies(int plies)
    {
        if (!m_options.parallel.sharedBestPlies) return;
        int prev = m_options.parallel.sharedBestPlies->load(std::memory_order_relaxed);
        while (plies < prev
               && !m_options.parallel.sharedBestPlies->compare_exchange_weak(prev, plies, std::memory_order_release)) {
        }
    }

    const SearchOptions& options() const { return m_options; }
    shogi::Color attacker() const { return m_attacker; }
    bool aborted() const { return m_aborted; }
    bool rootBoundTightened() const { return m_rootBoundTightened; }
    std::uint64_t nodes() const { return m_nodes; }
    std::uint64_t discardedVerdicts() const { return m_table.discardedVerdicts(); }

private:
    int remainingAt(int depth) const { return m_maxPlies - depth; }
    int estimateDepth(int depth) const { return m_maxPlies == TsumeProof::kUnlimited ? 0 : depth; }

    void checkLimits()
    {
        if (m_stops.isStopped()) {
            m_aborted = true;
            m_cancelled = true;
        } else if (Clock::now() >= m_deadline) {
            m_aborted = true;
        } else if (m_options.parallel.sharedBestPlies && m_maxPlies == TsumeProof::kUnlimited) {
            const int best = m_options.parallel.sharedBestPlies->load(std::memory_order_relaxed);
            if (best > 0 && best < TsumeProof::kUnlimited) {
                m_aborted = true;
                m_rootBoundTightened = true;
            }
        }
    }

    std::uint32_t attackInitialPn(const shogi::Move& move, int kingRow, int kingCol,
                                  const shogi::Move& prevMove, bool prevWasNonKing) const
    {
        if (m_options.attackPnVariant == TsumeProofNumberSearch::AttackPnVariant::Uniform) return 1;
        const int cheb = std::max(std::abs(shogi::square_row(move.to) - kingRow),
                                  std::abs(shogi::square_col(move.to) - kingCol));
        int score = 0;
        if (cheb <= 1) score -= (m_options.attackPnVariant == TsumeProofNumberSearch::AttackPnVariant::NearKing ? 6 : 4);
        else if (move.drop && cheb >= 2) score += 4 + (cheb - 2);
        else score += cheb;

        if (prevWasNonKing) {
            if (move.to == prevMove.to) score -= 4;
            else if (!prevMove.drop && (move.to == prevMove.from || (!move.drop && move.from == prevMove.from))) {
                score -= 2;
            }
        }
        if (!move.drop) {
            const int tacticalBonus = (m_options.attackPnVariant == TsumeProofNumberSearch::AttackPnVariant::Tactical ? 3 : 2);
            if (move.promote) score -= tacticalBonus;
            if (m_pos.piece_at(move.to) != 0) score -= tacticalBonus;
        }
        if (score >= 5) return 3;
        if (score >= 1) return 2;
        return 1;
    }

    Visit visit(Numbers limit, int depth, const Site& site, shogi::Move prevMove)
    {
        const std::uint64_t startNodes = m_nodes;
        ++m_nodes;
        if ((m_nodes & 1023) == 0) checkLimits();
        if (m_options.parallel.lemmaHub && (m_nodes & m_options.parallel.syncIntervalMask) == 0) {
            m_ws.syncState.syncInto(*m_options.parallel.lemmaHub, m_options.parallel.workerId, m_table);
        }
        if (m_aborted) return {};

        const bool attack = m_pos.side_to_move() == m_attacker;
        const int remaining = remainingAt(depth);
        Visit outOfPlies;
        outOfPlies.numbers = {TsumeProof::kInfinite, 0};
        outOfPlies.disproof.limited = true;
        outOfPlies.disproofHand = site.hand;
        if (attack && remaining <= 0) return outOfPlies;

        const std::uint64_t key = Dom::keyOf(m_pos);
        Visit known;
        if (depth > 0 && concluded(key, site, remaining, known)) return known;

        if (!attack && depth > 0 && remaining <= 1) {
            if (!m_pos.has_legal_move()) return makeLeafVerdict(site, false, remaining);
            storeRefutation(site, site.hand, true, remaining, 1);
            return outOfPlies;
        }

        std::vector<shogi::Move>& moves = m_ws.moves[static_cast<std::size_t>(depth)];
        if (attack) m_pos.generate_checking_moves(moves);
        else m_pos.generate_legal_moves(moves);

        if (moves.empty()) return makeLeafVerdict(site, attack, remaining);
        if (remaining <= 0) {
            storeRefutation(site, site.hand, true, 0, 1);
            return outOfPlies;
        }
        if (depth >= TsumeProof::kMaxDepth) {
            m_table.storeEstimate(key, estimateDepth(depth), {0, TsumeProof::kInfinite});
            Visit assumed;
            assumed.numbers = {0, TsumeProof::kInfinite};
            assumed.length = TsumeProof::kAssumedLength;
            return assumed;
        }

        const bool lastCheck = attack && remaining <= 2;
        if (lastCheck && moves.size() < kEagerLastChecks && moves.size() >= limit.dn) {
            const Numbers estimate{1, static_cast<std::uint32_t>(moves.size())};
            m_table.storeEstimate(key, estimateDepth(depth), estimate);
            Visit unresolved;
            unresolved.numbers = estimate;
            return unresolved;
        }

        std::vector<Child>& children = m_ws.children[static_cast<std::size_t>(depth)];
        prepareChildren(site, depth, attack, lastCheck, prevMove, moves, children);
        const Tally current = searchChildren(key, depth, attack, limit, moves, children);
        if (m_aborted) return {};
        return conclude(key, site, depth, attack, current, m_nodes - startNodes);
    }

    Visit makeLeafVerdict(const Site& site, bool attack, int remaining)
    {
        Visit leaf;
        if (!attack && m_pos.is_in_check(m_pos.side_to_move())) {
            leaf.numbers = {0, TsumeProof::kInfinite};
            leaf.proofHand = Dom::withDefenderLimits(m_pos, m_attacker, Hand{}, site.hand);
            storeProof(site, leaf.proofHand, 0, 1);
        } else {
            leaf.disproofHand = attack ? Dom::computeAttackLeafDisproofHand(m_pos, m_attacker, site) : site.hand;
            storeRefutation(site, leaf.disproofHand, false, remaining, 1);
            leaf.numbers = {TsumeProof::kInfinite, 0};
        }
        return leaf;
    }

    void prepareChildren(const Site& site, int depth, bool attack, bool lastCheck, shogi::Move prevMove,
                         const std::vector<shogi::Move>& moves, std::vector<Child>& children)
    {
        children.assign(moves.size(), Child{});
        const shogi::Color defender = shogi::opposite(m_attacker);
        const int defKingSq = m_pos.find_king(defender);
        const int kingRow = defKingSq >= 0 ? shogi::square_row(defKingSq) : 0;
        const int kingCol = defKingSq >= 0 ? shogi::square_col(defKingSq) : 0;
        const bool prevWasNonKing = prevMove.is_valid() && (prevMove.drop || prevMove.to != defKingSq);

        for (std::size_t i = 0; i < moves.size(); ++i) {
            const shogi::Move& move = moves[i];
            const int captured = m_pos.piece_at(move.to);
            shogi::MoveUndo undo;
            m_pos.make_move(move, undo);
            children[i].key = Dom::keyOf(m_pos);
            children[i].site = Dom::siteAfter(m_pos, site, move, captured, attack);
            if (lastCheck) {
                const bool mated = judgeAfterLastCheck(children[i]);
                m_pos.unmake_move(move, undo);
                if (mated) {
                    children.resize(i + 1);
                    break;
                }
                continue;
            }
            bool prevEstUsed = false;
            if (lookUp(children[i], !attack, depth + 1, prevEstUsed)) {
                m_pos.unmake_move(move, undo);
                if ((attack && children[i].numbers.pn == 0 && children[i].length == 0)
                    || (!attack && children[i].numbers.dn == 0
                        && children[i].disproof.dependencies.none() && !children[i].disproof.limited)) {
                    children.resize(i + 1);
                    break;
                }
                continue;
            }
            m_pos.unmake_move(move, undo);

            if (!prevEstUsed) {
                if (!attack) {
                    if (move.drop) {
                        std::uint32_t dn = 1 + kDropWeight * static_cast<std::uint32_t>(Dom::handKind(move.piece));
                        if (m_options.unguardedDropPenalty > 0 && !m_pos.is_square_attacked(move.to, defender)) {
                            dn += m_options.unguardedDropPenalty;
                        }
                        children[i].numbers.dn = dn;
                    } else if (captured == 0 && defKingSq >= 0 && move.from != defKingSq) {
                        children[i].numbers.dn = 2;
                    }
                } else if (defKingSq >= 0) {
                    children[i].numbers.pn = attackInitialPn(move, kingRow, kingCol, prevMove, prevWasNonKing);
                }
            }
        }
    }

    Tally searchChildren(std::uint64_t key, int depth, bool attack, Numbers limit,
                         const std::vector<shogi::Move>& moves, std::vector<Child>& children)
    {
        m_table.onPath().push(key, depth);
        Tally current;
        const bool usePigou = (m_options.parallel.congestion != nullptr && depth <= m_options.parallel.pigouDepthLimit);
        while (true) {
            current = tally(children, attack, depth, limit);
            const Numbers numbers = current.numbers;
            if (numbers.pn == 0 || numbers.dn == 0 || numbers.pn >= limit.pn || numbers.dn >= limit.dn) break;

            std::uint32_t untilSecond = TsumeProof::kInfinite;
            if (current.second < TsumeProof::kInfinite) {
                const std::uint64_t bonus = m_options.marginDiv > 0
                    ? static_cast<std::uint64_t>(current.second) / static_cast<std::uint64_t>(m_options.marginDiv)
                    : 0;
                untilSecond = saturated(std::uint64_t{current.second} + 1 + bonus, TsumeProof::kInfinite);
            }
            Numbers childLimit;
            if (attack) {
                const std::uint32_t minProg = saturated(
                    std::uint64_t{current.bestNumbers.pn} + 1 + current.bestNumbers.pn / 2, TsumeProof::kInfinite);
                childLimit.pn = std::min(limit.pn, usePigou ? std::max(untilSecond, minProg) : untilSecond);
                childLimit.dn = saturated(std::uint64_t{limit.dn} - numbers.dn + current.bestNumbers.dn, TsumeProof::kInfinite);
            } else {
                const std::uint32_t minProg = saturated(
                    std::uint64_t{current.bestNumbers.dn} + 1 + current.bestNumbers.dn / 2, TsumeProof::kInfinite);
                childLimit.pn = saturated(std::uint64_t{limit.pn} - numbers.pn + current.bestNumbers.pn, TsumeProof::kInfinite);
                childLimit.dn = std::min(limit.dn, usePigou ? std::max(untilSecond, minProg) : untilSecond);
            }
            const shogi::Move move = moves[current.best];
            const std::uint64_t childKey = children[current.best].key;
            if (usePigou) m_options.parallel.congestion->enter(childKey);
            shogi::MoveUndo undo;
            m_pos.make_move(move, undo);
            const Visit child = visit(childLimit, depth + 1, children[current.best].site, move);
            m_pos.unmake_move(move, undo);
            if (usePigou) m_options.parallel.congestion->leave(childKey);
            if (m_aborted) break;
            Child& visited = children[current.best];
            visited.numbers = child.numbers;
            visited.length = child.length;
            visited.proofHand = child.proofHand;
            visited.disproofHand = child.disproofHand;
            visited.disproof = child.disproof;
        }
        m_table.onPath().pop(key);
        return current;
    }

    bool judgeAfterLastCheck(Child& child)
    {
        const bool noLegal = !m_pos.has_legal_move();
        if (noLegal && m_pos.is_in_check(m_pos.side_to_move())) {
            child.numbers = {0, TsumeProof::kInfinite};
            child.length = 0;
            child.proofHand = Dom::withDefenderLimits(m_pos, m_attacker, Hand{}, child.site.hand);
            storeProof(child.site, child.proofHand, 0, 1);
            return true;
        }
        child.numbers = {TsumeProof::kInfinite, 0};
        child.disproof.limited = !noLegal;
        child.disproofHand = child.site.hand;
        return false;
    }

    bool concluded(std::uint64_t key, const Site& site, int remaining, Visit& result) const
    {
        if (const Proof* proof = m_table.findProof(site, remaining)) {
            result.numbers = {0, TsumeProof::kInfinite};
            result.length = proof->length;
            result.proofHand = proof->hand;
            return true;
        }
        if (const Refutation* ref = m_table.findRefutation(site, remaining)) {
            result.numbers = {TsumeProof::kInfinite, 0};
            result.disproof.limited = (ref->validUpTo != TsumeProof::kRefutedAlways);
            result.disproofHand = ref->hand;
            return true;
        }
        if (m_maxPlies == TsumeProof::kUnlimited) {
            if (const Verdict* verdict = m_table.findVerdict(key); verdict && verdict->assumedMate) {
                result.numbers = {0, TsumeProof::kInfinite};
                result.length = TsumeProof::kAssumedLength;
                result.proofHand = site.hand;
                return true;
            }
        }
        return false;
    }

    bool lookUp(Child& child, bool childAttacks, int childDepth, bool& prevEstUsed) const
    {
        prevEstUsed = false;
        const int remaining = remainingAt(childDepth);
        Visit known;
        if (concluded(child.key, child.site, remaining, known)) {
            child.numbers = known.numbers;
            child.length = known.length;
            child.proofHand = known.proofHand;
            child.disproofHand = known.disproofHand;
            child.disproof = known.disproof;
            return true;
        }
        child.numbers = {TsumeProof::kInfinite, 0};
        child.disproofHand = child.site.hand;
        if (childAttacks && remaining <= 0) {
            child.disproof.limited = true;
            return true;
        }
        if (const int* onPath = m_table.onPath().find(child.key)) {
            child.disproof.dependencies.add(child.key, *onPath);
            return true;
        }
        if (m_table.recallPathDisproof(child.key, remaining, child.disproof)) return true;
        child.numbers = {};
        const int ed = estimateDepth(childDepth);
        if (m_usePrevEst) {
            bool isPrev = false;
            if (const Numbers* est = m_table.findEstimateOrPrev(child.key, ed, isPrev)) {
                if (!isPrev) {
                    child.numbers = *est;
                    if (est->pn == 0) child.length = TsumeProof::kAssumedLength;
                    return true;
                }
                if (est->pn > 0 && est->pn < TsumeProof::kInfinite) {
                    child.numbers = Numbers{std::max<std::uint32_t>(1, (est->pn + 1) / 2), 1};
                    prevEstUsed = true;
                    return false;
                }
            }
            return false;
        }
        if (const Numbers* estimate = m_table.findEstimate(child.key, ed)) {
            child.numbers = *estimate;
            if (estimate->pn == 0) child.length = TsumeProof::kAssumedLength;
            return true;
        }
        return false;
    }

    Tally tally(const std::vector<Child>& children, bool attack, int depth, Numbers limit) const
    {
        Tally result;
        std::uint64_t sumPn = 0;
        std::uint64_t sumDn = 0;
        std::uint32_t minPn = TsumeProof::kInfinite;
        std::uint32_t minDn = TsumeProof::kInfinite;
        std::uint64_t bestCost = std::uint64_t{TsumeProof::kInfinite} * 16ULL + 1;
        std::uint64_t secondCost = bestCost;
        std::uint64_t bestTie = 0;
        bool anyProven = false;
        bool anyDisproven = false;
        int shortest = 0;
        int longest = 0;
        const bool useTie = (m_options.tieBreakSeed != 0);
        const bool usePigou = (m_options.parallel.congestion != nullptr && depth <= m_options.parallel.pigouDepthLimit);

        for (std::size_t i = 0; i < children.size(); ++i) {
            const Numbers numbers = children[i].numbers;
            const int length = children[i].length;
            const Disproof& disproof = children[i].disproof;
            sumPn += numbers.pn;
            sumDn += numbers.dn;
            minPn = std::min(minPn, numbers.pn);
            minDn = std::min(minDn, numbers.dn);
            if (numbers.pn == 0) {
                if (!anyProven || length < shortest) {
                    shortest = length;
                    result.shortest = i;
                }
                if (!anyProven || length > longest) {
                    longest = length;
                    result.longest = i;
                }
                anyProven = true;
            }
            if (numbers.dn == 0) {
                if (attack) {
                    result.disproof.dependencies.merge(disproof.dependencies);
                    result.disproof.limited |= disproof.limited;
                } else {
                    const Disproof& chosen = result.disproof;
                    const bool free = disproof.dependencies.none();
                    const bool chosenFree = chosen.dependencies.none();
                    bool better = !anyDisproven;
                    if (!better && free != chosenFree) better = free;
                    else if (!better && disproof.limited != chosen.limited) better = !disproof.limited;
                    else if (!better && !free) better = disproof.dependencies.shallowest > chosen.dependencies.shallowest;
                    if (better) {
                        result.disproof = disproof;
                        result.refuter = i;
                        result.disproofHand = children[i].disproofHand;
                    }
                }
                anyDisproven = true;
            }

            const std::uint64_t cost = childSelectionCost(children[i], attack, limit, m_options, usePigou);
            if (cost < bestCost) {
                secondCost = bestCost;
                bestCost = cost;
                result.best = i;
                result.bestNumbers = numbers;
                if (useTie) bestTie = tieHash(children[i].key, m_options.tieBreakSeed);
            } else if (cost == bestCost && useTie) {
                secondCost = bestCost;
                if (const std::uint64_t h = tieHash(children[i].key, m_options.tieBreakSeed); h < bestTie) {
                    bestTie = h;
                    result.best = i;
                    result.bestNumbers = numbers;
                }
            } else if (cost < secondCost) {
                secondCost = cost;
            }
        }
        result.second = static_cast<std::uint32_t>(std::min<std::uint64_t>(secondCost, TsumeProof::kInfinite + 1));
        result.numbers = attack
            ? Numbers{minPn, saturated(sumDn, TsumeProof::kInfinite)}
            : Numbers{saturated(sumPn, TsumeProof::kInfinite), minDn};
        result.length = std::min<int>(TsumeProof::kAssumedLength, 1 + (attack ? shortest : longest));
        return result;
    }

    Visit conclude(std::uint64_t key, const Site& site, int depth, bool attack, const Tally& tally, std::uint64_t work)
    {
        Visit result;
        result.numbers = tally.numbers;
        if (tally.numbers.pn == 0) {
            if (depth == 0 && !attack) m_rootReply = m_ws.moves[0][tally.longest];
            result.length = tally.length;
            if (tally.length >= TsumeProof::kAssumedLength) {
                result.proofHand = site.hand;
                storeAssumedMate(key, work);
                return result;
            }
            const std::vector<Child>& children = m_ws.children[static_cast<std::size_t>(depth)];
            if (attack) {
                const shogi::Move& move = m_ws.moves[static_cast<std::size_t>(depth)][tally.shortest];
                result.proofHand = children[tally.shortest].proofHand;
                if (move.drop) result.proofHand.add(Dom::handKind(move.piece));
                else if (const int captured = m_pos.piece_at(move.to); captured != 0) {
                    result.proofHand.remove(Dom::handKind(shogi::piece_type(captured)));
                }
            } else {
                for (const Child& child : children) result.proofHand.raise(child.proofHand);
                result.proofHand = Dom::withDefenderLimits(m_pos, m_attacker, result.proofHand, site.hand);
            }
            storeProof(site, result.proofHand, tally.length, work);
            return result;
        }
        if (tally.numbers.dn != 0) {
            m_table.storeEstimate(key, estimateDepth(depth), tally.numbers);
            return result;
        }
        if (depth == 0 && !attack) m_rootReply = m_ws.moves[0][tally.refuter];

        const Dependencies& all = tally.disproof.dependencies;
        Dependencies above;
        bool lost = false;
        for (int i = 0; i < all.count; ++i) {
            const std::uint64_t dependency = all.keys[static_cast<std::size_t>(i)];
            if (dependency == key) continue;
            const int* onPath = m_table.onPath().find(dependency);
            if (!onPath) lost = true;
            else above.add(dependency, *onPath);
        }
        if (lost) {
            above.incomplete = true;
            above.shallowest = 0;
        } else if (all.incomplete && all.shallowest < depth) {
            above.incomplete = true;
            above.shallowest = std::min(above.shallowest, all.shallowest);
        }
        const bool limited = tally.disproof.limited;
        const int remaining = remainingAt(depth);
        result.disproof.limited = limited;
        result.disproofHand = site.hand;
        if (above.none()) {
            const auto d = static_cast<std::size_t>(depth);
            result.disproofHand = attack
                ? Dom::computeAttackNodeDisproofHand(m_pos, m_attacker, site, m_ws.moves[d], m_ws.children[d])
                : Dom::computeDefenseDisproofHand(m_pos, m_attacker, site, m_ws.moves[d][tally.refuter], tally.disproofHand);
            storeRefutation(site, result.disproofHand, limited, remaining, work);
            return result;
        }
        if (!above.incomplete) m_table.rememberPathDisproof(key, above, limited ? remaining : TsumeProof::kUnlimited);
        result.disproof.dependencies = above;
        return result;
    }

    void storeProof(const Site& site, Hand proofHand, int length, std::uint64_t work)
    {
        bool storedNew = false;
        if (!m_table.storeProof(site, proofHand, length, &storedNew)) {
            m_aborted = true;
            return;
        }
        if (m_options.parallel.lemmaHub && storedNew && work >= m_options.parallel.minShareWork
            && length < TsumeProof::kAssumedLength) {
            m_ws.syncState.outProofs.push_back(TsumeProof::SharedLemmaHub::SharedProof{
                site.board, proofHand, static_cast<std::uint16_t>(length), m_options.parallel.workerId});
        }
    }

    void storeAssumedMate(std::uint64_t key, std::uint64_t work)
    {
        if (!m_table.storeAssumedMate(key, work)) m_aborted = true;
    }

    void storeRefutation(const Site& site, Hand disproofHand, bool limited, int remaining, std::uint64_t work)
    {
        bool storedNew = false;
        if (!m_table.storeRefutation(site, disproofHand, limited, remaining, work, &storedNew)) {
            m_aborted = true;
            return;
        }
        if (m_options.parallel.lemmaHub && storedNew && work >= m_options.parallel.minShareWork) {
            const std::uint16_t valid = limited
                ? static_cast<std::uint16_t>(std::clamp(remaining, 0, static_cast<int>(TsumeProof::kRefutedAlways) - 1))
                : TsumeProof::kRefutedAlways;
            m_ws.syncState.outRefs.push_back(TsumeProof::SharedLemmaHub::SharedRefutation{
                site.board, disproofHand, valid, m_options.parallel.workerId, saturated(work, TsumeProof::kInfinite)});
        }
    }

    ProofTable& m_table;
    Workspace& m_ws;
    const SearchOptions& m_options;
    shogi::Position m_pos;
    shogi::Color m_attacker = shogi::Color::Black;
    StopGroup m_stops;
    int m_maxPlies = TsumeProof::kUnlimited;
    int m_prevRunMaxPlies = -1;
    bool m_usePrevEst = false;
    std::uint64_t m_nodes = 0;
    bool m_aborted = false;
    bool m_cancelled = false;
    bool m_rootBoundTightened = false;
    shogi::Move m_rootReply{};
    Clock::time_point m_deadline;
};

/**
 * @brief 証明された詰みから最短手数（攻方最短・玉方最長）と手順を非破壊に復元するリゾルバ
 */
class ShortestLineResolver
{
public:
    explicit ShortestLineResolver(DfpnCore& core)
        : m_core(core)
    {
    }

    Settled settle(const shogi::Position& rootPos, int& plies, shogi::Move& move, Clock::time_point deadline)
    {
        return rootPos.side_to_move() == m_core.attacker()
            ? settleAttack(rootPos, plies, move, deadline)
            : settleDefense(rootPos, plies, move, deadline);
    }

    void followLine(const shogi::Position& rootPos, Result& result, Clock::time_point deadline)
    {
        shogi::Position cur = rootPos;
        std::vector<shogi::Move> line;
        int plies = result.plies;
        shogi::Move move = result.move;
        while (true) {
            if (!move.is_valid()) return;
            line.push_back(move);
            cur.do_move(move);
            if (--plies <= 0) break;
            if (cur.side_to_move() == m_core.attacker()) {
                const Settled found = ensureMatingMove(cur, plies, move, deadline);
                if (found == Settled::Cancelled) result.status = Status::Cancelled;
                if (found != Settled::Exact) return;
                continue;
            }
            int length = plies;
            const Settled settled = settleDefense(cur, length, move, deadline);
            if (settled == Settled::Cancelled) result.status = Status::Cancelled;
            if (settled != Settled::Exact || length != plies) return;
        }
        result.line = std::move(line);
    }

private:
    Settled settleAttack(const shogi::Position& pos, int& plies, shogi::Move& move, Clock::time_point deadline)
    {
        Settled settled = Settled::Exact;
        while (plies > 1) {
            const Result shorter = m_core.runAt(pos, plies - 2, deadline, true);
            if (shorter.status == Status::TooLong || shorter.status == Status::NoMate) break;
            if (shorter.status != Status::Mate) {
                settled = shorter.status == Status::Cancelled ? Settled::Cancelled : Settled::Unverified;
                break;
            }
            plies = shorter.plies;
            m_core.publishBestPlies(plies);
        }
        if (settled == Settled::Exact) settled = ensureMatingMove(pos, plies, move, deadline);
        return settled;
    }

    Settled settleDefense(const shogi::Position& pos, int& plies, shogi::Move& move, Clock::time_point deadline)
    {
        shogi::Position cur = pos;
        std::vector<shogi::Move> replies;
        cur.generate_legal_moves(replies);
        if (replies.empty()) {
            plies = 0;
            return Settled::Exact;
        }
        std::vector<int> lengths;
        lengths.reserve(replies.size());
        for (const shogi::Move& reply : replies) {
            shogi::MoveUndo undo;
            cur.make_move(reply, undo);
            int length = m_core.provenLength(cur);
            bool cancelled = false;
            if (length == TsumeProof::kNoLength && plies > 0) {
                const Result proved = m_core.runAt(cur, plies - 1, deadline, false);
                cancelled = (proved.status == Status::Cancelled);
                if (proved.status == Status::Mate) length = proved.plies;
            }
            cur.unmake_move(reply, undo);
            if (cancelled) return Settled::Cancelled;
            if (length == TsumeProof::kNoLength) return Settled::Unverified;
            lengths.push_back(length);
        }
        while (true) {
            const std::size_t longest = static_cast<std::size_t>(
                std::max_element(lengths.begin(), lengths.end()) - lengths.begin());
            move = replies[longest];
            plies = 1 + lengths[longest];
            if (lengths[longest] <= 1) return Settled::Exact;
            shogi::MoveUndo undo;
            cur.make_move(replies[longest], undo);
            const Result shorter = m_core.runAt(cur, lengths[longest] - 2, deadline, false);
            cur.unmake_move(replies[longest], undo);
            if (shorter.status == Status::TooLong || shorter.status == Status::NoMate) return Settled::Exact;
            if (shorter.status == Status::Cancelled) return Settled::Cancelled;
            if (shorter.status != Status::Mate) return Settled::Unverified;
            lengths[longest] = shorter.plies;
        }
    }

    bool findMatingMove(const shogi::Position& pos, int plies, shogi::Move& move) const
    {
        shogi::Position cur = pos;
        std::vector<shogi::Move> checks;
        cur.generate_checking_moves(checks);
        int shortest = plies;
        bool found = false;
        for (const shogi::Move& check : checks) {
            shogi::MoveUndo undo;
            cur.make_move(check, undo);
            const int length = m_core.provenLength(cur);
            cur.unmake_move(check, undo);
            if (length >= shortest) continue;
            shortest = length;
            move = check;
            found = true;
        }
        return found;
    }

    Settled ensureMatingMove(const shogi::Position& pos, int plies, shogi::Move& move, Clock::time_point deadline)
    {
        if (findMatingMove(pos, plies, move)) return Settled::Exact;
        const Result proved = m_core.runAt(pos, plies, deadline, false);
        if (proved.status == Status::Cancelled) return Settled::Cancelled;
        return (proved.status == Status::Mate && findMatingMove(pos, plies, move)) ? Settled::Exact : Settled::Unverified;
    }

    DfpnCore& m_core;
};

} // namespace

TsumeProofNumberSearch::TsumeProofNumberSearch(TableLimits limits)
    : m_table(limits.verdictSlots)
{
}

void TsumeProofNumberSearch::resetConclusions()
{
    m_table.beginSearch(false);
}

int TsumeProofNumberSearch::seedMainLineProofs(const shogi::Position& startPos, shogi::Color attacker,
                                               const std::vector<shogi::Move>& pv)
{
    shogi::Position cur = startPos;
    const int totalPlies = static_cast<int>(pv.size());
    int seeded = 0;
    for (int t = 0; t <= totalPlies; ++t) {
        const Site site = Dom::siteOf(cur, attacker);
        const int rem = totalPlies - t;
        Hand proofHand = site.hand;
        if (t == totalPlies && !cur.has_legal_move() && cur.is_in_check(cur.side_to_move())) {
            proofHand = Dom::withDefenderLimits(cur, attacker, Hand{}, site.hand);
        }
        bool storedNew = false;
        if (m_table.storeProof(site, proofHand, rem, &storedNew) && storedNew) ++seeded;
        if (t < totalPlies && !cur.do_move(pv[static_cast<std::size_t>(t)])) break;
    }
    return seeded;
}

Result TsumeProofNumberSearch::solve(const shogi::Position& position, shogi::Color attacker, int maxPlies,
                                     int timeLimitMs, const std::atomic_bool& stop, const std::atomic_bool* alsoStop)
{
    return solveWithStops(position, attacker, maxPlies, timeLimitMs, StopGroup{{{&stop, alsoStop, nullptr}}}, false);
}

Result TsumeProofNumberSearch::solveLine(const shogi::Position& position, shogi::Color attacker, int maxPlies,
                                         int timeLimitMs, const std::atomic_bool& stop,
                                         const std::atomic_bool* alsoStop)
{
    return solveWithStops(position, attacker, maxPlies, timeLimitMs, StopGroup{{{&stop, alsoStop, nullptr}}}, true);
}

Result TsumeProofNumberSearch::solveWithStops(const shogi::Position& position, shogi::Color attacker, int maxPlies,
                                              int timeLimitMs, const StopGroup& stops, bool wantLine)
{
    DfpnCore core(m_table, m_workspace, m_options, position, attacker, stops);

    const Clock::time_point start = Clock::now();
    const Clock::time_point deadline = timeLimitMs > 0 ? start + std::chrono::milliseconds(timeLimitMs)
                                                       : Clock::time_point::max();
    const bool bounded = maxPlies >= 0 && maxPlies <= TsumeProof::kMaxDepth;

    Result result;
    if (bounded && maxPlies == 0) {
        result = core.runAt(position, 0, deadline, false);
    } else {
        Clock::time_point firstDeadline = deadline;
        if (bounded && timeLimitMs > 0) {
            const int halfBudget = std::max(1, timeLimitMs / 2);
            const int share = std::min(halfBudget, std::max(timeLimitMs / kUnlimitedShare, kUnlimitedMinMs));
            firstDeadline = std::min(deadline, start + std::chrono::milliseconds(share));
        }
        result = core.runAt(position, TsumeProof::kUnlimited, firstDeadline, false);
        if (core.rootBoundTightened() && m_options.parallel.sharedBestPlies) {
            const int best = m_options.parallel.sharedBestPlies->load(std::memory_order_acquire);
            if (best > 0 && best < TsumeProof::kUnlimited) {
                const int target = bounded ? std::min(maxPlies, best) : best;
                result = core.runAt(position, target, deadline, false);
            }
        }
        const bool tooLongProof = result.status == Status::Mate && maxPlies >= 0 && result.plies > maxPlies;
        if (bounded && (tooLongProof || result.status == Status::Unknown)) {
            result = core.runAt(position, maxPlies, deadline, false);
        } else if (tooLongProof) {
            result = Result{};
        } else if (result.status == Status::Unknown && !core.aborted()) {
            result = core.runAt(position, TsumeProof::kMaxDepth, deadline, false);
            if (result.status == Status::TooLong) result = Result{};
        }
    }

    if (result.status == Status::Mate) {
        core.publishBestPlies(result.plies);
        ShortestLineResolver resolver(core);
        const Settled settled = resolver.settle(position, result.plies, result.move, deadline);
        if (settled == Settled::Cancelled) result.status = Status::Cancelled;
        result.exact = (settled == Settled::Exact);
        if (wantLine && result.exact) resolver.followLine(position, result, deadline);
    }
    result.nodes = core.nodes();
    result.discardedVerdicts = core.discardedVerdicts();
    return result;
}
