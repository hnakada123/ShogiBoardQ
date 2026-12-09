#ifndef SBKMOVE_H
#define SBKMOVE_H

/// @file sbkmove.h
/// @brief ShogiGUI 定跡形式（.sbk）の 32bit 指し手（SBookMove.Move）の変換

#include "shogiposition.h"
#include "usimove.h"

#include <cstdint>
#include <optional>

namespace SbkMove {

/// 局面上の USI 指し手を .sbk の 32bit 指し手値へ符号化する（盤面と矛盾する場合は nullopt）
[[nodiscard]] std::optional<std::int32_t> encode(const Position &position, const UsiMove &move);

/// .sbk の 32bit 指し手値を手番 expectedSide の USI 指し手へ復号する（不正な場合は nullopt）
[[nodiscard]] std::optional<UsiMove> decode(std::int32_t rawMove, Turn expectedSide);

} // namespace SbkMove

#endif // SBKMOVE_H
