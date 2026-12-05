/// @file tsumeproofnumbersearch.cpp
/// @brief 証明数探索（df-pn）による、王手の連続で詰むか・詰まないかの判定

#include "tsumeproofnumbersearch.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

namespace {

std::uint64_t keyOf(const shogi::Position& position)
{
    const std::uint64_t key = position.position_key();
    return key == 0 ? 1 : key;
}

std::uint32_t saturated(std::uint64_t value, std::uint32_t infinite)
{
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(value, infinite));
}

int handKind(shogi::PieceType type)
{
    return static_cast<int>(shogi::unpromote(type)) - 1;
}

shogi::PieceType handPiece(int kind)
{
    return static_cast<shogi::PieceType>(kind + 1);
}

} // namespace

TsumeProofNumberSearch::TsumeProofNumberSearch(TableLimits limits)
    : m_table(limits.verdictSlots)
{
}

TsumeProofNumberSearch::Result TsumeProofNumberSearch::solve(const shogi::Position& position, shogi::Color attacker,
                                                             int maxPlies, int timeLimitMs, const std::atomic_bool& stop,
                                                             const std::atomic_bool* alsoStop)
{
    return search(position, attacker, maxPlies, timeLimitMs, stop, alsoStop, false);
}

TsumeProofNumberSearch::Result TsumeProofNumberSearch::solveLine(const shogi::Position& position, shogi::Color attacker,
                                                                 int maxPlies, int timeLimitMs,
                                                                 const std::atomic_bool& stop,
                                                                 const std::atomic_bool* alsoStop)
{
    return search(position, attacker, maxPlies, timeLimitMs, stop, alsoStop, true);
}

TsumeProofNumberSearch::Result TsumeProofNumberSearch::search(const shogi::Position& position, shogi::Color attacker,
                                                              int maxPlies, int timeLimitMs, const std::atomic_bool& stop,
                                                              const std::atomic_bool* alsoStop, bool wantLine)
{
    using Clock = std::chrono::steady_clock;
    m_position = position;
    m_attacker = attacker;
    m_stop = &stop;
    m_alsoStop = alsoStop;
    m_table.beginSearch();
    m_moves.resize(static_cast<std::size_t>(TsumeProof::kMaxDepth) + 1);
    m_children.resize(static_cast<std::size_t>(TsumeProof::kMaxDepth) + 1);
    m_nodes = 0;

    const Clock::time_point start = Clock::now();
    const Clock::time_point deadline = timeLimitMs > 0 ? start + std::chrono::milliseconds(timeLimitMs)
                                                       : Clock::time_point::max();
    const bool bounded = maxPlies >= 0 && maxPlies <= TsumeProof::kMaxDepth;

    Result result;
    if (bounded && maxPlies == 0) {
        result = run(0, deadline);
    } else {
        // 1) 手数を限らずに調べる（何手かけても詰まないことはこちらが早く分かる）。
        //    手数を限るときは、短い予算（<=100ms）でも段階2に時間を残すため上限を全体の半分に抑える。
        Clock::time_point firstDeadline = deadline;
        if (bounded && timeLimitMs > 0) {
            const int halfBudget = std::max(1, timeLimitMs / 2);
            const int share = std::min(halfBudget, std::max(timeLimitMs / kUnlimitedShare, kUnlimitedMinMs));
            firstDeadline = std::min(deadline, start + std::chrono::milliseconds(share));
        }
        result = run(TsumeProof::kUnlimited, firstDeadline);
        const bool tooLongProof = result.status == Status::Mate && maxPlies >= 0 && result.plies > maxPlies;
        if (bounded && (tooLongProof || result.status == Status::Unknown)) {
            result = run(maxPlies, deadline);
        } else if (tooLongProof) {
            result = Result{};
        } else if (result.status == Status::Unknown && !m_aborted) {
            result = run(TsumeProof::kMaxDepth, deadline);
            if (result.status == Status::TooLong) result = Result{};
        }
    }
    if (result.status == Status::Mate) {
        const Settled settled = settle(result.plies, result.move, deadline);
        if (settled == Settled::Cancelled) result.status = Status::Cancelled;
        result.exact = settled == Settled::Exact;
        if (wantLine && result.exact) followLine(result, deadline);
    }
    result.nodes = m_nodes;
    result.discardedVerdicts = m_table.discardedVerdicts();
    return result;
}

TsumeProofNumberSearch::Result TsumeProofNumberSearch::run(int maxPlies, std::chrono::steady_clock::time_point deadline)
{
    m_maxPlies = maxPlies;
    m_deadline = deadline;
    m_table.beginRun();
    m_aborted = false;
    m_cancelled = false;
    m_rootReply = shogi::Move{};

    Result result;
    checkLimits();
    const Visit root = m_aborted ? Visit{} : visit({TsumeProof::kInfinite, TsumeProof::kInfinite}, 0, siteOf(m_position), shogi::Move{});
    if (m_cancelled) {
        result.status = Status::Cancelled;
    } else if (m_aborted) {
        result.status = Status::Unknown;
    } else if (root.numbers.dn == 0 && root.disproof.dependencies.none()) {
        result.status = root.disproof.limited ? Status::TooLong : Status::NoMate;
        result.move = m_rootReply;
        if (!result.move.is_valid() && m_position.side_to_move() != m_attacker) {
            std::vector<shogi::Move> replies;
            m_position.generate_legal_moves(replies);
            if (!replies.empty()) result.move = replies.front();
        }
    } else if (root.numbers.pn == 0 && root.length < TsumeProof::kAssumedLength) {
        result.status = Status::Mate;
        result.plies = root.length;
        result.move = m_rootReply;
    }
    return result;
}

TsumeProofNumberSearch::Settled TsumeProofNumberSearch::settle(int& plies, shogi::Move& move,
                                                               std::chrono::steady_clock::time_point deadline)
{
    return m_position.side_to_move() == m_attacker ? settleAttack(plies, move, deadline)
                                                   : settleDefense(plies, move, deadline);
}

TsumeProofNumberSearch::Settled TsumeProofNumberSearch::settleAttack(int& plies, shogi::Move& move,
                                                                     std::chrono::steady_clock::time_point deadline)
{
    Settled settled = Settled::Exact;
    while (plies > 1) {
        const Result shorter = run(plies - 2, deadline);
        if (shorter.status == Status::TooLong || shorter.status == Status::NoMate) break;
        if (shorter.status != Status::Mate) {
            settled = shorter.status == Status::Cancelled ? Settled::Cancelled : Settled::Unverified;
            break;
        }
        plies = shorter.plies;
    }
    if (!findMatingMove(plies, move) && settled == Settled::Exact) settled = Settled::Unverified;
    return settled;
}

TsumeProofNumberSearch::Settled TsumeProofNumberSearch::settleDefense(int& plies, shogi::Move& move,
                                                                      std::chrono::steady_clock::time_point deadline)
{
    std::vector<shogi::Move> replies;
    m_position.generate_legal_moves(replies);
    if (replies.empty()) {
        plies = 0;
        return Settled::Exact;
    }
    std::vector<int> lengths;
    lengths.reserve(replies.size());
    for (const shogi::Move& reply : replies) {
        shogi::MoveUndo undo;
        m_position.make_move(reply, undo);
        const int length = provenLength(m_position);
        m_position.unmake_move(reply, undo);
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
        m_position.make_move(replies[longest], undo);
        const Result shorter = run(lengths[longest] - 2, deadline);
        m_position.unmake_move(replies[longest], undo);
        if (shorter.status == Status::TooLong || shorter.status == Status::NoMate) return Settled::Exact;
        if (shorter.status == Status::Cancelled) return Settled::Cancelled;
        if (shorter.status != Status::Mate) return Settled::Unverified;
        lengths[longest] = shorter.plies;
    }
}

bool TsumeProofNumberSearch::findMatingMove(int plies, shogi::Move& move)
{
    std::vector<shogi::Move> checks;
    m_position.generate_checking_moves(checks);
    int shortest = plies;
    bool found = false;
    for (const shogi::Move& check : checks) {
        shogi::MoveUndo undo;
        m_position.make_move(check, undo);
        const int length = provenLength(m_position);
        m_position.unmake_move(check, undo);
        if (length >= shortest) continue;
        shortest = length;
        move = check;
        found = true;
    }
    return found;
}

void TsumeProofNumberSearch::followLine(Result& result, std::chrono::steady_clock::time_point deadline)
{
    std::vector<shogi::Move> line;
    int plies = result.plies;
    shogi::Move move = result.move;
    while (true) {
        if (!move.is_valid()) return;
        line.push_back(move);
        m_position.do_move(move);
        if (--plies <= 0) break;
        if (m_position.side_to_move() == m_attacker) {
            if (!findMatingMove(plies, move)) return;
            continue;
        }
        int length = plies;
        const Settled settled = settleDefense(length, move, deadline);
        if (settled == Settled::Cancelled) result.status = Status::Cancelled;
        if (settled != Settled::Exact || length != plies) return;
    }
    result.line = std::move(line);
}

void TsumeProofNumberSearch::checkLimits()
{
    if (m_stop->load(std::memory_order_relaxed)
        || (m_alsoStop != nullptr && m_alsoStop->load(std::memory_order_relaxed))) {
        m_aborted = true;
        m_cancelled = true;
    } else if (std::chrono::steady_clock::now() >= m_deadline) {
        m_aborted = true;
    }
}

int TsumeProofNumberSearch::totalHandCount(int kind) const
{
    const shogi::PieceType pt = handPiece(kind);
    return m_position.hand_count(m_attacker, pt) + m_position.hand_count(shogi::opposite(m_attacker), pt);
}

TsumeProofNumberSearch::Hand TsumeProofNumberSearch::computeAttackLeafDisproofHand(const Site& site) const
{
    Hand dh = site.hand;
    const int defKingSq = m_position.find_king(shogi::opposite(m_attacker));
    if (defKingSq < 0) return dh;
    const shogi::Bitboard empty = ~m_position.occupied();
    for (int k = 0; k < Hand::kKinds; ++k) {
        if (site.hand.count(k) != 0) continue;
        const int tot = totalHandCount(k);
        if (tot == 0) continue;
        const shogi::PieceType pt = handPiece(k);
        if ((m_position.check_targets(pt, m_attacker, defKingSq, m_position.occupied()) & empty).none()) {
            dh.set(k, tot);
        }
    }
    return dh;
}

TsumeProofNumberSearch::Hand TsumeProofNumberSearch::computeAttackNodeDisproofHand(const Site& site, int depth) const
{
    const auto& moves = m_moves[static_cast<std::size_t>(depth)];
    const auto& children = m_children[static_cast<std::size_t>(depth)];
    const int defKingSq = m_position.find_king(shogi::opposite(m_attacker));
    const shogi::Bitboard empty = ~m_position.occupied();

    Hand dh;
    for (int k = 0; k < Hand::kKinds; ++k) {
        const int cur = site.hand.count(k);
        const int maxTotal = totalHandCount(k);
        int limitK = maxTotal;
        if (limitK > cur) {
            for (std::size_t j = 0; j < children.size(); ++j) {
                int childAllowed = children[j].disproofHand.count(k);
                const shogi::Move& mv = moves[j];
                if (mv.drop) {
                    if (handKind(mv.piece) == k) childAllowed = std::min(maxTotal, childAllowed + 1);
                } else {
                    const int cap = m_position.piece_at(mv.to);
                    if (cap != 0 && handKind(shogi::piece_type(cap)) == k) {
                        childAllowed = std::max(0, childAllowed - 1);
                    }
                }
                if (childAllowed < limitK) limitK = childAllowed;
                if (limitK <= cur) {
                    limitK = cur;
                    break;
                }
            }
        }
        if (cur == 0 && limitK > 0 && defKingSq >= 0) {
            const shogi::PieceType pt = handPiece(k);
            if ((m_position.check_targets(pt, m_attacker, defKingSq, m_position.occupied()) & empty).any()) {
                limitK = 0;
            }
        }
        dh.set(k, std::clamp(limitK, cur, maxTotal));
    }
    return dh;
}

TsumeProofNumberSearch::Hand TsumeProofNumberSearch::computeDefenseDisproofHand(const Site& site, int depth,
                                                                                const Tally& tally) const
{
    const shogi::Move& refMv = m_moves[static_cast<std::size_t>(depth)][tally.refuter];
    Hand dh = tally.disproofHand;
    if (refMv.drop) {
        const int dk = handKind(refMv.piece);
        const int cap = std::max(0, totalHandCount(dk) - 1);
        if (dh.count(dk) > cap) dh.set(dk, cap);
    }
    for (int k = 0; k < Hand::kKinds; ++k) {
        const int maxT = totalHandCount(k);
        const int cur = site.hand.count(k);
        dh.set(k, std::clamp(dh.count(k), cur, maxT));
    }
    return dh;
}

std::uint32_t TsumeProofNumberSearch::attackInitialPn(const shogi::Move& move, int kingRow, int kingCol,
                                                      const shogi::Move& prevMove, bool prevWasNonKing) const
{
    const int cheb = std::max(std::abs(shogi::square_row(move.to) - kingRow),
                              std::abs(shogi::square_col(move.to) - kingCol));
    int score = 0;
    if (cheb <= 1) score -= 4;
    else if (move.drop && cheb >= 2) score += 4 + (cheb - 2);
    else score += cheb;

    // 非玉因果鎖：直前の玉方手（玉移動以外）が関与したマスを消費する王手を最優先
    if (prevWasNonKing) {
        if (move.to == prevMove.to) score -= 4;
        else if (!prevMove.drop && (move.to == prevMove.from || (!move.drop && move.from == prevMove.from))) score -= 2;
    }
    // 成り王手・捕獲王手を優先
    if (!move.drop) {
        if (move.promote) score -= 2;
        if (m_position.piece_at(move.to) != 0) score -= 2;
    }
    if (score >= 5) return 3;
    if (score >= 1) return 2;
    return 1;
}

TsumeProofNumberSearch::Visit TsumeProofNumberSearch::visit(Numbers limit, int depth, const Site& site,
                                                            shogi::Move prevMove)
{
    const std::uint64_t startNodes = m_nodes;
    ++m_nodes;
    if ((m_nodes & 1023) == 0) checkLimits();
    if (m_aborted) return {};

    const bool attack = m_position.side_to_move() == m_attacker;
    const int remaining = remainingAt(depth);
    Visit outOfPlies;
    outOfPlies.numbers = {TsumeProof::kInfinite, 0};
    outOfPlies.disproof.limited = true;
    outOfPlies.disproofHand = site.hand;
    if (attack && remaining <= 0) return outOfPlies;

    const std::uint64_t key = keyOf(m_position);
    Visit known;
    if (depth > 0 && concluded(key, site, remaining, known)) return known;

    // 玉方手番で残り手数 <= 1：合法手が1つでもあれば次手残り0で即不詰、無ければ0手詰み
    if (!attack && depth > 0 && remaining <= 1) {
        if (!m_position.has_legal_move()) {
            Visit leaf;
            if (m_position.is_in_check(m_position.side_to_move())) {
                leaf.numbers = {0, TsumeProof::kInfinite};
                leaf.proofHand = withDefenderLimits(Hand{}, site.hand);
                storeProof(site, leaf.proofHand, 0);
            } else {
                storeRefutation(site, site.hand, false, remaining, 1);
                leaf.numbers = {TsumeProof::kInfinite, 0};
                leaf.disproofHand = site.hand;
            }
            return leaf;
        }
        storeRefutation(site, site.hand, true, remaining, 1);
        return outOfPlies;
    }

    std::vector<shogi::Move>& moves = m_moves[static_cast<std::size_t>(depth)];
    if (attack) m_position.generate_checking_moves(moves);
    else m_position.generate_legal_moves(moves);

    if (moves.empty()) {
        Visit leaf;
        if (!attack && m_position.is_in_check(m_position.side_to_move())) {
            leaf.numbers = {0, TsumeProof::kInfinite};
            leaf.proofHand = withDefenderLimits(Hand{}, site.hand);
            storeProof(site, leaf.proofHand, 0);
        } else {
            leaf.disproofHand = attack ? computeAttackLeafDisproofHand(site) : site.hand;
            storeRefutation(site, leaf.disproofHand, false, remaining, 1);
            leaf.numbers = {TsumeProof::kInfinite, 0};
        }
        return leaf;
    }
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

    std::vector<Child>& children = m_children[static_cast<std::size_t>(depth)];
    prepareChildren(site, depth, attack, lastCheck, prevMove, moves, children);
    const Tally current = searchChildren(key, depth, attack, limit, moves, children);
    if (m_aborted) return {};
    return conclude(key, site, depth, attack, current, m_nodes - startNodes);
}

void TsumeProofNumberSearch::prepareChildren(const Site& site, int depth, bool attack, bool lastCheck,
                                             shogi::Move prevMove, const std::vector<shogi::Move>& moves,
                                             std::vector<Child>& children)
{
    children.assign(moves.size(), Child{});
    const int defKingSq = m_position.find_king(shogi::opposite(m_attacker));
    const int kingRow = defKingSq >= 0 ? shogi::square_row(defKingSq) : 0;
    const int kingCol = defKingSq >= 0 ? shogi::square_col(defKingSq) : 0;
    const bool prevWasNonKing = prevMove.is_valid() && (prevMove.drop || prevMove.to != defKingSq);

    for (std::size_t i = 0; i < moves.size(); ++i) {
        const shogi::Move& move = moves[i];
        const int captured = m_position.piece_at(move.to);
        shogi::MoveUndo undo;
        m_position.make_move(move, undo);
        children[i].key = keyOf(m_position);
        children[i].site = siteAfter(site, move, captured, attack);
        if (lastCheck) {
            const bool mated = judgeAfterLastCheck(children[i]);
            m_position.unmake_move(move, undo);
            if (mated) {
                children.resize(i + 1);
                break;
            }
            continue;
        }
        if (lookUp(children[i], !attack, depth + 1)) {
            m_position.unmake_move(move, undo);
            // 攻め方は即詰み（length==0）のみ即打ち切り（より短い詰みや実証明を見逃さず仮定詰みも避ける）。
            // 玉方は無条件・手数無制限の不詰が見つかれば残りの応手展開を省ける。
            if ((attack && children[i].numbers.pn == 0 && children[i].length == 0)
                || (!attack && children[i].numbers.dn == 0
                    && children[i].disproof.dependencies.none() && !children[i].disproof.limited)) {
                children.resize(i + 1);
                break;
            }
            continue;
        }
        m_position.unmake_move(move, undo);

        if (!attack) {
            if (move.drop) {
                children[i].numbers.dn = 1 + kDropWeight * static_cast<std::uint32_t>(handKind(move.piece));
            } else if (captured == 0 && defKingSq >= 0 && move.from != defKingSq) {
                children[i].numbers.dn = 2;
            }
        } else if (defKingSq >= 0) {
            children[i].numbers.pn = attackInitialPn(move, kingRow, kingCol, prevMove, prevWasNonKing);
        }
    }
}

TsumeProofNumberSearch::Tally TsumeProofNumberSearch::searchChildren(
    std::uint64_t key, int depth, bool attack, Numbers limit,
    const std::vector<shogi::Move>& moves, std::vector<Child>& children)
{
    m_table.onPath().push(key, depth);
    Tally current;
    while (true) {
        current = tally(children, attack);
        const Numbers numbers = current.numbers;
        if (numbers.pn == 0 || numbers.dn == 0 || numbers.pn >= limit.pn || numbers.dn >= limit.dn) break;

        const std::uint32_t untilSecond = current.second >= TsumeProof::kInfinite
            ? TsumeProof::kInfinite
            : saturated(std::uint64_t{current.second} + 1 + current.second / 2, TsumeProof::kInfinite);
        Numbers childLimit;
        if (attack) {
            childLimit.pn = std::min(limit.pn, untilSecond);
            childLimit.dn = saturated(std::uint64_t{limit.dn} - numbers.dn + current.bestNumbers.dn, TsumeProof::kInfinite);
        } else {
            childLimit.pn = saturated(std::uint64_t{limit.pn} - numbers.pn + current.bestNumbers.pn, TsumeProof::kInfinite);
            childLimit.dn = std::min(limit.dn, untilSecond);
        }
        const shogi::Move move = moves[current.best];
        shogi::MoveUndo undo;
        m_position.make_move(move, undo);
        const Visit child = visit(childLimit, depth + 1, children[current.best].site, move);
        m_position.unmake_move(move, undo);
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

bool TsumeProofNumberSearch::judgeAfterLastCheck(Child& child)
{
    const bool noLegal = !m_position.has_legal_move();
    if (noLegal && m_position.is_in_check(m_position.side_to_move())) {
        child.numbers = {0, TsumeProof::kInfinite};
        child.length = 0;
        child.proofHand = withDefenderLimits(Hand{}, child.site.hand);
        storeProof(child.site, child.proofHand, 0);
        return true;
    }
    child.numbers = {TsumeProof::kInfinite, 0};
    child.disproof.limited = !noLegal;
    child.disproofHand = child.site.hand;
    return false;
}

bool TsumeProofNumberSearch::concluded(std::uint64_t key, const Site& site, int remaining, Visit& result) const
{
    if (const Proof* proof = m_table.findProof(site, remaining)) {
        result.numbers = {0, TsumeProof::kInfinite};
        result.length = proof->length;
        result.proofHand = proof->hand;
        return true;
    }
    if (const TsumeProof::Refutation* ref = m_table.findRefutation(site, remaining)) {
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

bool TsumeProofNumberSearch::lookUp(Child& child, bool childAttacks, int childDepth) const
{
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
    if (const Numbers* estimate = m_table.findEstimate(child.key, estimateDepth(childDepth))) {
        child.numbers = *estimate;
        if (estimate->pn == 0) child.length = TsumeProof::kAssumedLength;
        return true;
    }
    return false;
}

TsumeProofNumberSearch::Tally TsumeProofNumberSearch::tally(const std::vector<Child>& children, bool attack) const
{
    Tally result;
    result.second = TsumeProof::kInfinite + 1;
    std::uint64_t sumPn = 0;
    std::uint64_t sumDn = 0;
    std::uint32_t minPn = TsumeProof::kInfinite;
    std::uint32_t minDn = TsumeProof::kInfinite;
    std::uint32_t best = TsumeProof::kInfinite + 1;
    bool anyProven = false;
    bool anyDisproven = false;
    int shortest = 0;
    int longest = 0;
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
        const std::uint32_t value = attack ? numbers.pn : numbers.dn;
        if (value < best) {
            result.second = best;
            best = value;
            result.best = i;
            result.bestNumbers = numbers;
        } else if (value < result.second) {
            result.second = value;
        }
    }
    result.numbers = attack
        ? Numbers{minPn, saturated(sumDn, TsumeProof::kInfinite)}
        : Numbers{saturated(sumPn, TsumeProof::kInfinite), minDn};
    result.length = std::min<int>(TsumeProof::kAssumedLength, 1 + (attack ? shortest : longest));
    return result;
}

TsumeProofNumberSearch::Visit TsumeProofNumberSearch::conclude(std::uint64_t key, const Site& site, int depth,
                                                               bool attack, const Tally& tally, std::uint64_t work)
{
    Visit result;
    result.numbers = tally.numbers;
    if (tally.numbers.pn == 0) {
        if (depth == 0 && !attack) m_rootReply = m_moves[0][tally.longest];
        result.length = tally.length;
        if (tally.length >= TsumeProof::kAssumedLength) {
            result.proofHand = site.hand;
            storeAssumedMate(key, work);
            return result;
        }
        const std::vector<Child>& children = m_children[static_cast<std::size_t>(depth)];
        if (attack) {
            const shogi::Move& move = m_moves[static_cast<std::size_t>(depth)][tally.shortest];
            result.proofHand = children[tally.shortest].proofHand;
            if (move.drop) result.proofHand.add(handKind(move.piece));
            else if (const int captured = m_position.piece_at(move.to); captured != 0) {
                result.proofHand.remove(handKind(shogi::piece_type(captured)));
            }
        } else {
            for (const Child& child : children) result.proofHand.raise(child.proofHand);
            result.proofHand = withDefenderLimits(result.proofHand, site.hand);
        }
        storeProof(site, result.proofHand, tally.length);
        return result;
    }
    if (tally.numbers.dn != 0) {
        m_table.storeEstimate(key, estimateDepth(depth), tally.numbers);
        return result;
    }
    if (depth == 0 && !attack) m_rootReply = m_moves[0][tally.refuter];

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
        result.disproofHand = attack
            ? computeAttackNodeDisproofHand(site, depth)
            : computeDefenseDisproofHand(site, depth, tally);
        storeRefutation(site, result.disproofHand, limited, remaining, work);
        return result;
    }
    if (!above.incomplete) m_table.rememberPathDisproof(key, above, limited ? remaining : TsumeProof::kUnlimited);
    result.disproof.dependencies = above;
    return result;
}

TsumeProofNumberSearch::Site TsumeProofNumberSearch::siteOf(const shogi::Position& position) const
{
    Site site;
    const std::uint64_t board = position.board_key();
    site.board = board == 0 ? 1 : board;
    for (int kind = 0; kind < Hand::kKinds; ++kind) {
        site.hand.set(kind, position.hand_count(m_attacker, handPiece(kind)));
    }
    return site;
}

TsumeProofNumberSearch::Site TsumeProofNumberSearch::siteAfter(const Site& site, const shogi::Move& move,
                                                               int captured, bool attack) const
{
    Site next = site;
    const std::uint64_t board = m_position.board_key();
    next.board = board == 0 ? 1 : board;
    if (attack) {
        if (move.drop) next.hand.remove(handKind(move.piece));
        else if (captured != 0) next.hand.add(handKind(shogi::piece_type(captured)));
    }
    return next;
}

int TsumeProofNumberSearch::provenLength(const shogi::Position& position) const
{
    const Proof* proof = m_table.findProof(siteOf(position), TsumeProof::kUnlimited);
    return proof ? proof->length : TsumeProof::kNoLength;
}

TsumeProofNumberSearch::Hand TsumeProofNumberSearch::withDefenderLimits(Hand proofHand, Hand attackerHand) const
{
    const shogi::Color defender = shogi::opposite(m_attacker);
    for (int kind = 0; kind < Hand::kKinds; ++kind) {
        if (m_position.hand_count(defender, handPiece(kind)) == 0 && attackerHand.count(kind) > proofHand.count(kind)) {
            proofHand.set(kind, attackerHand.count(kind));
        }
    }
    return proofHand;
}

void TsumeProofNumberSearch::storeProof(const Site& site, Hand proofHand, int length)
{
    if (!m_table.storeProof(site, proofHand, length)) m_aborted = true;
}

void TsumeProofNumberSearch::storeAssumedMate(std::uint64_t key, std::uint64_t work)
{
    if (!m_table.storeAssumedMate(key, work)) m_aborted = true;
}

void TsumeProofNumberSearch::storeRefutation(const Site& site, Hand disproofHand, bool limited,
                                             int remaining, std::uint64_t work)
{
    if (!m_table.storeRefutation(site, disproofHand, limited, remaining, work)) m_aborted = true;
}
