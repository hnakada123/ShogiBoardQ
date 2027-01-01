/// @file themecolors.cpp
/// @brief 画面の配色（明るい・暗い）の実装

#include "themecolors.h"

#include <QApplication>
#include <QRegularExpression>
#include <QStyleHints>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

AppTheme::Scheme s_scheme = AppTheme::Scheme::Light;

/// OKLab（L は 0〜1 の知覚的な明るさ、a・b は色合いと鮮やかさ）
struct Lab {
    double l = 0;
    double a = 0;
    double b = 0;
};

double toLinear(double value)
{
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

double toGamma(double value)
{
    return value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}

Lab toLab(const QColor& color)
{
    const double r = toLinear(color.redF());
    const double g = toLinear(color.greenF());
    const double b = toLinear(color.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}

/// 明るい配色での明るさ light に当たる、暗い配色での明るさ。白は表の地の 0.24、黒は文字の 0.95 にする。
/// 注意・エラーなど中くらいの明るさの文字も暗い地の上で読めるよう、中間は単純な反転より明るくする
double darkLightness(double light)
{
    if (light >= 0.85) return 0.24 + (1.0 - light);
    if (light >= 0.60) return 0.39 + (0.85 - light) * 1.24;
    return 0.70 + (0.60 - light) * (0.25 / 0.60);
}

/// 色が sRGB に収まるまで鮮やかさを下げて QColor にする
QColor fromLab(const Lab& lab)
{
    constexpr int kChromaSteps = 20;
    double rgb[3] = {};
    for (int step = kChromaSteps; step >= 0; --step) {
        const double chroma = static_cast<double>(step) / kChromaSteps;
        const double a = lab.a * chroma;
        const double b = lab.b * chroma;
        const double l = std::pow(lab.l + 0.3963377774 * a + 0.2158037573 * b, 3);
        const double m = std::pow(lab.l - 0.1055613458 * a - 0.0638541728 * b, 3);
        const double s = std::pow(lab.l - 0.0894841775 * a - 1.2914855480 * b, 3);
        rgb[0] = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
        rgb[1] = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
        rgb[2] = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
        if (std::all_of(std::begin(rgb), std::end(rgb), [](double v) { return v >= -0.0005 && v <= 1.0005; })) break;
    }
    const auto channel = [](double value) { return static_cast<float>(toGamma(std::clamp(value, 0.0, 1.0))); };
    return QColor::fromRgbF(channel(rgb[0]), channel(rgb[1]), channel(rgb[2]));
}

} // namespace

AppTheme::Scheme AppTheme::resolveScheme(const QString& setting)
{
    if (setting == QLatin1String("dark")) return Scheme::Dark;
    if (setting == QLatin1String("light")) return Scheme::Light;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark ? Scheme::Dark : Scheme::Light;
}

void AppTheme::setScheme(Scheme scheme)
{
    s_scheme = scheme;
    const bool systemIsDark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Windows・macOS のウィンドウの枠と、OS の部品（ファイルを選ぶ画面）の配色も合わせる
    if (systemIsDark != isDark())
        QGuiApplication::styleHints()->setColorScheme(isDark() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
#endif
    // 明るい配色どうしなら、デスクトップが決めたパレットのまま使う
    if (isDark() || systemIsDark) QApplication::setPalette(paletteFor(scheme));
}

bool AppTheme::isDark()
{
    return s_scheme == Scheme::Dark;
}

QColor AppTheme::shade(const QColor& light)
{
    if (!isDark() || !light.isValid()) return light;
    Lab lab = toLab(light);
    lab.l = darkLightness(lab.l);
    const double chroma = std::hypot(lab.a, lab.b);
    constexpr double kNeutral = 0.010;
    if (chroma < kNeutral) {
        // 無彩色は、わずかに青い灰色にそろえる
        lab.a = -0.0015;
        lab.b = -0.0075;
    } else if (lab.l < 0.40 && chroma < 0.06) {
        // 淡い色の地は、暗くすると色合いが見えにくい。鮮やかさを少し足して種類を見分けられるようにする
        const double scale = std::min(2.0, 0.06 / chroma);
        lab.a *= scale;
        lab.b *= scale;
    }
    QColor result = fromLab(lab);
    result.setAlpha(light.alpha());
    return result;
}

QString AppTheme::themed(const QString& lightStyleSheet)
{
    if (!isDark()) return lightStyleSheet;
    static const QRegularExpression hex(QStringLiteral("#(?:[0-9a-fA-F]{6}|[0-9a-fA-F]{3})(?![0-9a-zA-Z_-])"));
    QString result;
    qsizetype last = 0;
    QRegularExpressionMatchIterator it = hex.globalMatch(lightStyleSheet);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        result += QStringView(lightStyleSheet).sliced(last, match.capturedStart() - last);
        result += shade(QColor(match.captured())).name();
        last = match.capturedEnd();
    }
    result += QStringView(lightStyleSheet).sliced(last);  // QString と QStringView の + は Qt 6.7 に無い（AppImage は Qt 6.7 で作る）
    return result;
}

QPalette AppTheme::paletteFor(Scheme scheme)
{
    struct Entry {
        QPalette::ColorRole role;
        QRgb light;
        QRgb dark;
        QRgb lightDisabled;
        QRgb darkDisabled;
    };
    // 明るい配色は Fusion の既定の値
    static constexpr Entry kEntries[] = {
        {QPalette::Window, 0xffefefef, 0xff262b31, 0xffefefef, 0xff262b31},
        {QPalette::WindowText, 0xff000000, 0xffe3e7eb, 0xffbebebe, 0xff78828c},
        {QPalette::Base, 0xffffffff, 0xff1c2025, 0xffefefef, 0xff262b31},
        {QPalette::AlternateBase, 0xfff7f7f7, 0xff23272d, 0xfff7f7f7, 0xff23272d},
        {QPalette::Text, 0xff000000, 0xffe3e7eb, 0xffbebebe, 0xff78828c},
        {QPalette::Button, 0xffefefef, 0xff2a3037, 0xffefefef, 0xff262b31},
        {QPalette::ButtonText, 0xff000000, 0xffe3e7eb, 0xffbebebe, 0xff78828c},
        {QPalette::BrightText, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff},
        {QPalette::Light, 0xffffffff, 0xff424a53, 0xffffffff, 0xff3a4149},
        {QPalette::Midlight, 0xffcacaca, 0xff383f47, 0xffcacaca, 0xff32383f},
        {QPalette::Dark, 0xff9f9f9f, 0xff15181c, 0xffbebebe, 0xff1a1e22},
        {QPalette::Mid, 0xffb8b8b8, 0xff1e2227, 0xffb8b8b8, 0xff1e2227},
        {QPalette::Shadow, 0xff767676, 0xff0c0e10, 0xffb1b1b1, 0xff121518},
        {QPalette::Highlight, 0xff308cc6, 0xff2f6db3, 0xff919191, 0xff4a535d},
        {QPalette::HighlightedText, 0xffffffff, 0xffffffff, 0xffffffff, 0xffc5ccd3},
        {QPalette::Link, 0xff0000ff, 0xff7db6ff, 0xff0000ff, 0xff7db6ff},
        {QPalette::LinkVisited, 0xffff00ff, 0xffc3a5ff, 0xffff00ff, 0xffc3a5ff},
        {QPalette::ToolTipBase, 0xffffffdc, 0xff333a42, 0xffffffdc, 0xff333a42},
        {QPalette::ToolTipText, 0xff000000, 0xffe3e7eb, 0xff000000, 0xffe3e7eb},
        {QPalette::PlaceholderText, 0x80000000, 0x90e3e7eb, 0x80000000, 0x6078828c},
    };
    QPalette palette;
    for (const Entry& entry : kEntries) {
        const bool dark = scheme == Scheme::Dark;
        const QColor normal = QColor::fromRgba(dark ? entry.dark : entry.light);
        palette.setColor(QPalette::Active, entry.role, normal);
        palette.setColor(QPalette::Inactive, entry.role, normal);
        palette.setColor(QPalette::Disabled, entry.role,
                         QColor::fromRgba(dark ? entry.darkDisabled : entry.lightDisabled));
    }
    return palette;
}
