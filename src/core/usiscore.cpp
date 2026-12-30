/// @file usiscore.cpp
/// @brief USI の評価値の実装

#include "usiscore.h"

#include <algorithm>
#include <cmath>
#include <limits>

int UsiScore::mateSign() const
{
    if (kind != Kind::Mate) return 0;
    return mateWin ? 1 : -1;
}

double UsiScore::winRatePercent() const
{
    if (isMate()) return mateSign() > 0 ? 100.0 : 0.0;
    if (!isCp()) return 50.0;
    // ロジスティック変換（600 点で約 73.1%）
    constexpr double kWinRateScale = 600.0;
    const double exponent = std::clamp(-static_cast<double>(value) / kWinRateScale, -60.0, 60.0);
    return 100.0 / (1.0 + std::exp(exponent));
}

UsiScore UsiScore::negated() const
{
    UsiScore s = *this;
    s.value = (value == std::numeric_limits<int>::min()) ? std::numeric_limits<int>::max() : -value;
    if (bound == Bound::Lower) s.bound = Bound::Upper;
    else if (bound == Bound::Upper) s.bound = Bound::Lower;
    if (kind == Kind::Mate) s.mateWin = !mateWin;
    return s;
}
