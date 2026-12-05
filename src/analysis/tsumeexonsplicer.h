#ifndef TSUMEEXONSPLICER_H
#define TSUMEEXONSPLICER_H

/// @file tsumeexonsplicer.h
/// @brief De Bruijn 局所 k-mer 索引と DMRG 左掃引逆適用による長手数詰将棋キメラ合成（エクソン・スプライサ）

#include "tsumeedittypes.h"

#include <position.h>
#include <types.h>

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

/**
 * @brief 既存の詰将棋手順から前半エクソン（偶数手の連続王手列）を De Bruijn 局所パターンで索引化し、
 *        別の詰将棋の開始局面へ左掃引（逆適用＋順方向検証）で接合して長手数候補を生成する。
 */
namespace TsumeExonSplicer {

/// 前半エクソン1手分の復元用記録
struct PrefixStep {
    std::string usi;
    bool isBlack = true;
    bool isDrop = false;
    int fromSq = -1;
    int toSq = -1;
    bool promoted = false;
    shogi::PieceType movedOrigPt = shogi::PieceType::Empty;
    int capturedPiece = 0; ///< 元の手順で toSq にあった相手駒（0 なら非捕獲）
};

/// 索引化される前半エクソン
struct PrefixExon {
    int plies = 0;                 ///< 偶数手数（2, 4, ..., maxPrefixPlies）
    int endKingSq = -1;            ///< 前半手順終了時点の後手玉マス
    int lastToSq = -1;             ///< 前半手順の最終着地マス
    int lastLandedPiece = 0;       ///< 前半手順終了時点の lastToSq の駒コード
    int netAttackDelta = 0;        ///< 左掃引時の攻方総駒数増減（<= 0 ならゼロロス・エクソン）
    int sacrifices = 0;            ///< この前半エクソン内の捨て駒回数
    bool mirrored = false;         ///< 元ドナーの左右鏡像反転から抽出したか
    std::string kmer3x3King;       ///< 終了時点の「玉座標＋玉中心 3x3」局所キー
    QString donorLineage;          ///< ドナー作品の末尾8手系統キー
    std::vector<PrefixStep> steps; ///< 前半手順のステップ列
};

/// スプライス設定
struct Options {
    int targetMoves = 0;              ///< 0 なら [minTargetMoves, maxTargetMoves]、奇数なら厳密一致手数のみ
    int minTargetMoves = 15;          ///< 許容する期待手数の下限
    int maxTargetMoves = 301;         ///< 許容する期待手数の上限
    int maxCandidates = 32;           ///< 1 回のスプライスで返す最大候補数
    bool preferCrossLineage = true;   ///< ドナーと後半で系統が異なる異系統キメラを優先するか
    bool preferZeroLoss = false;      ///< 攻方駒が増えないゼロロス／低駒増エクソンを優先接合するか
    bool filterZeroMode = true;       ///< 初手が即捕獲型の成/不成ゼロモードになる候補を除外するか
    bool useWideJunction = false;     ///< true: 玉位置+着地駒の広域接点 / false: 3x3+玉位置の高精度接点
    TsumeEditBoard::Limits limits;    ///< 合成後の駒数・盤面制約
};

/// スプライスで生成した候補局面
struct SplicedCandidate {
    QString sfen;               ///< 正規化済み攻方手番 SFEN
    int expectedPlies = 0;      ///< suffixPlies + prefixPlies
    int prefixPlies = 0;        ///< 接合した前半エクソンの手数
    int suffixPlies = 0;        ///< 後半エクソンの手数
    int netAttackDelta = 0;     ///< 接合による攻方総駒数増減（<= 0 ならゼロロス接合）
    bool crossLineage = false;  ///< 前半ドナーと後半で系統が異なるか
    bool mirroredDonor = false; ///< 左右鏡像ドナーから接合されたか
    QStringList expectedPrefix; ///< 検証済みの先頭 prefixPlies 手（USI）
};

/// 後手玉の座標と玉周囲 3x3 マスの局所パターン（De Bruijn 3x3+king k-mer）を返す
std::string kmer3x3WithKing(const shogi::Position& pos);

/// 末尾8手（最終手除く）を詰め上がり玉座標基準＋左右反転で正規化した系統キーを返す
QString lineageKeyTail8(const QString& sfen, const QStringList& pv);

/// 後半局面 targetPos に対して前半手順 steps を末尾から左掃引（逆適用）し、
/// 盤面規則および順方向の連続王手ラウンドトリップ一致を満たす開始局面を返す
std::optional<shogi::Position> unwindLeftSweep(const shogi::Position& targetPos,
                                               const std::vector<PrefixStep>& steps,
                                               const TsumeEditBoard::Limits& limits);

/// De Bruijn 局所接点による前半エクソン辞書
class ExonIndex
{
public:
    void clear();

    /// "<SFEN> moves <PV>" 形式の1行から長さ [minPrefixPlies, maxPrefixPlies] の偶数前半エクソンを抽出・登録する
    /// includeMirrored が true の場合、左右鏡像反転した前半エクソンも同時に索引化する
    bool addDonorLine(const QString& rawLine, int minPrefixPlies = 2, int maxPrefixPlies = 20,
                      bool includeMirrored = true);

    bool isEmpty() const { return m_exons.empty(); }
    int donorCount() const { return m_donorCount; }
    int exonCount() const { return static_cast<int>(m_exons.size()); }
    int zeroLossExonCount() const { return m_zeroLossExonCount; }
    int junctionKeyCount() const { return static_cast<int>(m_byKmer3x3.size()); }

    /// 後半エクソン（"<SFEN> moves <PV>"）の手前へ適合する前半エクソンを左掃引接合する
    QList<SplicedCandidate> spliceOntoLine(const QString& suffixLine, const Options& options,
                                           std::mt19937_64& rng, QSet<QString>* externalSeen = nullptr) const;

    /// 後半局面（SFEN・手数・系統キー）の手前へ適合する前半エクソンを左掃引接合する
    QList<SplicedCandidate> spliceOntoPosition(const QString& suffixSfen, int suffixPlies,
                                               const QString& suffixLineage, const Options& options,
                                               std::mt19937_64& rng, QSet<QString>* externalSeen = nullptr) const;

private:
    bool indexDonorSequence(const shogi::Position& startPos, const QStringList& pv,
                            const QString& donorLineage, int minPrefixPlies, int maxPrefixPlies,
                            bool mirrored);
    std::vector<std::size_t> collectOrderedCandidates(const shogi::Position& targetPos, int suffixPlies,
                                                      const QString& suffixLineage, const Options& options,
                                                      std::mt19937_64& rng) const;
    static std::uint64_t wideJunctionKey(int kingSq, int lastToSq, int lastLandedPiece);

    int m_donorCount = 0;
    int m_zeroLossExonCount = 0;
    std::vector<PrefixExon> m_exons;
    std::unordered_map<std::string, std::vector<std::size_t>> m_byKmer3x3;
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> m_byWideKey;
    std::unordered_set<std::string> m_seenExonSigs;
};

} // namespace TsumeExonSplicer

#endif // TSUMEEXONSPLICER_H
