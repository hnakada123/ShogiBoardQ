/// @file usiscore.cpp
/// @brief USI の評価値の実装

#include "usiscore.h"

#include <limits>

int UsiScore::mateSign() const
{
    if (kind != Kind::Mate) return 0;
    return mateWin ? 1 : -1;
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
