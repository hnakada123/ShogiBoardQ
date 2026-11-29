/// @file tsumeproofnumbersearch.cpp
/// @brief 証明数探索（df-pn）による、王手の連続で詰むか・詰まないかの判定

#include "tsumeproofnumbersearch.h"

#include <algorithm>
#include <cstddef>

namespace {

/// 表の鍵（0 は空きの印なので使わない）
std::uint64_t keyOf(const shogi::Position& position)
{
    const std::uint64_t key = position.position_key();
    return key == 0 ? 1 : key;
}

/// 結論の出ていない見積もりを覚える鍵。深さを混ぜるので、別の深さから見た同じ局面の見積もりは見えない
/// （手順が輪になる局面で、見積もりどうしが互いを数え合って際限なく増えるのを防ぐ。残りの手数も深さで決まる）
std::uint64_t estimateKey(std::uint64_t key, int depth)
{
    const std::uint64_t mixed = key ^ ((static_cast<std::uint64_t>(depth) + 1) * 0x9E3779B97F4A7C15ULL);
    return mixed == 0 ? 1 : mixed;
}

std::uint32_t saturated(std::uint64_t value, std::uint32_t infinite)
{
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(value, infinite));
}

/// 盤の鍵に使う乱数（駒 × マス。駒は -14〜14 の符号つきの番号）と、手番の乱数
struct BoardRandoms {
    static constexpr int kPieces = 29;
    std::array<std::array<std::uint64_t, shogi::kSquareCount>, kPieces> pieces{};
    std::uint64_t whiteToMove = 0;

    BoardRandoms()
    {
        // splitmix64（決まった種から作る。実行のたびに同じ値）
        std::uint64_t state = 0x5DEECE66D2B79F01ULL;
        const auto next = [&state]() {
            std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        };
        for (auto& squares : pieces) {
            for (std::uint64_t& value : squares) value = next();
        }
        whiteToMove = next();
    }
    std::uint64_t of(int piece, int square) const
    {
        return pieces[static_cast<std::size_t>(piece + 14)][static_cast<std::size_t>(square)];
    }
};

const BoardRandoms& boardRandoms()
{
    static const BoardRandoms randoms;
    return randoms;
}

/// 持ち駒の種類の番号（歩 0 〜 飛 6）。成駒は元の駒
int handKind(shogi::PieceType type)
{
    return static_cast<int>(shogi::unpromote(type)) - 1;
}

shogi::PieceType handPiece(int kind)
{
    return static_cast<shogi::PieceType>(kind + 1);
}

} // namespace

void TsumeProofNumberSearch::Hand::raise(Hand other)
{
    for (int kind = 0; kind < kKinds; ++kind) {
        if (other.count(kind) > count(kind)) set(kind, other.count(kind));
    }
}

void TsumeProofNumberSearch::Dependencies::add(std::uint64_t key, int depth)
{
    shallowest = std::min(shallowest, depth);
    for (int i = 0; i < count; ++i) {
        if (keys[static_cast<std::size_t>(i)] == key) return;
    }
    if (count >= kMaxDependencies) {
        incomplete = true;
        return;
    }
    keys[static_cast<std::size_t>(count++)] = key;
}

void TsumeProofNumberSearch::Dependencies::merge(const Dependencies& other)
{
    incomplete |= other.incomplete;
    const int otherShallowest = other.shallowest;
    for (int i = 0; i < other.count; ++i) add(other.keys[static_cast<std::size_t>(i)], otherShallowest);
    shallowest = std::min(shallowest, otherShallowest);
}

TsumeProofNumberSearch::TsumeProofNumberSearch(TableLimits limits)
{
    // 表の番地の数は2のべき乗（番地を下位のビットで決める）
    std::size_t slots = kMinSlots;
    while (slots * 2 <= limits.verdictSlots) slots *= 2;
    m_verdictSlots = slots;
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
    m_verdicts.reset(std::min(kInitialSlots, m_verdictSlots));
    m_discardedVerdicts = 0;
    m_proofHeads.reset(kInitialSlots);
    m_proofs.clear();
    m_estimates.reset(kInitialSlots);
    // 深さごとの作業領域は、再帰の途中で場所が変わらないよう先に全部用意する
    m_moves.resize(static_cast<std::size_t>(kMaxDepth) + 1);
    m_children.resize(static_cast<std::size_t>(kMaxDepth) + 1);
    m_nodes = 0;

    const Clock::time_point start = Clock::now();
    const Clock::time_point deadline = timeLimitMs > 0 ? start + std::chrono::milliseconds(timeLimitMs)
                                                       : Clock::time_point::max();
    const bool bounded = maxPlies >= 0 && maxPlies <= kMaxDepth;

    Result result;
    if (bounded && maxPlies == 0) {
        // 手数が残っていない: 今の局面が詰んでいるかだけ
        result = run(0, deadline);
    } else {
        // 1) 手数を限らずに調べる（何手かけても詰まないことは、こちらが早く分かる）。
        //    手数を限るときは、判定時間の一部だけを使う
        Clock::time_point firstDeadline = deadline;
        if (bounded && timeLimitMs > 0) {
            const int share = std::max(timeLimitMs / kUnlimitedShare, kUnlimitedMinMs);
            firstDeadline = std::min(deadline, start + std::chrono::milliseconds(share));
        }
        result = run(kUnlimited, firstDeadline);
        const bool tooLongProof = result.status == Status::Mate && maxPlies >= 0 && result.plies > maxPlies;
        if (bounded && (tooLongProof || result.status == Status::Unknown)) {
            // 2) 指定の手数以内に詰むかを調べる。ここまでの詰み・不詰の結論は引き継ぐ
            result = run(maxPlies, deadline);
        } else if (tooLongProof) {
            // 深さの上限より長い手数の指定: 証明した手順がそれより長ければ、指定の手数で詰むかは分からない
            result = Result{};
        } else if (result.status == Status::Unknown && !m_aborted) {
            // 手数を限らない（か、深さの上限より長い手数の）指定で、時間は残っているのに結論が出なかった:
            // 深さの上限で詰みと仮定した局面に頼った。深さの上限までの手数で調べ直す（仮定は使わない）。
            // そこまでに詰まないと分かっても、それより長い詰みがあるかは分からない
            result = run(kMaxDepth, deadline);
            if (result.status == Status::TooLong) result = Result{};
        }
    }
    if (result.status == Status::Mate) {
        // 3) 最短の手数と、最初の手を確かめる
        const Settled settled = settle(result.plies, result.move, deadline);
        if (settled == Settled::Cancelled) result.status = Status::Cancelled;
        result.exact = settled == Settled::Exact;
        // 4) 詰みまでの手順をたどる
        if (wantLine && result.exact) followLine(result, deadline);
    }
    result.nodes = m_nodes;
    result.discardedVerdicts = m_discardedVerdicts;
    return result;
}

TsumeProofNumberSearch::Result TsumeProofNumberSearch::run(int maxPlies, std::chrono::steady_clock::time_point deadline)
{
    m_maxPlies = maxPlies;
    m_deadline = deadline;
    // 見積もりと、手順に頼る不詰の覚えは、根と手数の上限ごとのもの
    m_estimates.clear();
    m_onPath.clear();
    m_pathDisproofs.clear();
    m_pathDisproofMarks.assign(kPathDisproofMarkBits / 64, 0);
    m_aborted = false;
    m_cancelled = false;
    m_rootReply = shogi::Move{};

    Result result;
    checkLimits();
    const Visit root = m_aborted ? Visit{} : visit({kInfinite, kInfinite}, 0, siteOf(m_position));
    if (m_cancelled) {
        result.status = Status::Cancelled;
    } else if (m_aborted) {
        result.status = Status::Unknown;
    } else if (root.numbers.dn == 0 && root.disproof.dependencies.none()) {
        // 根より上に手順は無いので、根の不詰は手順に頼らない（頼っていたら結論にしない）
        result.status = root.disproof.limited ? Status::TooLong : Status::NoMate;
        result.move = m_rootReply;
        if (!result.move.is_valid() && m_position.side_to_move() != m_attacker) {
            // 手数が残っていない玉方の手番: どの応手でも詰みを防げる
            std::vector<shogi::Move> replies;
            m_position.generate_legal_moves(replies);
            if (!replies.empty()) result.move = replies.front();
        }
    } else if (root.numbers.pn == 0 && root.length < kAssumedLength) {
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
    // 2手短い手数では詰まないことを確かめる。詰んだら、その手数からやり直す（手数は減るだけなので終わる）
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
        plies = 0;      // もう詰んでいる
        return Settled::Exact;
    }
    // 応手ごとの、証明した手順の長さ（どの応手の後も詰みを証明してある）
    std::vector<int> lengths;
    for (const shogi::Move& reply : replies) {
        shogi::MoveUndo undo;
        m_position.make_move(reply, undo);
        const int length = provenLength(m_position);
        m_position.unmake_move(reply, undo);
        if (length == kNoLength) return Settled::Unverified;
        lengths.push_back(length);
    }
    // 手順がいちばん長い応手を選び、その後の局面がそれより短くは詰まないことを確かめる。
    // 短く詰んだら、その応手の長さを直して選び直す（長さは減るだけなので終わる）
    while (true) {
        const std::size_t longest = static_cast<std::size_t>(
            std::max_element(lengths.begin(), lengths.end()) - lengths.begin());
        move = replies[longest];
        plies = 1 + lengths[longest];
        if (lengths[longest] <= 1) return Settled::Exact;   // どの応手にも次の1手で詰む
        shogi::MoveUndo undo;
        m_position.make_move(replies[longest], undo);
        const Result shorter = run(lengths[longest] - 2, deadline);
        m_position.unmake_move(replies[longest], undo);
        if (shorter.status == Status::TooLong || shorter.status == Status::NoMate) return Settled::Exact;
        if (shorter.status == Status::Cancelled) return Settled::Cancelled;
        if (shorter.status != Status::Mate) return Settled::Unverified;     // 時間切れなど
        lengths[longest] = shorter.plies;
    }
}

bool TsumeProofNumberSearch::findMatingMove(int plies, shogi::Move& move)
{
    std::vector<shogi::Move> checks;
    m_position.generate_checking_moves(checks);
    int shortest = plies;   // 後の局面の手数は plies - 1 以下
    bool found = false;
    for (const shogi::Move& check : checks) {
        shogi::MoveUndo undo;
        m_position.make_move(check, undo);
        const int length = provenLength(m_position);
        m_position.unmake_move(check, undo);
        if (length >= shortest) continue;      // 証明していない（kNoLength）ものも含む
        shortest = length;
        move = check;
        found = true;
    }
    return found;
}

void TsumeProofNumberSearch::followLine(Result& result, std::chrono::steady_clock::time_point deadline)
{
    // 攻め方の手番の局面は、最短の手数を確かめてあるので、証明してある手を指すだけ。
    // 玉方の手番の局面は、いちばん長く粘る応手を確かめる（残りの手数ちょうどのはず）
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

TsumeProofNumberSearch::Visit TsumeProofNumberSearch::visit(Numbers limit, int depth, const Site& site)
{
    const std::uint64_t startNodes = m_nodes;
    ++m_nodes;
    if ((m_nodes & 1023) == 0) checkLimits();
    if (m_aborted) return {};

    const bool attack = m_position.side_to_move() == m_attacker;
    const int remaining = remainingAt(depth);
    Visit outOfPlies;
    outOfPlies.numbers = {kInfinite, 0};
    outOfPlies.disproof.limited = true;
    // 手数の上限: 攻め方はもう指せない
    if (attack && remaining <= 0) return outOfPlies;

    const std::uint64_t key = keyOf(m_position);
    // 親が子の値を引いた後に、別の手順からこの局面の結論が出ていることがある（根は応手を決めるので調べる）
    Visit known;
    if (depth > 0 && concluded(key, site, remaining, known)) return known;

    std::vector<shogi::Move>& moves = m_moves[static_cast<std::size_t>(depth)];
    if (attack) m_position.generate_checking_moves(moves);
    else m_position.generate_legal_moves(moves);

    if (moves.empty()) {
        // 攻め方に王手が無ければ不詰。玉方に指す手が無ければ（王手がかかっていれば）詰み
        Visit leaf;
        if (!attack && m_position.is_in_check(m_position.side_to_move())) {
            leaf.numbers = {0, kInfinite};
            leaf.proofHand = withDefenderLimits(Hand{}, site.hand);
            storeProof(site, leaf.proofHand, 0);
        } else {
            storeRefutation(key, false, remaining, 1);
            leaf.numbers = {kInfinite, 0};
        }
        return leaf;
    }
    if (remaining <= 0) {
        // 手数の上限: 玉方に応手があり、攻め方の手数は残っていない
        storeRefutation(key, true, 0, 1);
        return outOfPlies;
    }
    if (depth >= kMaxDepth) {
        // これより深くは調べない。詰みと仮定する（この深さの見積もりとして覚え、手数は「分からない」にする）
        storeEstimate(key, depth, {0, kInfinite});
        Visit assumed;
        assumed.numbers = {0, kInfinite};
        assumed.length = kAssumedLength;
        return assumed;
    }

    std::vector<Child>& children = m_children[static_cast<std::size_t>(depth)];
    children.assign(moves.size(), Child{});
    // 攻め方の最後の王手（玉方が応じた後は、もう指せない）: 王手の後の局面は、いま詰んでいるかどうかだけで決まる。
    // 手数つきの探索はこの局面がいちばん多いので、1つずつ訪ねて表を引く代わりに、ここで確かめる
    const bool lastCheck = attack && remaining <= 2;
    if (lastCheck && moves.size() < kEagerLastChecks && moves.size() >= limit.dn) {
        // 王手が少なく、全部を確かめる余裕が無い: 王手の数を反証数の見積もりにして戻る（上の玉方の局面が、
        // 王手の少ない応手から調べられる）。王手が多い局面は、見積もりが大きくなって上の局面の間の行き来が
        // 増えるだけなので、余裕が無くてもここで確かめる
        const Numbers estimate{1, static_cast<std::uint32_t>(moves.size())};
        storeEstimate(key, depth, estimate);
        Visit unresolved;
        unresolved.numbers = estimate;
        return unresolved;
    }
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const shogi::Move& move = moves[i];
        const int moved = move.drop ? 0 : m_position.piece_at(move.from);
        const int captured = m_position.piece_at(move.to);
        shogi::MoveUndo undo;
        m_position.make_move(move, undo);
        children[i].key = keyOf(m_position);
        children[i].site = siteAfter(site, move, moved, captured, m_position.piece_at(move.to), attack);
        const bool mated = lastCheck && judgeAfterLastCheck(children[i]);
        m_position.unmake_move(move, undo);
        if (mated) break;       // 詰む王手が1つあればよい（残りの王手は調べない）
        if (lastCheck) continue;
        if (!lookUp(children[i], !attack, depth + 1) && !attack && move.drop) {
            // 初めて見る合駒は、攻め方に渡して困らない安い駒から調べる（見積もりの初期値を変えるだけで、結論は変わらない）
            children[i].numbers.dn = 1 + kDropWeight * static_cast<std::uint32_t>(handKind(move.piece));
        }
    }

    m_onPath.push(key, depth);
    Tally current;
    while (true) {
        current = tally(children, attack);
        const Numbers numbers = current.numbers;
        if (numbers.pn == 0 || numbers.dn == 0 || numbers.pn >= limit.pn || numbers.dn >= limit.dn) break;

        // いちばん有望な子を、2番目の子より悪くなるか、この局面のしきい値を超えるまで調べる。
        // 2番目の値をわずかに超えただけで戻ると、子の間の行き来で同じ局面を何度も調べ直すので、余裕を持たせる
        const std::uint32_t untilSecond = current.second >= kInfinite
            ? kInfinite : saturated(std::uint64_t{current.second} + 1 + current.second / 4, kInfinite);
        Numbers childLimit;
        if (attack) {
            childLimit.pn = std::min(limit.pn, untilSecond);
            childLimit.dn = saturated(std::uint64_t{limit.dn} - numbers.dn + current.bestNumbers.dn, kInfinite);
        } else {
            childLimit.pn = saturated(std::uint64_t{limit.pn} - numbers.pn + current.bestNumbers.pn, kInfinite);
            childLimit.dn = std::min(limit.dn, untilSecond);
        }
        const shogi::Move move = moves[current.best];
        shogi::MoveUndo undo;
        m_position.make_move(move, undo);
        const Visit child = visit(childLimit, depth + 1, children[current.best].site);
        m_position.unmake_move(move, undo);
        if (m_aborted) break;
        Child& visited = children[current.best];
        visited.numbers = child.numbers;
        visited.length = child.length;
        visited.proofHand = child.proofHand;
        visited.disproof = child.disproof;
    }
    m_onPath.pop(key);
    if (m_aborted) return {};
    return conclude(key, site, depth, attack, current, m_nodes - startNodes);
}

bool TsumeProofNumberSearch::judgeAfterLastCheck(Child& child)
{
    m_position.generate_legal_moves(m_replies);
    if (m_replies.empty() && m_position.is_in_check(m_position.side_to_move())) {
        child.numbers = {0, kInfinite};
        child.length = 0;
        child.proofHand = withDefenderLimits(Hand{}, child.site.hand);
        storeProof(child.site, child.proofHand, 0);
        return true;
    }
    // 応手があれば、攻め方の手数が足りない（手数の上限に頼る不詰。局面ごとの結論としては覚えない）
    child.numbers = {kInfinite, 0};
    child.disproof.limited = !m_replies.empty();
    return false;
}

bool TsumeProofNumberSearch::concluded(std::uint64_t key, const Site& site, int remaining, Visit& result) const
{
    // どの手順から来ても成り立つ結論（詰みは残りの手数に収まるもの、不詰は残りの手数まで確かめたもの）。
    // 詰みは、盤が同じで攻め方の持ち駒が証明駒以上なら使える
    if (const Proof* proof = findProof(site, remaining)) {
        result.numbers = {0, kInfinite};
        result.length = proof->length;
        result.proofHand = proof->hand;
        return true;
    }
    const Verdict* verdict = m_verdicts.find(key);
    if (!verdict) return false;
    if (verdict->assumedMate && m_maxPlies == kUnlimited) {
        result.numbers = {0, kInfinite};
        result.length = kAssumedLength;
        result.proofHand = site.hand;
        return true;
    }
    const bool always = verdict->refuted == kRefutedAlways;
    if (always || (verdict->refuted != 0 && static_cast<int>(verdict->refuted) > remaining)) {
        result.numbers = {kInfinite, 0};
        result.disproof.limited = !always;
        return true;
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
        child.disproof = known.disproof;
        return true;
    }
    child.numbers = {kInfinite, 0};
    if (childAttacks && remaining <= 0) {
        child.disproof.limited = true;      // 手数の上限: 攻め方はもう指せない
        return true;
    }
    // 手順の途中の局面に戻る手は、詰みに役立たない（局面の繰り返し）
    if (const int* onPath = m_onPath.find(child.key)) {
        child.disproof.dependencies.add(child.key, *onPath);
        return true;
    }
    if (recall(child.key, remaining, child.disproof)) return true;
    child.numbers = {};
    if (const Numbers* estimate = m_estimates.find(estimateKey(child.key, childDepth))) {
        child.numbers = *estimate;
        if (estimate->pn == 0) child.length = kAssumedLength;   // 深さの上限で詰みと仮定した局面
        return true;
    }
    return false;
}

TsumeProofNumberSearch::Tally TsumeProofNumberSearch::tally(const std::vector<Child>& children, bool attack) const
{
    Tally result;
    result.second = kInfinite + 1;
    std::uint64_t sumPn = 0;
    std::uint64_t sumDn = 0;
    std::uint32_t minPn = kInfinite;
    std::uint32_t minDn = kInfinite;
    std::uint32_t best = kInfinite + 1;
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
                // 攻め方の手番の不詰は、全部の王手の不詰に頼る
                result.disproof.dependencies.merge(disproof.dependencies);
                result.disproof.limited |= disproof.limited;
            } else {
                // 玉方の手番の不詰は、1つの応手の不詰に頼る。
                // 手順に頼らないもの、手数の上限に頼らないもの、浅い局面に頼らないものの順に選ぶ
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
    // 攻め方は1つの王手で詰めばよく、不詰には全部の王手の不詰が要る。玉方はその逆
    result.numbers = attack ? Numbers{minPn, saturated(sumDn, kInfinite)} : Numbers{saturated(sumPn, kInfinite), minDn};
    // 詰みの手順の長さ: 攻め方はいちばん短い手、玉方はいちばん長い応手
    result.length = std::min<int>(kAssumedLength, 1 + (attack ? shortest : longest));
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
        if (tally.length >= kAssumedLength) {
            // 深さの上限で詰みと仮定した局面に頼っている。ほかの局面には使い回さない
            result.proofHand = site.hand;
            storeAssumedMate(key, work);
            return result;
        }
        const std::vector<Child>& children = m_children[static_cast<std::size_t>(depth)];
        if (attack) {
            // 詰む手を指せて、その後の局面の証明駒が残ればよい: 打つ駒は足し、取って増える駒は引く
            const shogi::Move& move = m_moves[static_cast<std::size_t>(depth)][tally.shortest];
            result.proofHand = children[tally.shortest].proofHand;
            if (move.drop) result.proofHand.add(handKind(move.piece));
            else if (const int captured = m_position.piece_at(move.to); captured != 0) {
                result.proofHand.remove(handKind(shogi::piece_type(captured)));
            }
        } else {
            // 全部の応手の後の局面の証明駒が要る
            for (const Child& child : children) result.proofHand.raise(child.proofHand);
            result.proofHand = withDefenderLimits(result.proofHand, site.hand);
        }
        storeProof(site, result.proofHand, tally.length);
        return result;
    }
    if (tally.numbers.dn != 0) {
        storeEstimate(key, depth, tally.numbers);
        return result;
    }
    if (depth == 0 && !attack) m_rootReply = m_moves[0][tally.refuter];

    // この局面へ戻る繰り返しは、この局面より下で閉じている。残るのは、この局面より上の局面に頼る分
    const Dependencies& all = tally.disproof.dependencies;
    Dependencies above;
    bool lost = false;
    for (int i = 0; i < all.count; ++i) {
        const std::uint64_t dependency = all.keys[static_cast<std::size_t>(i)];
        if (dependency == key) continue;
        const int* onPath = m_onPath.find(dependency);
        if (!onPath) lost = true;
        else above.add(dependency, *onPath);
    }
    if (lost) {
        // 頼っている局面は手順の途中にあるはず。無ければ、根まで手順に頼るものとして扱う
        above.incomplete = true;
        above.shallowest = 0;
    } else if (all.incomplete && all.shallowest < depth) {
        // 覚えきれなかった分は、いちばん浅い深さだけが分かる。それがこの局面より上なら、上の局面に頼っている
        above.incomplete = true;
        above.shallowest = std::min(above.shallowest, all.shallowest);
    }
    const bool limited = tally.disproof.limited;
    const int remaining = remainingAt(depth);
    result.disproof.limited = limited;
    if (above.none()) {
        // 頼っている局面がこの局面より上に無ければ、どの手順から来ても不詰
        storeRefutation(key, limited, remaining, work);
        return result;
    }
    if (!above.incomplete) remember(key, above, limited ? remaining : kUnlimited);
    result.disproof.dependencies = above;
    return result;
}

bool TsumeProofNumberSearch::recall(std::uint64_t key, int remaining, Disproof& disproof) const
{
    // 覚えのある局面は少ない。印の無い局面は表を引かない
    const std::size_t mark = static_cast<std::size_t>(key) & (kPathDisproofMarkBits - 1);
    if (((m_pathDisproofMarks[mark >> 6] >> (mark & 63)) & 1) == 0) return false;
    const auto found = m_pathDisproofs.find(key);
    if (found == m_pathDisproofs.end() || found->second.validUpTo < remaining) return false;
    Dependencies current;
    for (int i = 0; i < found->second.dependencies.count; ++i) {
        const std::uint64_t dependency = found->second.dependencies.keys[static_cast<std::size_t>(i)];
        const int* onPath = m_onPath.find(dependency);
        if (!onPath) return false;     // 頼っている局面が今の手順に無い: この覚えは使えない
        current.add(dependency, *onPath);
    }
    disproof.dependencies = current;
    disproof.limited = found->second.validUpTo != kUnlimited;
    return true;
}

void TsumeProofNumberSearch::remember(std::uint64_t key, const Dependencies& dependencies, int validUpTo)
{
    // 覚えは探索を速くするだけなので、増えすぎたら捨てる
    if (m_pathDisproofs.size() >= kMaxPathDisproofs) {
        m_pathDisproofs.clear();
        m_pathDisproofMarks.assign(kPathDisproofMarkBits / 64, 0);
    }
    m_pathDisproofs[key] = {dependencies, validUpTo};
    const std::size_t mark = static_cast<std::size_t>(key) & (kPathDisproofMarkBits - 1);
    m_pathDisproofMarks[mark >> 6] |= std::uint64_t{1} << (mark & 63);
}

TsumeProofNumberSearch::Site TsumeProofNumberSearch::siteOf(const shogi::Position& position) const
{
    const BoardRandoms& randoms = boardRandoms();
    Site site;
    for (int square = 0; square < shogi::kSquareCount; ++square) {
        if (const int piece = position.piece_at(square); piece != 0) site.board ^= randoms.of(piece, square);
    }
    if (position.side_to_move() == shogi::Color::White) site.board ^= randoms.whiteToMove;
    if (site.board == 0) site.board = 1;      // 0 は表の空きの印
    for (int kind = 0; kind < Hand::kKinds; ++kind) {
        site.hand.set(kind, position.hand_count(m_attacker, handPiece(kind)));
    }
    return site;
}

TsumeProofNumberSearch::Site TsumeProofNumberSearch::siteAfter(const Site& site, const shogi::Move& move, int moved,
                                                               int captured, int placed, bool attack) const
{
    const BoardRandoms& randoms = boardRandoms();
    Site next = site;
    next.board ^= randoms.whiteToMove;
    if (moved != 0) next.board ^= randoms.of(moved, move.from);
    if (captured != 0) next.board ^= randoms.of(captured, move.to);
    next.board ^= randoms.of(placed, move.to);
    if (next.board == 0) next.board = 1;
    // 攻め方の持ち駒は、攻め方が打てば減り、取れば増える（玉方の手では変わらない）
    if (attack) {
        if (move.drop) next.hand.remove(handKind(move.piece));
        else if (captured != 0) next.hand.add(handKind(shogi::piece_type(captured)));
    }
    return next;
}

const TsumeProofNumberSearch::Proof* TsumeProofNumberSearch::findProof(const Site& site, int remaining) const
{
    const std::uint32_t* head = m_proofHeads.find(site.board);
    if (!head) return nullptr;
    const Proof* best = nullptr;
    for (std::uint32_t index = *head; index != 0;) {
        const Proof& proof = m_proofs[index - 1];
        if (static_cast<int>(proof.length) <= remaining && site.hand.covers(proof.hand)
            && (!best || proof.length < best->length)) {
            best = &proof;
        }
        index = proof.next;
    }
    return best;
}

int TsumeProofNumberSearch::provenLength(const shogi::Position& position) const
{
    const Proof* proof = findProof(siteOf(position), kUnlimited);
    return proof ? proof->length : kNoLength;
}

TsumeProofNumberSearch::Hand TsumeProofNumberSearch::withDefenderLimits(Hand proofHand, Hand attackerHand) const
{
    // 攻め方の持ち駒がこの証明駒より多い局面では、玉方の持ち駒はその分だけ少ない（指せる手は増えない）。
    // 攻め方の持ち駒が今より少ない種類は、玉方に増える。玉方がいま1枚も持っていない種類が増えると、
    // この証明で調べていない打つ手ができるので、その種類は攻め方が今の枚数を持ち続けることを条件にする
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
    std::uint32_t* head = m_proofHeads.obtain(site.board, kMaxProofSlots);
    if (!head) {
        m_aborted = true;   // 結論を覚えられなければ続けられない
        return;
    }
    const auto value = static_cast<std::uint16_t>(length);
    for (std::uint32_t index = *head; index != 0;) {
        Proof& proof = m_proofs[index - 1];
        // もっと少ない持ち駒で、同じか短い手数の結論がもうある
        if (proofHand.covers(proof.hand) && proof.length <= value) return;
        // 今度の結論のほうが強い（少ない持ち駒で、同じか短い手数）: 置き換える
        if (proof.hand.covers(proofHand) && value <= proof.length) {
            proof.hand = proofHand;
            proof.length = value;
            return;
        }
        index = proof.next;
    }
    if (m_proofs.size() >= kMaxProofs) {
        m_aborted = true;
        return;
    }
    m_proofs.push_back(Proof{proofHand, value, *head});
    *head = static_cast<std::uint32_t>(m_proofs.size());
}

TsumeProofNumberSearch::Verdict* TsumeProofNumberSearch::obtainVerdict(std::uint64_t key)
{
    if (Verdict* verdict = m_verdicts.obtain(key, m_verdictSlots)) return verdict;
    // 一杯: 局面ごとの結論は探索を速くするだけ（捨てても、調べ直せば同じ結論になる）。
    // 調べた局面の数の少ない（調べ直しやすい）結論から、半分ほど捨てる
    std::vector<std::uint32_t> works;
    works.reserve(m_verdicts.size());
    m_verdicts.forEach([&works](const Verdict& verdict) { works.push_back(verdict.work); });
    const auto middle = works.begin() + static_cast<std::ptrdiff_t>(works.size() / 2);
    std::nth_element(works.begin(), middle, works.end());
    const std::uint32_t threshold = works.empty() ? 0 : *middle;
    const std::size_t before = m_verdicts.size();
    m_verdicts.retain([threshold](const Verdict& verdict) { return verdict.work > threshold; });
    m_discardedVerdicts += before - m_verdicts.size();
    Verdict* verdict = m_verdicts.obtain(key, m_verdictSlots);
    if (!verdict) m_aborted = true;
    return verdict;
}

void TsumeProofNumberSearch::storeAssumedMate(std::uint64_t key, std::uint64_t work)
{
    Verdict* verdict = obtainVerdict(key);
    if (!verdict) return;
    verdict->assumedMate = true;
    verdict->work = std::max(verdict->work, saturated(work, kInfinite));
}

void TsumeProofNumberSearch::storeRefutation(std::uint64_t key, bool limited, int remaining, std::uint64_t work)
{
    Verdict* verdict = obtainVerdict(key);
    if (!verdict) return;
    verdict->work = std::max(verdict->work, saturated(work, kInfinite));
    if (!limited) {
        verdict->refuted = kRefutedAlways;
    } else if (verdict->refuted != kRefutedAlways) {
        verdict->refuted = std::max(verdict->refuted, static_cast<std::uint16_t>(std::max(remaining, 0) + 1));
    }
}

void TsumeProofNumberSearch::storeEstimate(std::uint64_t key, int depth, Numbers numbers)
{
    const std::uint64_t slotKey = estimateKey(key, depth);
    Numbers* estimate = m_estimates.obtain(slotKey, kMaxEstimateSlots);
    if (!estimate) {
        // 一杯になったら見積もりを捨てる（探索し直せば同じ値になる）
        m_estimates.clear();
        estimate = m_estimates.obtain(slotKey, kMaxEstimateSlots);
        if (!estimate) {
            m_aborted = true;
            return;
        }
    }
    *estimate = numbers;
}
