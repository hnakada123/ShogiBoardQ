/// @file enginestrengthpreset.cpp
/// @brief 対局開始画面用のエンジン棋力（段級位）プリセット判定と USI オプション変換の実装

#include "enginestrengthpreset.h"

#include <QCoreApplication>
#include <QtGlobal>

#include "engineprofilestore.h"

namespace EngineStrengthPreset {

namespace {

inline constexpr char kLimitStrengthOption[] = "USI_LimitStrength";
inline constexpr char kStrengthOption[] = "USI_Strength";
inline constexpr int kMaxSupportedDan = 9;
inline constexpr int kMaxSupportedKyu = 15;
inline constexpr int kMaxDanScaleUpperBound = 20;

QString danLabel(int dan)
{
    switch (dan) {
    case 1: return QCoreApplication::translate("EngineStrengthPreset", "初段");
    case 2: return QCoreApplication::translate("EngineStrengthPreset", "二段");
    case 3: return QCoreApplication::translate("EngineStrengthPreset", "三段");
    case 4: return QCoreApplication::translate("EngineStrengthPreset", "四段");
    case 5: return QCoreApplication::translate("EngineStrengthPreset", "五段");
    case 6: return QCoreApplication::translate("EngineStrengthPreset", "六段");
    case 7: return QCoreApplication::translate("EngineStrengthPreset", "七段");
    case 8: return QCoreApplication::translate("EngineStrengthPreset", "八段");
    case 9: return QCoreApplication::translate("EngineStrengthPreset", "九段");
    default: return QCoreApplication::translate("EngineStrengthPreset", "%1段").arg(dan);
    }
}

QString kyuLabel(int kyu)
{
    return QCoreApplication::translate("EngineStrengthPreset", "%1級").arg(kyu);
}

} // namespace

Capability inspect(const QList<EngineOption>& options)
{
    bool hasLimitCheck = false;
    bool hasStrengthSpin = false;
    int minVal = 0;
    int maxVal = 0;

    for (const EngineOption& opt : options) {
        if (opt.name == QLatin1String(kLimitStrengthOption)
            && opt.type == QLatin1String(EngineOption::kTypeCheck)) {
            hasLimitCheck = true;
        } else if (opt.name == QLatin1String(kStrengthOption)
                   && opt.type == QLatin1String(EngineOption::kTypeSpin)) {
            bool minOk = false;
            bool maxOk = false;
            const int parsedMin = opt.min.toInt(&minOk);
            const int parsedMax = opt.max.toInt(&maxOk);
            // Elo スケール（例: 1320..3190）を除外し、負数が級・正数が段の段級位スケールのみ対象とする
            if (minOk && maxOk && parsedMin <= -1 && parsedMax >= 1 && parsedMax <= kMaxDanScaleUpperBound) {
                hasStrengthSpin = true;
                minVal = parsedMin;
                maxVal = parsedMax;
            }
        }
    }

    if (!hasLimitCheck || !hasStrengthSpin) return {};
    return {true, minVal, maxVal};
}

Capability inspectEngine(const QString& engineName)
{
    if (engineName.isEmpty()) return {};
    return inspect(EngineProfileStore::loadOptions(engineName));
}

QList<Item> items(const Capability& cap)
{
    if (!cap.supported) return {};

    QList<Item> result;
    result.append({QString(),
                   QCoreApplication::translate("EngineStrengthPreset", "エンジン設定に従う"),
                   QString()});
    const QString maxShort = QCoreApplication::translate("EngineStrengthPreset", "全力");
    result.append({QString::fromLatin1(kMaxPresetId),
                   QCoreApplication::translate("EngineStrengthPreset", "全力（棋力制限なし）"),
                   maxShort});

    const int maxDan = qMin(cap.maxStrength, kMaxSupportedDan);
    for (int dan = maxDan; dan >= 1; --dan) {
        const QString label = danLabel(dan);
        result.append({QStringLiteral("%1d").arg(dan), label, label});
    }

    const int maxKyu = qMin(-cap.minStrength, kMaxSupportedKyu);
    for (int kyu = 1; kyu <= maxKyu; ++kyu) {
        const QString label = kyuLabel(kyu);
        result.append({QStringLiteral("%1k").arg(kyu), label, label});
    }
    return result;
}

std::optional<int> parseDanKyuValue(const QString& presetId, const Capability& cap)
{
    if (!cap.supported || presetId.size() < 2) return std::nullopt;
    const QChar suffix = presetId.back();
    bool ok = false;
    const int num = QStringView(presetId).chopped(1).toInt(&ok);
    if (!ok || num < 1) return std::nullopt;

    if (suffix == QLatin1Char('d')) {
        if (num <= qMin(cap.maxStrength, kMaxSupportedDan)) return num;
        return std::nullopt;
    }
    if (suffix == QLatin1Char('k')) {
        const int strength = -num;
        if (num <= kMaxSupportedKyu && strength >= cap.minStrength) return strength;
        return std::nullopt;
    }
    return std::nullopt;
}

QList<QPair<QString, QString>> sessionOptionsFor(const QString& presetId, const QList<EngineOption>& options)
{
    if (presetId.isEmpty()) return {};
    const Capability cap = inspect(options);
    if (!cap.supported) return {};

    if (presetId == QLatin1String(kMaxPresetId)) {
        return {{QString::fromLatin1(kLimitStrengthOption), QStringLiteral("false")}};
    }
    if (const std::optional<int> strength = parseDanKyuValue(presetId, cap)) {
        return {
            {QString::fromLatin1(kLimitStrengthOption), QStringLiteral("true")},
            {QString::fromLatin1(kStrengthOption), QString::number(*strength)},
        };
    }
    return {};
}

QList<QPair<QString, QString>> sessionOptionsForEngine(const QString& presetId, const QString& engineName)
{
    if (presetId.isEmpty() || engineName.isEmpty()) return {};
    return sessionOptionsFor(presetId, EngineProfileStore::loadOptions(engineName));
}

QString shortLabelFor(const QString& presetId, const Capability& cap)
{
    if (!cap.supported || presetId.isEmpty()) return {};
    if (presetId == QLatin1String(kMaxPresetId)) {
        return QCoreApplication::translate("EngineStrengthPreset", "全力");
    }
    if (const std::optional<int> strength = parseDanKyuValue(presetId, cap)) {
        return *strength > 0 ? danLabel(*strength) : kyuLabel(-*strength);
    }
    return {};
}

QString shortLabelForEngine(const QString& presetId, const QString& engineName)
{
    if (presetId.isEmpty() || engineName.isEmpty()) return {};
    return shortLabelFor(presetId, inspectEngine(engineName));
}

} // namespace EngineStrengthPreset
