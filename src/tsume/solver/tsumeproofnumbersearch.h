#ifndef TSUMEPROOFNUMBERSEARCH_H
#define TSUMEPROOFNUMBERSEARCH_H

/// @file tsumeproofnumbersearch.h
/// @brief 証明数探索（df-pn）による、王手の連続で詰むか・詰まないかの判定

#include "position.h"
#include "tsumeproofshared.h"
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

    /// 攻め手の初期証明数ヒューリスティック変種（並列ポートフォリオ多様化用）
    enum class AttackPnVariant : std::uint8_t {
        Standard = 0, ///< 標準（近接王手・因果鎖・成り/捕獲の均衡）
        NearKing = 1, ///< 玉近接王手を強めに優先
        Tactical = 2, ///< 成り・捕獲王手を強めに優先
        Uniform = 3,  ///< 一様（初期 pn = 1 固定）
    };

    /// 並列 df-pn ワーカー間の共有状態・空間ピグー混雑課金パラメータ
    struct ParallelContext {
        TsumeProof::SharedLemmaHub* lemmaHub = nullptr;
        std::uint16_t workerId = 0;
        std::uint32_t minShareWork = 16;
        std::uint64_t syncIntervalMask = 511;
        std::atomic<int>* sharedBestPlies = nullptr;
        TsumeProof::CongestionTable* congestion = nullptr;
        int pigouDepthLimit = 12;
        std::uint32_t pigouMult = 2;
        std::uint32_t pigouAdd = 4;
    };

    /// 探索動作の拡張設定（既定値で単スレッド最良設定：無防備合駒ペナルティ＋Settle 前世代単調 pn プライア）
    struct SearchOptions {
        /// 複数回の solve() 間で確定済みの Proof / Refutation を保持し再利用する（余詰・一意性検証向け）
        bool keepConclusionsAcrossSolves = false;
        /// Settle（最短確定）の有界→有界反復で前世代見積もりの半減 pn を単調下界プライアとして引き継ぐ
        bool useSettlePrevPnPrior = true;
        /// 玉方の無防備合駒（玉方利き無しの無駄合候補）の反証数初期値へ加算するペナルティ
        /// （dn=2 により「玉逃げ/紐あり歩合(1) < 移動合(2) < 紐なし歩合(3) < 香合(5)」の単調序列を保つ）
        std::uint32_t unguardedDropPenalty = 2;

        // 探索ヒューリスティック多様化パラメータ
        int marginDiv = 2;
        std::uint64_t tieBreakSeed = 0;
        AttackPnVariant attackPnVariant = AttackPnVariant::Standard;

        // 並列 df-pn ワーカー向け共有コンテキスト
        ParallelContext parallel;
    };

    TsumeProofNumberSearch() = default;
    explicit TsumeProofNumberSearch(TableLimits limits);

    void setSearchOptions(const SearchOptions& options) { m_options = options; }
    const SearchOptions& searchOptions() const { return m_options; }

    /// 永続結論表（Proof / Refutation）を明示的に初期化する
    void resetConclusions();

    /// 主手順 pv（完全詰み手順）上の全局面を (盤面, 現攻方持駒, 残手数) として証明表へ数学的健全に事前注入する
    int seedMainLineProofs(const shogi::Position& startPos, shogi::Color attacker,
                           const std::vector<shogi::Move>& pv);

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
    Result run(int maxPlies, std::chrono::steady_clock::time_point deadline, bool fromSettle);
    Settled settle(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    Settled settleAttack(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    Settled settleDefense(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    bool findMatingMove(int plies, shogi::Move& move);
    Settled ensureMatingMove(int plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    void followLine(Result& result, std::chrono::steady_clock::time_point deadline);

    Visit visit(Numbers limit, int depth, const Site& site, shogi::Move prevMove);
    void prepareChildren(const Site& site, int depth, bool attack, bool lastCheck, shogi::Move prevMove,
                         const std::vector<shogi::Move>& moves, std::vector<Child>& children);
    Tally searchChildren(std::uint64_t key, int depth, bool attack, Numbers limit,
                         const std::vector<shogi::Move>& moves, std::vector<Child>& children);
    bool judgeAfterLastCheck(Child& child);
    Tally tally(const std::vector<Child>& children, bool attack, int depth, Numbers limit) const;
    void selectPigouBestChild(const std::vector<Child>& children, bool attack, Numbers limit, Tally& result) const;
    bool lookUp(Child& child, bool childAttacks, int childDepth, bool& prevEstUsed) const;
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
    void storeProof(const Site& site, Hand proofHand, int length, std::uint64_t work);
    void storeAssumedMate(std::uint64_t key, std::uint64_t work);
    void storeRefutation(const Site& site, Hand disproofHand, bool limited, int remaining, std::uint64_t work);
    void publishBestPlies(int plies);
    void checkLimits();
    int remainingAt(int depth) const { return m_maxPlies - depth; }

    SearchOptions m_options;
    shogi::Position m_position;
    shogi::Color m_attacker = shogi::Color::Black;
    int m_maxPlies = TsumeProof::kUnlimited;
    int m_prevRunMaxPlies = -1;
    bool m_usePrevEst = false;
    TsumeProof::ProofTable m_table;
    std::vector<std::vector<shogi::Move>> m_moves;
    std::vector<std::vector<Child>> m_children;
    std::uint64_t m_nodes = 0;
    bool m_aborted = false;
    bool m_cancelled = false;
    bool m_rootBoundTightened = false;
    shogi::Move m_rootReply{};
    std::chrono::steady_clock::time_point m_deadline;
    const std::atomic_bool* m_stop = nullptr;
    const std::atomic_bool* m_alsoStop = nullptr;
    TsumeProof::WorkerSyncState m_syncState;
};

#endif // TSUMEPROOFNUMBERSEARCH_H
