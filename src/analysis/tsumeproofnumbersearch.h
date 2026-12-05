#ifndef TSUMEPROOFNUMBERSEARCH_H
#define TSUMEPROOFNUMBERSEARCH_H

/// @file tsumeproofnumbersearch.h
/// @brief 証明数探索（df-pn）による、王手の連続で詰むか・詰まないかの判定

#include "position.h"
#include "tsumeprooftable.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @brief 王手の連続で詰むか・詰まないかを、証明数探索（df-pn）で調べる
 *
 * 深さを延ばしながら全部の手を調べる探索（shogi::TsumeSearch）は、長手数の局面を判定時間内に調べきれない。
 * この探索は結論に近い手から調べるので、長手数の詰み・不詰を短い時間で確かめられる。
 * 置換表・証明駒表・世代管理見積もり表・経路不詰表は TsumeProof::ProofTable へ分離し、
 * 同一インスタンスでの複数回 solve() でも作業表バッファを再利用できる。
 *
 * 1つのインスタンスを同時に複数のスレッドから使わない。
 */
class TsumeProofNumberSearch
{
public:
    enum class Status {
        NoMate,     ///< 何手かけても詰まない
        Mate,       ///< 詰む（Result::plies 手以内）
        TooLong,    ///< 指定の手数以内には詰まない（それより長い詰みがあるかは分からない）
        Unknown,    ///< 時間・記憶域の上限までに分からなかった
        Cancelled,  ///< 止められた
    };

    struct Result {
        Status status = Status::Unknown;
        int plies = 0;              ///< Mate: 証明した手順の長さ（この手数以内に詰む）
        /// Mate: plies が最短の手数（攻め方が最も短く詰ませ、玉方が最も長く粘ったとき）で、move がその手だと確かめた
        bool exact = false;
        /// Mate: 攻め方の手番の局面は詰ませる手、玉方の手番の局面は長く粘る応手。
        /// NoMate・TooLong: 玉方の手番の局面は詰みを防ぐ応手（攻め方の手番の局面は無効な手）
        shogi::Move move{};
        /// solveLine() の Mate で exact のとき: 詰みまでの手順（plies 手）。たどりきれなければ空
        std::vector<shogi::Move> line;
        /// 調べた局面の数（攻め方の最後の王手の後で、詰んでいるかどうかだけを見た局面は数えない）
        std::uint64_t nodes = 0;
        /// 局面ごとの結論の表が一杯になって捨てた結論の数（結論には影響しない。調べ直した分だけ時間がかかる）
        std::uint64_t discardedVerdicts = 0;
    };

    /// 表の大きさの上限。既定は実際の判定に使う大きさ。試験では小さくして、一杯になったときの動きを確かめる
    struct TableLimits {
        /// 局面ごとの結論（不詰）の表の番地の数（2のべき乗に切り下げ、64 より小さければ 64。7割まで使い、
        /// 一杯になったら半分ほど捨てる）
        std::size_t verdictSlots = std::size_t{1} << 20;
    };

    TsumeProofNumberSearch() = default;
    explicit TsumeProofNumberSearch(TableLimits limits);

    /// 手数を限らない
    static constexpr int kNoPlyLimit = -1;

    /// position から attacker が王手を続けて、maxPlies 手以内に詰ませられるかを調べる（kNoPlyLimit なら手数を限らない）。
    /// position は攻め方の手番か、王手のかかった玉方の手番。timeLimitMs が 0 なら時間で打ち切らない。
    /// stop か alsoStop（省略可）が true になったら Cancelled で戻る。
    Result solve(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                 const std::atomic_bool& stop, const std::atomic_bool* alsoStop = nullptr);

    /// solve() と同じに調べ、最短の手数を確かめられた詰みには、詰みまでの手順 Result::line も求める
    /// （攻め方は最短で詰ませる手、玉方はいちばん長く粘る応手。判定時間は solve() と合わせた全体の時間）
    Result solveLine(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                     const std::atomic_bool& stop, const std::atomic_bool* alsoStop = nullptr);

private:
    using Numbers = TsumeProof::Numbers;
    using Hand = TsumeProof::Hand;
    using Site = TsumeProof::Site;
    using Proof = TsumeProof::Proof;
    using Verdict = TsumeProof::Verdict;
    using Dependencies = TsumeProof::Dependencies;
    using Disproof = TsumeProof::Disproof;

    /// 玉方の合駒の、見積もり（反証数）の初期値の重み。攻め方に渡して困らない安い駒（歩）から調べる
    static constexpr std::uint32_t kDropWeight = 4;
    /// 攻め方の最後の王手がこの数以上ある局面は、余裕（反証数のしきい値）が無くても、その場で全部の王手を確かめる
    static constexpr std::size_t kEagerLastChecks = 8;
    /// 手数を限らない探索に使う時間（判定時間をこの数で割った長さ。ただし kUnlimitedMinMs 以上かつ全体の半分以下）
    static constexpr int kUnlimitedShare = 4;
    static constexpr int kUnlimitedMinMs = 100;

    struct Visit {
        Numbers numbers;
        int length = 0;              ///< 詰み（pn == 0）: 証明した手順の長さ
        Hand proofHand;              ///< 詰み（pn == 0）: その証明に要る攻め方の持ち駒
        Hand disproofHand;           ///< 不詰（dn == 0）: 不詰が保たれる攻め方の持ち駒上限（反証駒）
        Disproof disproof;           ///< 不詰（dn == 0）が頼っているもの
    };

    struct Child {
        std::uint64_t key = 0;
        Site site;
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

    Result search(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                  const std::atomic_bool& stop, const std::atomic_bool* alsoStop, bool wantLine);
    Result run(int maxPlies, std::chrono::steady_clock::time_point deadline);
    Settled settle(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    Settled settleAttack(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    Settled settleDefense(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    bool findMatingMove(int plies, shogi::Move& move);
    void followLine(Result& result, std::chrono::steady_clock::time_point deadline);

    Visit visit(Numbers limit, int depth, const Site& site, shogi::Move prevMove);
    void prepareChildren(const Site& site, int depth, bool attack, bool lastCheck, shogi::Move prevMove,
                         const std::vector<shogi::Move>& moves, std::vector<Child>& children);
    Tally searchChildren(std::uint64_t key, int depth, bool attack, Numbers limit,
                         const std::vector<shogi::Move>& moves, std::vector<Child>& children);
    bool judgeAfterLastCheck(Child& child);
    Tally tally(const std::vector<Child>& children, bool attack) const;
    bool lookUp(Child& child, bool childAttacks, int childDepth) const;
    bool concluded(std::uint64_t key, const Site& site, int remaining, Visit& result) const;
    Visit conclude(std::uint64_t key, const Site& site, int depth, bool attack, const Tally& tally, std::uint64_t work);
    Hand computeAttackLeafDisproofHand(const Site& site) const;
    Hand computeAttackNodeDisproofHand(const Site& site, int depth) const;
    Hand computeDefenseDisproofHand(const Site& site, int depth, const Tally& tally) const;
    std::uint32_t attackInitialPn(const shogi::Move& move, int kingRow, int kingCol,
                                  const shogi::Move& prevMove, bool prevWasNonKing) const;
    int totalHandCount(int kind) const;
    int estimateDepth(int depth) const { return m_maxPlies == TsumeProof::kUnlimited ? 0 : depth; }

    Site siteOf(const shogi::Position& position) const;
    Site siteAfter(const Site& site, const shogi::Move& move, int captured, bool attack) const;
    int provenLength(const shogi::Position& position) const;
    Hand withDefenderLimits(Hand proofHand, Hand attackerHand) const;
    void storeProof(const Site& site, Hand proofHand, int length);
    void storeAssumedMate(std::uint64_t key, std::uint64_t work);
    void storeRefutation(const Site& site, Hand disproofHand, bool limited, int remaining, std::uint64_t work);
    void checkLimits();
    int remainingAt(int depth) const { return m_maxPlies - depth; }

    shogi::Position m_position;
    shogi::Color m_attacker = shogi::Color::Black;
    int m_maxPlies = TsumeProof::kUnlimited;
    TsumeProof::ProofTable m_table;
    std::vector<std::vector<shogi::Move>> m_moves;
    std::vector<std::vector<Child>> m_children;
    std::uint64_t m_nodes = 0;
    bool m_aborted = false;
    bool m_cancelled = false;
    shogi::Move m_rootReply{};
    std::chrono::steady_clock::time_point m_deadline;
    const std::atomic_bool* m_stop = nullptr;
    const std::atomic_bool* m_alsoStop = nullptr;
};

#endif // TSUMEPROOFNUMBERSEARCH_H
