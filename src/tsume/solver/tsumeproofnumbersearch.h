#ifndef TSUMEPROOFNUMBERSEARCH_H
#define TSUMEPROOFNUMBERSEARCH_H

/// @file tsumeproofnumbersearch.h
/// @brief 証明数探索（df-pn）による、王手の連続で詰むか・詰まないかの判定

#include "position.h"
#include "tsumeproofdominance.h"
#include "tsumeproofshared.h"
#include "tsumeprooftable.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @brief 王手の連続で詰むか・詰まないかを、証明数探索（df-pn）で調べる
 *
 * 永続データ（TsumeProof::ProofTable と再利用スクラッチ領域）のみをインスタンスが保持し、
 * 1 回の探索ごとの局面・手数上限・停止フラグ・統計は実行コンテキスト（DfpnCore / ShortestLineResolver）へ
 * 完全に分離する。seedMainLineProofs() や最短手順復元がインスタンス状態を破壊することはない。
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
        std::uint32_t unguardedDropPenalty = 2;

        // 探索ヒューリスティック多様化パラメータ
        int marginDiv = 2;
        std::uint64_t tieBreakSeed = 0;
        AttackPnVariant attackPnVariant = AttackPnVariant::Standard;

        // 並列 df-pn ワーカー向け共有コンテキスト
        ParallelContext parallel;
    };

    /// 探索深さごとの再利用スクラッチ領域（探索間でのメモリ確保を避ける）
    struct ChildSlot {
        std::uint64_t key = 0;
        TsumeProof::Site site;
        TsumeProof::Numbers numbers;
        int length = 0;
        TsumeProof::Hand proofHand;
        TsumeProof::Hand disproofHand;
        TsumeProof::Disproof disproof;
    };

    struct Workspace {
        std::vector<std::vector<shogi::Move>> moves;
        std::vector<std::vector<ChildSlot>> children;
        TsumeProof::WorkerSyncState syncState;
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

    /// position から attacker が王手を続けて、maxPlies 手以内に詰ませられるかを調べる（kNoPlyLimit なら手数を限らない）
    Result solve(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                 const std::atomic_bool& stop, const std::atomic_bool* alsoStop = nullptr);

    /// solve() と同じに調べ、最短の手数を確かめられた詰みには詰みまでの手順 Result::line も求める
    Result solveLine(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                     const std::atomic_bool& stop, const std::atomic_bool* alsoStop = nullptr);

    /// 複数中断フラグ（最大 3 本）をポーリングなしで直接監視する内部探索入口
    Result solveWithStops(const shogi::Position& position, shogi::Color attacker, int maxPlies, int timeLimitMs,
                          const TsumeProof::StopGroup& stops, bool wantLine);

private:
    SearchOptions m_options;
    TsumeProof::ProofTable m_table;
    Workspace m_workspace;
};

#endif // TSUMEPROOFNUMBERSEARCH_H
