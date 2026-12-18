#ifndef TSUMERETROGRADEBEAM_H
#define TSUMERETROGRADEBEAM_H

/// @file tsumeretrogradebeam.h
/// @brief 逆算生成の探索の状態（手数の層ごとのビーム・待ち行列・既出の記録・統計）と、候補の供給・保存と復元

#include "retrogradefrontier.h"
#include "retrogradevisitedset.h"
#include "tsumediversityregistry.h"
#include "tsumeedittypes.h"
#include "tsumeexonsplicer.h"
#include "tsumelinemetrics.h"
#include "tsumemutationpatterns.h"
#include "tsumeproblemline.h"
#include "tsumeretrogradeportfolio.h"

#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <unordered_map>

/**
 * @brief 逆算生成（TsumeRetrogradeGenerator）の探索の状態
 *
 * エンジンを使わない部分をまとめる:
 * - 手数の層ごとに有望な局面を持つビーム（RetrogradeFrontier）と、評価待ち・余詰の修復待ち・厳密証明待ちの行列
 * - 既に調べた局面（RetrogradeVisitedSet）・採択した局面・類似作の判定キーの記録と、統計
 * - 候補の供給（種局面・0手の詰み局面からの逆算・ビームの展開・1枚除去）
 * - チェックポイント（TsumeRetrogradeBeamSerializer）との型安全なスナップショット入出力
 *
 * エンジンへの問い合わせと、その答えで何をするか（評価・初手余詰の検査・厳密証明）は生成器が決める。
 */
class TsumeRetrogradeBeam
{
public:
    static constexpr int kCvBinCount = 27;
    static constexpr double kCvMaxBias = 45.0;

    /// 探索の条件（生成器の設定のうち、探索の状態が使うもの）
    struct Config {
        int targetMoves = 101;
        int beamWidth = 12;                      ///< 各手数層に保持する最大ノード数
        int branchFactor = 24;                   ///< 1展開あたりに生成する逆算/編集候補数
        TsumeEditBoard::Limits limits;           ///< 作る局面の駒数の上限
        bool requireNoSurplus = true;
        bool allowFinalMoveAlternatives = false;
        bool excludeSimilar = true;
        bool hasSeedLines = false;               ///< 種局面の指定がある（停滞しても0手の詰み局面を足さない）
        bool preferZeroLoss = false;             ///< ゼロロス逆算・高駒効率を優先する疎育成モード
        bool enableWellTemperedCv = true;        ///< Well-Tempered CV メタダイナミクスによる探索多様化
        bool enablePortfolioEconomics = true;    ///< 共分散ポートフォリオ＋リアルオプション＋空間ピグー混雑課金
    };

    /// ビームの1局面（RetrogradeFrontier::Node と同一型）
    using Node = RetrogradeFrontier::Node;

    /// 余詰の修復待ち（余詰は初手にも、手順の途中にもある）
    struct RepairItem {
        QString sfen;
        TsumeEditBoard::Cook cook;
        int plies = 0;
        int attempts = 0;
    };

    /// 評価待ちの候補
    struct EvalItem {
        QString sfen;
        QString tag;
        int minDesiredPlies = 1;
        bool fromRepair = false;
    };

    /// 厳密証明待ちの候補
    struct PendingCertifyItem {
        QString sfen;
        bool allowTrimOnReject = true;
    };

    /// 採択した局面
    struct FoundPosition {
        QString sfen;
        QStringList pv;
        int removedPieces = 0;
        int verifyQueries = 0;
        qint64 verifyMs = 0;
    };

    /// 統計（途中保存にも書く）
    struct Stats {
        qint64 accumulatedElapsedMs = 0;   ///< 再開前までの経過時間
        int maxPliesReached = 0;
        qint64 generatedCandidates = 0;
        qint64 engineQueries = 0;
        int certifiedRejected = 0;
        int certifiedInconclusive = 0;
        int repairSucceeded = 0;
        int learnedMutations = 0;
        int frequentRepairs = 0;
        int engineRestarts = 0;
        int batchesSinceProgress = 0;
    };

    /// チェックポイントから復元する検証済みスナップショット（TsumeRetrogradeBeamSerializer が構築）
    struct RestoredState {
        std::uint64_t rngSeedUsed = 0;
        qint64 rngDraws = 0;
        std::mt19937_64 rng;
        Stats stats;
        std::optional<QJsonObject> portfolioState;
        QList<Node> frontierNodes;
        std::deque<RepairItem> repairQueue;
        std::deque<PendingCertifyItem> pendingCertify;
        std::deque<EvalItem> evalQueue;
        QList<FoundPosition> foundPositions;
        QList<QString> certifiedSeen;
        QList<std::uint64_t> visitedHashes;
        std::unordered_map<int, double> cvBias;
    };

    /// 展開回数ペナルティの統一ポリシー（フロンティア保持スコア・親選択の両方で単一式を使用）
    struct ExpansionPenaltyPolicy {
        /// フロンティア順位付けおよび親選択で用いる統一展開ペナルティ
        static double layerPenalty(int expansions) { return TsumeLineMetrics::expansionPenalty(expansions); }
        /// 親選択時の過展開抑制ペナルティ（同一ポリシー上で探索モード倍率のみ切替）
        static double selectionPenalty(int expansions, bool focusTop)
        {
            return layerPenalty(expansions) * (focusTop ? 3.5 : 3.0)
                + static_cast<double>(std::max(0, expansions)) * (focusTop ? 24.0 : 20.0);
        }
    };

    /// すべて空にして、条件を入れる
    void reset(const Config& config);
    const Config& config() const { return m_config; }
    Stats& stats() { return m_stats; }
    const Stats& stats() const { return m_stats; }

    /// 乱数の列を種から始める（新しい生成）
    void seedRng(std::uint64_t seed);
    std::mt19937_64& rng() { return m_rng; }
    const std::mt19937_64& rng() const { return m_rng; }
    std::uint64_t rngSeedUsed() const { return m_rngSeedUsed; }
    qint64 rngDraws() const { return m_rngDraws; }
    /// 乱数を使った回数を数える（途中保存から再開するとき、同じ種から別の列へ進めるために保存する）
    void countDraw() { ++m_rngDraws; }

    // --- 種・ドナー・除外 ---
    /// 種局面（"SFEN" または "SFEN moves ..."）を足す。手順つきならビームへ、局面だけなら評価待ちへ。
    /// exonsOnly == true のときは PV 付き種局面からのエクソン辞書登録のみを行う（再開時の復元用）
    void addSeedLine(const QString& raw, bool exonsOnly = false);
    /// De Bruijn エクソン辞書へドナー作品（"SFEN moves ..." またはパース済み TsumeProblemLine）を登録する
    void addDonorLine(const QString& raw);
    void addDonorLine(const TsumeProblemLine& line);
    /// 除外対象（"SFEN" または "SFEN moves ..."）を足す
    void addExcludeLine(const QString& raw);
    int exonCount() const { return m_exonIndex.exonCount(); }
    int intronCount() const { return m_exonIndex.intronCount(); }
    /// Well-Tempered CV メタダイナミクスの現在バイアス値（未堆積時は 0.0）
    double cvBiasFor(int cvBin) const;
    /// バイアスが堆積された集団変数ビンの数
    int occupiedCvBins() const { return static_cast<int>(m_cvBias.size()); }
    /// 共分散ポートフォリオ・リアルオプション・ピグー混雑課金による親選択補正値
    double portfolioAdjustmentFor(const Node& node) const;
    /// 0手の詰み局面を作り、1手戻した候補を評価待ちへ足す
    void enqueueEndingSeeds(int count);
    /// 評価待ちもビームも空か
    bool isEmpty() const { return m_evalQueue.empty() && m_frontier.empty(); }

    // --- 評価待ち ---
    bool hasEvalItems() const { return !m_evalQueue.empty(); }
    const EvalItem& peekEvalItem() const { return m_evalQueue.front(); }
    EvalItem takeEvalItem();
    void prependEvalItems(const QList<EvalItem>& items);
    /// 余詰の修復・ビームの展開・0手の詰み局面の注入のどれかで、評価待ちを補充する
    void expandNextBatch();
    /// sfen から1枚除いた局面を、評価待ちの先頭へ maxCount 件まで足す（足した件数を返す）
    int enqueueTrims(const QString& sfen, const QString& tag, int maxCount);

    // --- ビーム ---
    /// ビームに入れる局面を作る（優先度は条件と手順の評価から。penalty は優先度から引く）
    Node makeNode(const QString& sfen, const QStringList& pv, const TsumeLineMetrics::Metrics& metrics,
                  bool firstMoveUnique, double penalty = 0.0) const;
    void addToFrontier(const Node& node);
    /// 初手が一意だった場合の優先度で、この手数の層に入る見込みがあるか
    bool layerAccepts(const TsumeLineMetrics::Metrics& metrics) const;
    int frontierNodeCount() const { return m_frontier.totalNodeCount(); }
    /// 採択作・除外作の直前の親（2手進めた局面）がビームにあれば外す
    void removeParentOf(const QString& sfen, const QStringList& pv);

    // --- 余詰の修復待ち ---
    void addToRepairQueue(const QString& sfen, const TsumeEditBoard::Cook& cook, int plies);
    void noteCookPair(const QString& moveA, const QString& moveB);
    int repairQueueSize() const { return static_cast<int>(m_repairQueue.size()); }

    // --- 厳密証明待ち・採択 ---
    /// 採択済みか、厳密証明に回したことがあるか
    bool isKnown(const QString& sfen) const;
    bool isFound(const QString& sfen) const { return m_diversity.containsSfen(sfen); }
    bool isSimilarToAccepted(const QString& sfen, const QStringList& pv) const;
    void enqueueForCertification(const QString& sfen, const QStringList& pv, bool allowTrimOnReject = true);
    /// 次に厳密証明する候補（採択済みのものは飛ばす）
    std::optional<PendingCertifyItem> takePendingCertify();
    int pendingCertifySize() const { return static_cast<int>(m_pendingCertify.size()); }
    void addFound(const FoundPosition& found);
    const QList<FoundPosition>& foundPositions() const { return m_foundPositions; }

    /// 初めて見る局面なら記録して true
    bool markVisited(const QString& sfen) { return m_visited.markVisited(sfen); }

    // --- シリアライザ・検査向けの読み取り参照と一括復元 ---
    const RetrogradeFrontier& frontier() const { return m_frontier; }
    const std::deque<RepairItem>& repairQueue() const { return m_repairQueue; }
    const std::deque<EvalItem>& evalQueue() const { return m_evalQueue; }
    const std::deque<PendingCertifyItem>& pendingCertifyQueue() const { return m_pendingCertify; }
    const QSet<QString>& certifiedQueuedOrDone() const { return m_certifiedQueuedOrDone; }
    const RetrogradeVisitedSet& visitedSet() const { return m_visited; }
    const std::unordered_map<int, double>& cvBiasMap() const { return m_cvBias; }
    const TsumeRetrogradePortfolio& portfolio() const { return m_portfolio; }
    void restoreFromSnapshot(RestoredState&& state);

private:
    void expandFromRepairQueue();
    int cookFrequency(const TsumeEditBoard::Cook& cook) const;
    int enqueueSpliceCandidates(const Node& chosen, int chosenLayer);
    void expandNode(const Node& chosen, int chosenLayer);
    void depositCvBias(int cvBin);

    Config m_config;
    Stats m_stats;

    std::mt19937_64 m_rng;
    std::uint64_t m_rngSeedUsed = 0;
    qint64 m_rngDraws = 0;

    RetrogradeFrontier m_frontier;
    std::deque<RepairItem> m_repairQueue;
    std::deque<EvalItem> m_evalQueue;
    std::deque<PendingCertifyItem> m_pendingCertify;

    RetrogradeVisitedSet m_visited;
    TsumeDiversityRegistry m_diversity;
    QSet<QString> m_certifiedQueuedOrDone;
    QList<FoundPosition> m_foundPositions;
    TsumeExonSplicer::ExonIndex m_exonIndex;
    std::unordered_map<int, double> m_cvBias; ///< Well-Tempered CV メタダイナミクスのビン別バイアス
    TsumeRetrogradePortfolio m_portfolio;     ///< 共分散ポートフォリオ・リアルオプション・空間ピグー税状態
    TsumeMutationPatterns m_patterns;
    QHash<QString, int> m_cookCounts;
};

#endif // TSUMERETROGRADEBEAM_H
