#ifndef TSUMELINEMETRICS_H
#define TSUMELINEMETRICS_H

/// @file tsumelinemetrics.h
/// @brief 詰将棋の局面と詰み手順の評価（手順の特徴・ビームの優先度・類似作の判定キー）

#include <position.h>

#include <QString>
#include <QStringList>

#include <optional>

/// 局面と詰み手順（PV）を調べる評価。局面は変えない（候補局面を作るのは TsumeRetrogradeOps）。
namespace TsumeLineMetrics {

/// 局面と合法 PV のメトリクス（長手数ヒューリスティック評価用）
struct Metrics {
    int plies = 0;               ///< 手数
    int surplusCount = 0;        ///< 詰み上がり時の攻方持駒枚数（駒余り）
    int finalImmediateMates = 1; ///< 最終手直前局面での即詰み攻手数（1なら最終手一意）
    int kingMoves = 0;           ///< PV中の玉移動回数
    int kingDistance = 0;        ///< PV中の玉の移動距離合計（マンハッタン距離）
    int distinctKingSquares = 0; ///< PV中に玉が訪れた異なるマス数
    int sacrifices = 0;          ///< 玉方が攻方駒を取った回数（捨駒）
    int interpositions = 0;      ///< 玉方が合駒を打った回数
    int attackPieces = 0;        ///< 開始局面の攻方駒数（盤上+持駒）
    int defendBoardPieces = 0;   ///< 開始局面の玉以外の玉方盤上駒数
    int initialKingFile = 0;     ///< 開始局面の後手玉の筋（1..9、不明時は 0）
    int initialKingRank = 0;     ///< 開始局面の後手玉の段（1..9、不明時は 0）
    int terminalKingSq = -1;     ///< 詰み上がり局面の後手玉マス（Shidare 座標 0..80、不明時は -1）
    int zeroLossMoves = 0;       ///< 捨て駒にならずに続いた攻手数（attackMoves - sacrifices）
    int promotionZeroModes = 0;  ///< 成・不成両方王手かつ直後に玉方に取られる攻手数（成/不成余詰の誘発源）
    double sacrificeRatio = 0.0; ///< 攻手に占める捨て駒の割合（0.0..1.0）
    double pieceEfficiency = 0.0; ///< 攻方駒1枚あたりの手数（plies / max(1, attackPieces)）
    double nonKingCausalRatio = 1.0; ///< 玉マスを除いた盤面・持駒の隣接因果結合率（0.0..1.0、高いほど手順前後しにくい）
};

/// 品質評価・キュレーション用の局面複雑度・論理的深度メトリクス（ホットパス analyzeLine からは分離）
struct ComplexityMetrics {
    double positionMdlBits = 0.0;   ///< 開始局面の最小記述長 MDL 近似（bits）
    double logicalDepthIndex = 0.0; ///< チャールズ・ベネットの論理的深度指標 D(PV)/K(Pos0)
};

/// ビームノードスコア計算の条件（ブール 3 連引数を避ける構造化引数）
struct ScoreOptions {
    int targetMoves = 101;
    int expansionCount = 0;
    bool firstMoveUnique = false;
    bool strictNoSurplus = true;
    bool strictFinalMove = true;
    bool preferZeroLoss = false; ///< 疎・高効率育成モード（捨て駒依存を抑え、ゼロロス進行・高駒効率を優遇）
};

/// Well-Tempered CV メタダイナミクス用の集団変数ビン ID（0..26）
/// 玉の筋ゾーン（1-3筋 / 4-5筋 / 6-9筋）× 捨て駒率帯 × 駒効率帯
int collectiveVariableBin(const Metrics& metrics);

/// 局面と PV を辿り、終端詰み・連続王手・合法性を確認した上でメトリクスを返す。
/// 生成できる手数（TsumeGeneratorLimits::kMaxTargetMoves）より長い PV は nullopt。
std::optional<Metrics> analyzeLine(const shogi::Position& startPos, const QStringList& pv);
std::optional<Metrics> analyzeLine(const QString& sfen, const QStringList& pv);

/// 局面と PV の最小記述長（MDL）と論理的深度指標を算出する（品質評価・キュレーション用）。
/// 生成できる手数（TsumeGeneratorLimits::kMaxTargetMoves）より長い PV は nullopt。
std::optional<ComplexityMetrics> analyzeComplexity(const shogi::Position& startPos, const QStringList& pv);
std::optional<ComplexityMetrics> analyzeComplexity(const QString& sfen, const QStringList& pv);

/// 長手数向けヒューリスティック（案B）によるビームノード優先スコア。
double scoreNode(const Metrics& metrics, const ScoreOptions& options);

/// 展開回数ペナルティ量（baseScore からの差分計算用）
double expansionPenalty(int expansionCount);

/// 攻方手番局面における 1 手詰（即詰）の攻手数を数える（打ち歩詰め除外、成・不成は別手）。
int countImmediateMates(const shogi::Position& pos);
int countImmediateMates(const QString& sfen);

/// ビームの多様性維持用の系統キー（玉位置・先頭手順の移動先と打ち駒種）。
QString structuralSignature(int kingFile, int kingRank, const QStringList& pv);
QString structuralSignature(const QString& sfen, const QStringList& pv);

/// scripts/tsume_diversity.py と同じ基準（整数タプル比較）の類似作判定キー一覧を返す
/// （最終手を除く玉原点・左右反転正規化 prefix、絶対座標、9手以上の中間手順1手違い core）。
/// core のキーは1手を伏せた手順のハッシュで、手順の長さに比例する時間で作る。
/// 生成できる手数（TsumeGeneratorLimits::kMaxTargetMoves）より長い PV は空。
QStringList diversityKeys(const QString& sfen, const QStringList& pv);

} // namespace TsumeLineMetrics

#endif // TSUMELINEMETRICS_H
