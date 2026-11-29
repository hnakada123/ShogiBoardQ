#ifndef TSUMEPROOFNUMBERSEARCH_H
#define TSUMEPROOFNUMBERSEARCH_H

/// @file tsumeproofnumbersearch.h
/// @brief 証明数探索（df-pn）による、王手の連続で詰むか・詰まないかの判定

#include "position.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

/**
 * @brief 王手の連続で詰むか・詰まないかを、証明数探索（df-pn）で調べる
 *
 * 深さを延ばしながら全部の手を調べる探索（shogi::TsumeSearch）は、長手数の局面を判定時間内に調べきれない。
 * この探索は結論に近い手から調べるので、長手数の詰み・不詰を短い時間で確かめられる。
 *
 * solve() は次の順に調べる:
 * 1. 手数を限らずに調べる（判定時間の一部）。何手かけても詰まないこと（NoMate）は、こちらが早く分かる
 * 2. 指定の手数以内に詰むかを調べる。詰む（Mate）か、その手数では詰まない（TooLong）
 * 3. 詰みなら、最短の手数と最初の手を確かめる（Result::exact）。攻め方の手番の局面は、2手短い手数では
 *    詰まないことを確かめる。玉方の手番の局面は、いちばん長く粘る応手を確かめる
 *
 * solveLine() は、続けて詰みまでの手順（最短の攻め手と、いちばん長く粘る応手）をたどる。
 *
 * 手数を限らない指定（kNoPlyLimit）では、1が判定時間の全部を使う。時間は残っているのに結論が出なかったとき
 * （深さの上限で詰みと仮定した局面に頼った）は、深さの上限までの手数で調べ直す。確かめられる詰みは、深さの上限
 * （kMaxDepth）までの手順
 *
 * 結論の根拠:
 * - 詰みは、玉方の全部の応手に攻め方の詰む手があること。証明した手順の長さ（手数の上限）を一緒に覚える
 * - 詰みの結論は、盤（と手番）と「その証明に要る攻め方の持ち駒（証明駒）」で覚え、盤が同じで攻め方の持ち駒が
 *   それ以上ある局面にも使う（同じ手順で詰む）。玉方の合駒は駒の種類だけ局面が増えるが、合駒を取った後の局面の
 *   詰みが、取った駒を使わない証明なら、ほかの種類の合駒にもそのまま使える。駒の総数は探索の間変わらないので、
 *   攻め方の持ち駒が多い局面は玉方の持ち駒が少なく、玉方の指せる手は増えない。玉方が1枚も持っていない種類の駒は、
 *   攻め方が今の枚数を持ち続けることを証明駒に入れる（玉方がその駒を打てる局面には使わない）
 * - 不詰は「攻め方に王手が無い」「手数の上限に達した」「手順の途中の局面に戻る」だけから組み立てる
 *   （詰みがあるなら、同じ局面を繰り返さない詰みの手順がある）
 * - 局面に戻ることに頼った不詰は、頼った局面が今の手順にある間だけ使う（別の手順から来た同じ局面には使わない）
 * - 手数の上限に頼った不詰は、残りの手数がそれ以下のときだけ使う
 * - 深さの上限に達した局面は詰みと仮定し、手数を「分からない」とする。仮定に頼った詰みは結論にしない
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
    static constexpr std::uint32_t kInfinite = 1000000000U;   ///< 証明数・反証数の無限大
    static constexpr int kMaxDepth = 256;
    static constexpr int kUnlimited = 1 << 20;                ///< 手数を限らないときの残りの手数
    static constexpr int kNoDepth = 1 << 30;
    static constexpr int kMaxDependencies = 4;
    static constexpr std::uint16_t kNoLength = 0xFFFF;        ///< 詰みを証明していない
    static constexpr std::uint16_t kAssumedLength = 0xFFFE;   ///< 深さの上限で詰みと仮定した（手数は分からない）
    static constexpr std::uint16_t kRefutedAlways = 0xFFFF;   ///< 何手かけても詰まない
    static constexpr std::size_t kInitialSlots = std::size_t{1} << 16;
    // 表の上限（どれも1件 16 バイト。局面ごとの結論の表 TableLimits::verdictSlots（約105万件・16MB）と合わせて 80MB。
    // ほかに、鍵が表にあるかの印が1件 1 バイトで合わせて 4MB）。見積もりは一杯になったら捨てる。局面ごとの結論は、
    // 一杯になったら調べた局面の数の少ないものから半分ほど捨てる。詰みの結論は手順をたどるのに要るので、一杯になったら探索をやめる
    static constexpr std::size_t kMaxEstimateSlots = std::size_t{1} << 21;    ///< 見積もり（約210万件・32MB）
    static constexpr std::size_t kMaxProofSlots = std::size_t{1} << 20;       ///< 詰みの結論を引く盤の鍵（16MB）
    static constexpr std::size_t kMaxProofs = std::size_t{1} << 20;           ///< 詰みの結論（16MB）
    static constexpr std::size_t kMaxPathDisproofs = std::size_t{1} << 18;
    static constexpr std::size_t kPathDisproofMarkBits = std::size_t{1} << 20;
    /// 玉方の合駒の、見積もり（反証数）の初期値の重み。攻め方に渡して困らない安い駒（歩）から調べる
    static constexpr std::uint32_t kDropWeight = 4;
    /// 表の番地の数の下限（印のビットの列が1語以上になるように）
    static constexpr std::size_t kMinSlots = 64;
    /// 攻め方の最後の王手がこの数以上ある局面は、余裕（反証数のしきい値）が無くても、その場で全部の王手を確かめる
    static constexpr std::size_t kEagerLastChecks = 8;
    /// 手数を限らない探索に使う時間（判定時間をこの数で割った長さ。ただし kUnlimitedMinMs 以上）
    static constexpr int kUnlimitedShare = 4;
    static constexpr int kUnlimitedMinMs = 100;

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

    /// 局面の結論のうち、局面ごとに覚えるもの（どの手順から来ても成り立つ）
    struct Verdict {
        /// 深さの上限で詰みと仮定した局面に頼った詰み（手数は分からない。手数を限らない探索の間だけ使う）
        bool assumedMate = false;
        std::uint16_t refuted = 0;        ///< 0: なし。kRefutedAlways: 何手でも詰まない。それ以外: (値 - 1) 手以内には詰まない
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

    struct Visit {
        Numbers numbers;
        int length = 0;              ///< 詰み（pn == 0）: 証明した手順の長さ
        Hand proofHand;              ///< 詰み（pn == 0）: その証明に要る攻め方の持ち駒
        Disproof disproof;           ///< 不詰（dn == 0）が頼っているもの
    };

    /// 親を調べている間の、子の今の値。表を引くのは親に入ったときだけで、後は調べた子の結果で書き換える
    /// （見積もりは深さごとなので、ほかの子の見積もりが親の知らないうちに変わることはない）
    struct Child {
        std::uint64_t key = 0;
        Site site;
        Numbers numbers;
        int length = 0;              ///< 詰み（pn == 0）: 証明した手順の長さ
        Hand proofHand;              ///< 詰み（pn == 0）: その証明に要る攻め方の持ち駒
        Disproof disproof;           ///< 不詰（dn == 0）が頼っているもの
    };

    /// 子の今の値から求めた、局面の証明数・反証数と、次に調べる子
    struct Tally {
        Numbers numbers;
        std::size_t best = 0;        ///< 次に調べる子（攻め方は証明数、玉方は反証数が最小の子）
        Numbers bestNumbers;
        std::uint32_t second = 0;    ///< 2番目に小さい値
        int length = 0;              ///< 詰みのとき: 証明した手順の長さ
        std::size_t shortest = 0;    ///< 攻め方の手番で詰みのとき: 手順がいちばん短い手
        std::size_t longest = 0;     ///< 玉方の手番で詰みのとき: 手順がいちばん長い応手
        std::size_t refuter = 0;     ///< 玉方の手番で不詰のとき: 不詰の応手
        Disproof disproof;           ///< 不詰のとき: 頼っているもの
    };

    /// 局面の鍵から値を引く表（空き番地法。7割を超えたら2倍にする）。
    /// 引く鍵の大半は表に無い（初めて見る局面）。表は大きくてキャッシュに載らないので、鍵が表にあるかの印
    /// （表の 1/16 の大きさのビットの列）を先に見て、無い鍵では表を引かない
    template <typename Value>
    class Table
    {
    public:
        void reset(std::size_t size)
        {
            // 引数の名前に slots は使えない（Qt のマクロ）
            m_slots.assign(size, Slot{});
            m_marks.assign(size * kMarkBitsPerSlot / 64, 0);
            m_used = 0;
        }
        /// 値を全部捨てる（大きさは変えない）
        void clear() { reset(m_slots.size()); }
        std::size_t size() const { return m_used; }
        /// 値ごとに visitor(value) を呼ぶ
        template <typename Visitor>
        void forEach(Visitor visitor) const
        {
            for (const Slot& slot : m_slots) {
                if (slot.key != 0) visitor(slot.value);
            }
        }
        /// keep(value) が true の値だけを残す（大きさは変えない）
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
            const std::size_t bit = markOf(key);
            if (((m_marks[bit >> 6] >> (bit & 63)) & 1) == 0) return nullptr;
            const std::size_t mask = m_slots.size() - 1;
            for (std::size_t i = static_cast<std::size_t>(key) & mask;; i = (i + 1) & mask) {
                if (m_slots[i].key == key) return &m_slots[i].value;
                if (m_slots[i].key == 0) return nullptr;
            }
        }
        /// key の値（無ければ既定の値で作る）。表が上限まで埋まっていて作れなければ nullptr
        Value* obtain(std::uint64_t key, std::size_t maxSlots)
        {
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
            std::uint64_t key = 0;   ///< 0 は空き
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
        /// key の印のビットの番号（表の番地に使う下位のビットとは別のビットから作る）
        std::size_t markOf(std::uint64_t key) const
        {
            return static_cast<std::size_t>((key * 0x9E3779B97F4A7C15ULL) >> 20) & (m_slots.size() * kMarkBitsPerSlot - 1);
        }
        static constexpr std::size_t kMarkBitsPerSlot = 8;
        std::vector<Slot> m_slots;
        std::vector<std::uint64_t> m_marks;
        std::size_t m_used = 0;
    };

    /// 最短の手数を確かめた結果
    enum class Settled {
        Exact,       ///< 確かめた
        Unverified,  ///< 確かめられなかった（時間切れなど）
        Cancelled,   ///< 止められた
    };

    Result search(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                  const std::atomic_bool& stop, const std::atomic_bool* alsoStop, bool wantLine);
    /// 今の手順にある局面と深さ。入るのは深さの上限までの数で、消すのは入れた順の逆（探索の戻り）だけ
    class Path
    {
    public:
        void clear() { m_slots.fill(Slot{}); }
        void push(std::uint64_t key, int depth)
        {
            std::size_t i = static_cast<std::size_t>(key) & kMask;
            while (m_slots[i].key != 0) i = (i + 1) & kMask;
            m_slots[i] = {key, depth};
        }
        /// 最後に入れた局面を消す（後から入れた局面が無いので、ほかの局面の探し方は変わらない）
        void pop(std::uint64_t key)
        {
            std::size_t i = static_cast<std::size_t>(key) & kMask;
            while (m_slots[i].key != key) i = (i + 1) & kMask;
            m_slots[i] = Slot{};
        }
        /// key の局面の深さ（手順に無ければ nullptr）
        const int* find(std::uint64_t key) const
        {
            for (std::size_t i = static_cast<std::size_t>(key) & kMask;; i = (i + 1) & kMask) {
                if (m_slots[i].key == key) return &m_slots[i].depth;
                if (m_slots[i].key == 0) return nullptr;
            }
        }

    private:
        struct Slot {
            std::uint64_t key = 0;   ///< 0 は空き
            int depth = 0;
        };
        static constexpr std::size_t kMask = 1023;      ///< 深さの上限（256）の4倍の番地
        std::array<Slot, kMask + 1> m_slots{};
    };

    Result run(int maxPlies, std::chrono::steady_clock::time_point deadline);
    /// 詰みを証明した今の局面の、最短の手数 plies と最初の手 move を確かめる（確かめられなくても、証明した分に直す）
    Settled settle(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    Settled settleAttack(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    Settled settleDefense(int& plies, shogi::Move& move, std::chrono::steady_clock::time_point deadline);
    /// 攻め方の手番の今の局面で、後の局面が plies - 1 手以内に詰むと証明してある王手（いちばん短いもの）
    bool findMatingMove(int plies, shogi::Move& move);
    /// 最短の手数を確かめた詰みの手順をたどって result.line に入れる（今の局面を手順の先へ進める）
    void followLine(Result& result, std::chrono::steady_clock::time_point deadline);
    Visit visit(Numbers limit, int depth, const Site& site);
    /// 攻め方の最後の王手を指した後の今の局面（玉方の手番）の結論を child に入れる。詰んでいれば true
    bool judgeAfterLastCheck(Child& child);
    Tally tally(const std::vector<Child>& children, bool attack) const;
    /// 表から引いた子の今の値（結論・手順の途中の局面への戻り・手順に頼る不詰の覚え・見積もりの順）。
    /// どれも無ければ（初めて見る局面）false
    bool lookUp(Child& child, bool childAttacks, int childDepth) const;
    /// 局面の結論が残りの手数で使えるなら result に入れる
    bool concluded(std::uint64_t key, const Site& site, int remaining, Visit& result) const;
    /// work: この局面を調べるのに調べた局面の数
    Visit conclude(std::uint64_t key, const Site& site, int depth, bool attack, const Tally& tally, std::uint64_t work);
    bool recall(std::uint64_t key, int remaining, Disproof& disproof) const;
    void remember(std::uint64_t key, const Dependencies& dependencies, int validUpTo);
    /// 今の局面（盤を全部見て作る。根と、手順をたどるときに使う）
    Site siteOf(const shogi::Position& position) const;
    /// site の局面から move を指した後の局面。moved・captured は指す前の、placed は指した後の盤の駒
    Site siteAfter(const Site& site, const shogi::Move& move, int moved, int captured, int placed, bool attack) const;
    /// site の局面に使える詰みの結論のうち、remaining 手以内でいちばん短いもの（無ければ nullptr）
    const Proof* findProof(const Site& site, int remaining) const;
    /// position が詰むと証明してある手数（証明していなければ kNoLength）
    int provenLength(const shogi::Position& position) const;
    /// 今の局面（玉方の手番）の証明駒に、玉方が持っていない種類の駒の分を足す
    Hand withDefenderLimits(Hand proofHand, Hand attackerHand) const;
    void storeProof(const Site& site, Hand proofHand, int length);
    void storeAssumedMate(std::uint64_t key, std::uint64_t work);
    void storeRefutation(std::uint64_t key, bool limited, int remaining, std::uint64_t work);
    /// key の局面ごとの結論（無ければ作る）。表が一杯なら、調べた局面の数の少ない結論を捨ててから作る
    Verdict* obtainVerdict(std::uint64_t key);
    void storeEstimate(std::uint64_t key, int depth, Numbers numbers);
    void checkLimits();
    int remainingAt(int depth) const { return m_maxPlies - depth; }

    shogi::Position m_position;
    shogi::Color m_attacker = shogi::Color::Black;
    int m_maxPlies = kUnlimited;     ///< 今の探索の手数の上限（根からの手数）
    /// 局面の結論。探索の段階（手数を限らない・限る・応手の確かめ）をまたいで引き継ぐ
    Table<Verdict> m_verdicts;
    /// 詰みの結論（盤の鍵から、m_proofs の最初の結論の番号 + 1）。これも段階をまたいで引き継ぐ
    Table<std::uint32_t> m_proofHeads;
    std::vector<Proof> m_proofs;
    /// 結論の出ていない見積もり（深さごと）。一杯になったら捨てる
    Table<Numbers> m_estimates;
    /// 今の手順にある局面と深さ
    Path m_onPath;
    std::unordered_map<std::uint64_t, PathDisproof> m_pathDisproofs;
    /// m_pathDisproofs にあるかもしれない局面の印（鍵の下位のビットごとに1ビット。無い局面を引かずに済ませる）
    std::vector<std::uint64_t> m_pathDisproofMarks;
    /// 深さごとの作業領域
    std::vector<std::vector<shogi::Move>> m_moves;
    std::vector<std::vector<Child>> m_children;
    std::vector<shogi::Move> m_replies;     ///< judgeAfterLastCheck() の作業領域
    std::size_t m_verdictSlots = TableLimits{}.verdictSlots;   ///< 局面ごとの結論の表の番地の数の上限
    std::uint64_t m_discardedVerdicts = 0;
    std::uint64_t m_nodes = 0;
    bool m_aborted = false;
    bool m_cancelled = false;
    shogi::Move m_rootReply{};
    std::chrono::steady_clock::time_point m_deadline;
    const std::atomic_bool* m_stop = nullptr;
    const std::atomic_bool* m_alsoStop = nullptr;
};

#endif // TSUMEPROOFNUMBERSEARCH_H
