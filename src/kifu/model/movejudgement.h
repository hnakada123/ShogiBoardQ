#ifndef MOVEJUDGEMENT_H
#define MOVEJUDGEMENT_H

/// @file movejudgement.h
/// @brief 解析の評価値から指し手の質（緩手・疑問手・悪手）を決める規則

#include <optional>

#include "shogitypes.h"
#include "usiscore.h"

/**
 * @brief 1手の判定（棋譜解析の結果の表・評価値グラフ・コメント・過去の悪手の復習帳で共通）
 *
 * 評価値の点数で決めると、勝敗の決まった後の大きな評価値の揺れがすべて悪手になる。勝率なら、
 * 形勢の動いた手だけに判定が付く。詰みを逃した・詰まされる局面にした手は、勝率が動かなくても緩手にする。
 */
namespace MoveJudgement {

/// 指し手の質（指した側の勝率の下がり幅による分類。復習帳のファイルに番号で書くので、並びを変えない）
enum class Quality {
    None,        ///< 通常の手・開始局面・定跡・比較不可
    Inaccuracy,  ///< 緩手：勝率の下がり幅 5% 以上（詰みが絡む手は下がり幅によらない）
    Mistake,     ///< 疑問手：10% 以上
    Blunder,     ///< 悪手：20% 以上
};

/// 詰みが絡む手（損失の数字の代わりに出す。復習帳のファイルに番号で書くので、並びを変えない）
enum class MateSwing {
    None,
    MissedMate,   ///< 勝ちの詰みを逃した
    AllowedMate,  ///< 詰みでない局面から、詰まされる局面にした
};

/// 判定の境目（指した側の勝率の下がり幅。%）
inline constexpr int kInaccuracyLoss = 5;
inline constexpr int kMistakeLoss = 10;
inline constexpr int kBlunderLoss = 20;

/// 1手の判定の結果
struct Result {
    /// 損失（指した側の勝率が下がった幅。%。上がった手と最善手は 0。比べられないときは nullopt）
    std::optional<double> winRateLoss;
    MateSwing mateSwing = MateSwing::None;
    Quality quality = Quality::None;
};

/**
 * @brief mover の指した1手を判定する
 * @param before 指す前の評価値（先手から見た値）
 * @param after 指した後の評価値（先手から見た値）
 * @param isBestMove エンジンの最善手と同じ手か（探索のぶれを損失に数えない）
 */
Result judge(const UsiScore& before, const UsiScore& after, Turn mover, bool isBestMove);

} // namespace MoveJudgement

#endif // MOVEJUDGEMENT_H
