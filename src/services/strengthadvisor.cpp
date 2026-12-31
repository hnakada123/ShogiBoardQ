/// @file strengthadvisor.cpp
/// @brief 強さの提案の実装

#include "strengthadvisor.h"

#include <QStringList>

#include "gamesettings.h"

namespace StrengthAdvisor {
namespace {

constexpr int kMaxResults = 20;       ///< 覚える局数
constexpr int kStreakToMove = 2;      ///< 強さを変えるよう勧める、続けて勝った・負けた局数
constexpr int kFirstStrength = -10;   ///< はじめての強さ（10級）

constexpr QLatin1Char kWon('+');
constexpr QLatin1Char kLost('-');

QString presetOf(int strength)
{
    return strength > 0 ? QStringLiteral("%1d").arg(strength) : QStringLiteral("%1k").arg(-strength);
}

/// strength から step（+1 は上、-1 は下）だけ動かした強さ。初段の下は1級（0 は無い）
QString neighbour(const QString& preset, int step, const EngineStrengthPreset::Capability& cap)
{
    const std::optional<int> strength = EngineStrengthPreset::parseDanKyuValue(preset, cap);
    if (!strength) return {};
    const int next = *strength + step == 0 ? step : *strength + step;
    const QString id = presetOf(next);
    return EngineStrengthPreset::parseDanKyuValue(id, cap) ? id : QString();
}

} // namespace

QString stronger(const QString& preset, const EngineStrengthPreset::Capability& cap)
{
    return neighbour(preset, 1, cap);
}

QString weaker(const QString& preset, const EngineStrengthPreset::Capability& cap)
{
    return neighbour(preset, -1, cap);
}

void addResult(const QString& preset, bool humanWon)
{
    if (preset.isEmpty() || preset == QLatin1String(EngineStrengthPreset::kMaxPresetId)) return;
    QStringList results = GameSettings::strengthResults();
    results.append(preset + (humanWon ? kWon : kLost));
    while (results.size() > kMaxResults) results.removeFirst();
    GameSettings::strengthResults.set(results);
}

std::optional<Advice> advice(const EngineStrengthPreset::Capability& cap)
{
    if (!cap.supported) return std::nullopt;
    const QStringList results = GameSettings::strengthResults();
    if (results.isEmpty()) {
        const QString first = presetOf(kFirstStrength);
        if (!EngineStrengthPreset::parseDanKyuValue(first, cap)) return std::nullopt;
        return Advice{first, Advice::Reason::FirstGame, {}, 0};
    }

    // 最後に指した強さで、同じ勝敗が続いている局数
    const QString& last = results.constLast();
    int streak = 0;
    for (auto it = results.crbegin(); it != results.crend() && *it == last; ++it) ++streak;
    if (streak < kStreakToMove) return std::nullopt;

    const QString played = last.chopped(1);
    const bool won = last.endsWith(kWon);
    const QString next = won ? stronger(played, cap) : weaker(played, cap);
    if (next.isEmpty()) return std::nullopt;
    return Advice{next, won ? Advice::Reason::Winning : Advice::Reason::Losing, played, streak};
}

QString adviseAfterGame(const QString& preset, bool humanWon, bool counted,
                        const EngineStrengthPreset::Capability& cap)
{
    if (counted) addResult(preset, humanWon);
    if (humanWon) return stronger(preset, cap);
    if (!counted) return {};
    const std::optional<Advice> next = advice(cap);
    return next && next->reason == Advice::Reason::Losing ? next->preset : QString();
}

} // namespace StrengthAdvisor
