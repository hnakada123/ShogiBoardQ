#ifndef TSUMESEARCHLIMITS_H
#define TSUMESEARCHLIMITS_H

/// @file tsumesearchlimits.h
/// @brief 内蔵の詰み探索が調べる手数の上限

#include <tsume.h>

namespace TsumeSearchLimits {

/// 反復深化の探索（shogi::TsumeSearch）が調べる手数の上限（Hayanagi の TsumeSearch::kMaxPlies）。
/// これより長い手数を頼んでも、ここまでしか調べない
inline constexpr int kIterativeMaxPlies = shogi::TsumeSearch::kMaxPlies;

/// 反復深化の探索に maxPlies 手以内の詰みを頼んだときの「手数内に詰まない」（TsumeStatus::Limit）が、
/// 「maxPlies 手以内には詰まない」の結論になるか（探索の上限より長い手数では、上限までしか調べていない）
constexpr bool iterativeLimitIsConclusive(int maxPlies) { return maxPlies <= kIterativeMaxPlies; }

} // namespace TsumeSearchLimits

#endif // TSUMESEARCHLIMITS_H
