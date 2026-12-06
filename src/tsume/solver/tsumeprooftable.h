#ifndef TSUMEPROOFTABLE_H
#define TSUMEPROOFTABLE_H

/// @file tsumeprooftable.h
/// @brief 証明数探索（df-pn）の置換表・証明駒表・世代管理見積もり表・フラット経路不詰表

#include "tsumegeneratorlimits.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TsumeProof {

inline constexpr std::uint32_t kInfinite = 1000000000U;      ///< 証明数・反証数の無限大
inline constexpr int kMaxDepth = 320;
static_assert(kMaxDepth >= TsumeGeneratorLimits::kMaxTargetMoves + 1,
              "df-pn max depth must cover max target moves");

/// 証明数・反証数の飽和演算（infinite 以上を infinite へ丸める）
inline constexpr std::uint32_t saturated(std::uint64_t value, std::uint32_t infinite = kInfinite) noexcept
{
    return value >= infinite ? infinite : static_cast<std::uint32_t>(value);
}
inline constexpr int kUnlimited = 1 << 20;                   ///< 手数を限らないときの残りの手数
inline constexpr int kNoDepth = 1 << 30;
inline constexpr int kMaxDependencies = 4;
inline constexpr std::uint16_t kNoLength = 0xFFFF;           ///< 詰みを証明していない
inline constexpr std::uint16_t kAssumedLength = 0xFFFE;      ///< 深さの上限で詰みと仮定した（手数は分からない）
inline constexpr std::uint16_t kRefutedAlways = 0xFFFF;      ///< 何手かけても詰まない
inline constexpr std::size_t kInitialSlots = std::size_t{1} << 16;
inline constexpr std::size_t kMinSlots = 64;
inline constexpr std::size_t kMaxProofSlots = std::size_t{1} << 20;       ///< 詰み結論の盤鍵表（16MB）
inline constexpr std::size_t kMaxProofs = std::size_t{1} << 20;           ///< 詰み結論本体（16MB）
inline constexpr std::size_t kInitialEstimateBuckets = std::size_t{1} << 14; ///< 4-way 見積もり表の初期バケット数
inline constexpr std::size_t kMaxEstimateBuckets = std::size_t{1} << 18;     ///< 4-way 見積もり表の最大バケット数（約105万件・20MB）
inline constexpr std::size_t kInitialPathDisproofSlots = std::size_t{1} << 12;
inline constexpr std::size_t kMaxPathDisproofSlots = std::size_t{1} << 19;

/// 証明数（詰みを示すのに要る局面の数の見積もり。0 は詰み）と反証数（不詰を示すのに要る数。0 は不詰）
struct Numbers {
    std::uint32_t pn = 1;
    std::uint32_t dn = 1;
};

/// 攻め方の持ち駒（歩・香・桂・銀・金・角・飛の枚数）。詰みの証明に要る持ち駒（証明駒）にも使う
struct Hand {
    static constexpr int kKinds = 7;
    std::uint64_t counts = 0;         ///< 駒の種類ごとに1バイト（歩が下位）

    int count(int kind) const { return static_cast<int>((counts >> (8 * kind)) & 0x7F); }
    void set(int kind, int count)
    {
        counts = (counts & ~(std::uint64_t{0xFF} << (8 * kind))) | (static_cast<std::uint64_t>(count) << (8 * kind));
    }
    void add(int kind) { counts += std::uint64_t{1} << (8 * kind); }
    /// 1枚減らす（持っていなければそのまま）
    void remove(int kind) { if (count(kind) > 0) counts -= std::uint64_t{1} << (8 * kind); }
    /// どの種類も other 以上持っている
    bool covers(Hand other) const
    {
        // 種類ごとに最上位ビットを立ててから引くと、足りない種類のビットだけが落ちる（隣の種類から借りない）
        constexpr std::uint64_t guard = 0x0080808080808080ULL;
        return (((counts | guard) - other.counts) & guard) == guard;
    }
    /// 種類ごとに、other の枚数に足りなければ増やす
    void raise(Hand other);
};

/// 詰みの結論を引くための局面の見方: 盤（と手番）の鍵と、攻め方の持ち駒
struct Site {
    std::uint64_t board = 0;
    Hand hand;
};

/// 詰みの結論。盤が同じ局面のうち、攻め方の持ち駒が hand 以上のものは length 手以内に詰む
struct Proof {
    Hand hand;                        ///< 証明に要る攻め方の持ち駒（証明駒）
    std::uint16_t length = 0;
    std::uint32_t next = 0;           ///< 同じ盤の次の結論（m_proofs の番号 + 1。0 は終わり）
};

/// 不詰の結論（ホット部・16バイト）。盤が同じ局面のうち、攻め方の持ち駒が hand 以下のものは validUpTo 手以内には詰まない
struct Refutation {
    Hand hand;                        ///< 反証駒（これ以下の持ち駒なら不詰）
    std::uint16_t validUpTo = 0;      ///< kRefutedAlways: 何手でも詰まない。それ以外: validUpTo 手以内不詰
    std::uint32_t next = 0;           ///< 同じ盤の次の結論（m_refutations の番号 + 1。0 は終わり）
};

/// 不詰の結論のコールド部（登録・満杯退避時のみ参照し、findRefutation のキャッシュ効率を保つ）
struct RefutationMeta {
    std::uint64_t board = 0;          ///< 盤（と手番）の鍵（満杯時の退避再構築用）
    std::uint32_t work = 0;           ///< 結論を得るのに調べた局面の数（満杯時の退避判定用）
};

/// 局面の結論のうち、局面ごとに覚えるもの（深さ上限の仮定詰み）
struct Verdict {
    /// 深さの上限で詰みと仮定した局面に頼った詰み（手数は分からない。手数を限らない探索の間だけ使う）
    bool assumedMate = false;
    /// 結論を得るのに調べた局面の数（上限で止める）。表が一杯になったら、少ないもの（調べ直しやすい）から捨てる
    std::uint32_t work = 0;
};

/// 不詰の結論が頼っている、手順の途中の局面（そこへ戻る手を、局面の繰り返しとして不詰に数えた）
struct Dependencies {
    std::array<std::uint64_t, kMaxDependencies> keys{};
    int count = 0;
    bool incomplete = false;     ///< 覚えきれない数の局面に頼っている（keys は一部だけ）
    int shallowest = kNoDepth;   ///< 頼っている局面のうち、いちばん浅い深さ

    bool none() const { return count == 0 && !incomplete; }
    void add(std::uint64_t key, int depth);
    void merge(const Dependencies& other);
};

/// 不詰の結論が頼っているもの
struct Disproof {
    bool limited = false;        ///< 手数の上限に頼っている（残りの手数がそのとき以下の間だけ成り立つ）
    Dependencies dependencies;   ///< 手順の途中の局面に頼っている。空なら、どの手順から来ても成り立つ
};

/// 手順の途中の局面に頼る不詰の覚え
struct PathDisproof {
    Dependencies dependencies;
    int validUpTo = kUnlimited;  ///< 残りの手数がこれ以下なら成り立つ
};

/// マークビットセット付きオープンアドレス法テーブル（Verdict / ProofHead 用）
template <typename Value>
class HashTable
{
public:
    void reset(std::size_t size)
    {
        m_slots.assign(size, Slot{});
        m_marks.assign(size * kMarkBitsPerSlot / 64, 0);
        m_used = 0;
    }
    void clear() { reset(m_slots.size()); }
    std::size_t size() const { return m_used; }

    template <typename Visitor>
    void forEach(Visitor visitor) const
    {
        for (const Slot& slot : m_slots) {
            if (slot.key != 0) visitor(slot.value);
        }
    }

    template <typename Keep>
    void retain(Keep keep)
    {
        std::vector<Slot> old = std::move(m_slots);
        reset(old.size());
        for (const Slot& slot : old) {
            if (slot.key != 0 && keep(slot.value)) *place(slot.key) = slot.value;
        }
    }

    const Value* find(std::uint64_t key) const
    {
        if (m_slots.empty()) return nullptr;
        const std::size_t bit = markOf(key);
        if (((m_marks[bit >> 6] >> (bit & 63)) & 1) == 0) return nullptr;
        const std::size_t mask = m_slots.size() - 1;
        for (std::size_t i = static_cast<std::size_t>(key) & mask;; i = (i + 1) & mask) {
            if (m_slots[i].key == key) return &m_slots[i].value;
            if (m_slots[i].key == 0) return nullptr;
        }
    }

    Value* obtain(std::uint64_t key, std::size_t maxSlots)
    {
        if (m_slots.empty()) return nullptr;
        if (const Value* found = find(key)) return const_cast<Value*>(found);
        if ((m_used + 1) * 10 > m_slots.size() * 7) {
            if (m_slots.size() >= maxSlots) return nullptr;
            std::vector<Slot> old = std::move(m_slots);
            m_slots.assign(old.size() * 2, Slot{});
            m_marks.assign(m_slots.size() * kMarkBitsPerSlot / 64, 0);
            m_used = 0;
            for (const Slot& slot : old) {
                if (slot.key != 0) *place(slot.key) = slot.value;
            }
        }
        return place(key);
    }

private:
    struct Slot {
        std::uint64_t key = 0;
        Value value{};
    };

    Value* place(std::uint64_t key)
    {
        const std::size_t mask = m_slots.size() - 1;
        for (std::size_t i = static_cast<std::size_t>(key) & mask;; i = (i + 1) & mask) {
            if (m_slots[i].key == 0) {
                m_slots[i].key = key;
                ++m_used;
                const std::size_t bit = markOf(key);
                m_marks[bit >> 6] |= std::uint64_t{1} << (bit & 63);
                return &m_slots[i].value;
            }
        }
    }

    std::size_t markOf(std::uint64_t key) const
    {
        return static_cast<std::size_t>((key * 0x9E3779B97F4A7C15ULL) >> 20)
            & (m_slots.size() * kMarkBitsPerSlot - 1);
    }

    static constexpr std::size_t kMarkBitsPerSlot = 8;
    std::vector<Slot> m_slots;
    std::vector<std::uint64_t> m_marks;
    std::size_t m_used = 0;
};

/// 現在の探索経路上にある局面と深さを O(1) で管理する固定長表
class PathTable
{
public:
    void clear() { m_slots.fill(Slot{}); }
    void push(std::uint64_t key, int depth)
    {
        std::size_t i = static_cast<std::size_t>(key) & kMask;
        while (m_slots[i].key != 0) i = (i + 1) & kMask;
        m_slots[i] = {key, depth};
    }
    void pop(std::uint64_t key)
    {
        std::size_t i = static_cast<std::size_t>(key) & kMask;
        while (m_slots[i].key != key) i = (i + 1) & kMask;
        m_slots[i] = Slot{};
    }
    const int* find(std::uint64_t key) const
    {
        for (std::size_t i = static_cast<std::size_t>(key) & kMask;; i = (i + 1) & kMask) {
            if (m_slots[i].key == key) return &m_slots[i].depth;
            if (m_slots[i].key == 0) return nullptr;
        }
    }

private:
    struct Slot {
        std::uint64_t key = 0;
        int depth = 0;
    };
    static constexpr std::size_t kMask = 1023;
    std::array<Slot, kMask + 1> m_slots{};
};

/// 世代管理付き 4-way セットアソシアティブ見積もり表（O(1) clear + 満杯時バケット局所置換でスラッシング防止）
class EstimateTable
{
public:
    void prepare();
    void clear(bool keepPrevValid = false);
    const Numbers* find(std::uint64_t key) const;
    /// 同一バケット内で現在世代を探し、無ければ直前ラン世代（Settle 単調プライア用）も参照する
    const Numbers* findOrPrev(std::uint64_t key, bool& isPrev) const;
    void store(std::uint64_t key, Numbers numbers);

private:
    static constexpr std::size_t kWays = 4;
    struct Bucket {
        std::array<std::uint64_t, kWays> keys{};
        std::array<Numbers, kWays> values{};
        std::array<std::uint32_t, kWays> gens{};
    };

    void grow();

    std::vector<Bucket> m_buckets;
    std::uint32_t m_generation = 1;
    std::uint32_t m_prevGen = 0;
    std::size_t m_used = 0;
    std::uint32_t m_evictCursor = 0;
};

/// 世代管理付きフラットオープンアドレス法の経路依存不詰表（std::unordered_map のノード毎ヒープ確保を排除）
class PathDisproofTable
{
public:
    void prepare();
    void clear();
    const PathDisproof* find(std::uint64_t key) const;
    void store(std::uint64_t key, const PathDisproof& entry);

private:
    struct Slot {
        std::uint64_t key = 0;
        PathDisproof value;
        std::uint32_t gen = 0;
    };

    void grow();
    void insertInCurrent(std::uint64_t key, const PathDisproof& entry);

    std::vector<Slot> m_slots;
    std::uint32_t m_generation = 1;
    std::size_t m_used = 0;
};

/// df-pn 探索が使用する全テーブル群を束ねる再利用可能コンテナ
class ProofTable
{
public:
    explicit ProofTable(std::size_t verdictSlots = std::size_t{1} << 20);

    void setVerdictSlots(std::size_t verdictSlots);
    /// 新しい solve() 開始時に作業表を初期化する。keepConclusions==true なら確定 Proof/Refutation を継承する
    void beginSearch(bool keepConclusions = false);
    /// 新しい run()（手数上限切替・最短確定）開始時に見積もり表・経路表を O(1) クリアする
    void beginRun(bool keepPrevEstimatesValid = false);

    const Proof* findProof(const Site& site, int remaining) const;
    bool storeProof(const Site& site, Hand proofHand, int length, bool* storedNew = nullptr);

    const Refutation* findRefutation(const Site& site, int remaining) const;
    bool storeRefutation(const Site& site, Hand disproofHand, bool limited, int remaining, std::uint64_t work,
                         bool* storedNew = nullptr);

    const Verdict* findVerdict(std::uint64_t key) const
    {
        return m_verdicts.size() == 0 ? nullptr : m_verdicts.find(key);
    }
    Verdict* obtainVerdict(std::uint64_t key);
    bool storeAssumedMate(std::uint64_t key, std::uint64_t work);

    const Numbers* findEstimate(std::uint64_t key, int depth) const;
    const Numbers* findEstimateOrPrev(std::uint64_t key, int depth, bool& isPrev) const;
    void storeEstimate(std::uint64_t key, int depth, Numbers numbers);

    PathTable& onPath() { return m_onPath; }
    const PathTable& onPath() const { return m_onPath; }

    bool recallPathDisproof(std::uint64_t key, int remaining, Disproof& disproof) const;
    void rememberPathDisproof(std::uint64_t key, const Dependencies& dependencies, int validUpTo);

    std::uint64_t discardedVerdicts() const { return m_discardedVerdicts; }

private:
    static std::uint64_t estimateKey(std::uint64_t key, int depth);
    void pruneRefutations();

    HashTable<Verdict> m_verdicts;
    HashTable<std::uint32_t> m_proofHeads;
    std::vector<Proof> m_proofs;
    HashTable<std::uint32_t> m_refutationHeads;
    std::vector<Refutation> m_refutations;
    std::vector<RefutationMeta> m_refutationMeta;
    EstimateTable m_estimates;
    PathTable m_onPath;
    PathDisproofTable m_pathDisproofs;
    std::size_t m_verdictSlots = std::size_t{1} << 20;
    std::uint64_t m_discardedVerdicts = 0;
    bool m_initialized = false;
};

} // namespace TsumeProof

#endif // TSUMEPROOFTABLE_H
