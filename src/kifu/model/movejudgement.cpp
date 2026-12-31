/// @file movejudgement.cpp
/// @brief 指し手の質を決める規則の実装

#include "movejudgement.h"

#include <algorithm>

namespace MoveJudgement {

namespace {

MateSwing mateSwingOf(const UsiScore& before, const UsiScore& after, Turn mover)
{
    const int own = mover == Turn::Black ? 1 : -1;
    const auto isMateFor = [](const UsiScore& score, int sign) { return score.isMate() && score.mateSign() == sign; };
    if (isMateFor(before, own) && !isMateFor(after, own)) return MateSwing::MissedMate;
    if (!isMateFor(before, -own) && isMateFor(after, -own)) return MateSwing::AllowedMate;
    return MateSwing::None;
}

Quality qualityOf(double loss, MateSwing swing)
{
    if (loss >= kBlunderLoss) return Quality::Blunder;
    if (loss >= kMistakeLoss) return Quality::Mistake;
    if (loss >= kInaccuracyLoss || swing != MateSwing::None) return Quality::Inaccuracy;
    return Quality::None;
}

} // namespace

Result judge(const UsiScore& before, const UsiScore& after, Turn mover, bool isBestMove)
{
    Result result;
    if (before.isNone() || after.isNone()) return result;
    if (isBestMove) {
        result.winRateLoss = 0.0;
        return result;
    }
    const double loss = before.viewedBy(mover).winRatePercent() - after.viewedBy(mover).winRatePercent();
    result.winRateLoss = std::max(0.0, loss);
    result.mateSwing = mateSwingOf(before, after, mover);
    result.quality = qualityOf(*result.winRateLoss, result.mateSwing);
    return result;
}

} // namespace MoveJudgement
