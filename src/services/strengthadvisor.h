#ifndef STRENGTHADVISOR_H
#define STRENGTHADVISOR_H

/// @file strengthadvisor.h
/// @brief 段級位を選んだエンジンとの勝敗を覚え、次に選ぶ強さを勧める

#include <QString>
#include <optional>

#include "enginestrengthpreset.h"

/**
 * @brief 強さの提案（状態は設定に置く。勝敗は新しい20局だけ覚える）
 *
 * 最後に指した強さで2局続けて勝てば1つ上、2局続けて負ければ1つ下を勧める。記録が無ければ、はじめての強さを勧める。
 * 数えるのは、平手の初期局面から人間がエンジンと指して勝敗のついた対局だけ（呼び出し側が選ぶ）。
 */
namespace StrengthAdvisor {

/// 勝敗を数える対局の手数の下限（すぐに投げた対局は数えない）
inline constexpr int kMinimumPlies = 20;

/// 勧める強さ
struct Advice {
    enum class Reason { FirstGame, Winning, Losing };

    QString preset;                       ///< 勧める強さ（EngineStrengthPreset の ID）
    Reason reason = Reason::FirstGame;
    QString playedPreset;                 ///< 続けて指した強さ（FirstGame では空）
    int streak = 0;                       ///< 続けて勝った・負けた局数
};

/// 強さ preset のエンジンとの対局の勝敗を覚える（段級位でなければ何もしない）
void addResult(const QString& preset, bool humanWon);
/// 今の記録から勧める強さ（続けて勝っても負けてもいなければ nullopt）
std::optional<Advice> advice(const EngineStrengthPreset::Capability& cap);

/**
 * @brief 終えた対局の後に、次に指すよう勧める強さ（勧めなければ空）
 *
 * counted（数える対局。平手の初期局面から kMinimumPlies 手以上）なら勝敗を覚える。勝てば1つ上を、負けが続いたときだけ
 * 1つ下を勧める。数えない対局の負けでは、前の対局の勝敗をもとに勧めない。
 */
QString adviseAfterGame(const QString& preset, bool humanWon, bool counted,
                        const EngineStrengthPreset::Capability& cap);

/// 1つ上・1つ下の強さ（段級位でない・範囲の端なら空）
QString stronger(const QString& preset, const EngineStrengthPreset::Capability& cap);
QString weaker(const QString& preset, const EngineStrengthPreset::Capability& cap);

} // namespace StrengthAdvisor

#endif // STRENGTHADVISOR_H
