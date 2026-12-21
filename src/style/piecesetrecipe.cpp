/// @file piecesetrecipe.cpp
/// @brief アプリ内駒制作レシピとプリセット・JSON 変換の実装

#include "piecesetrecipe.h"

#include "applicationfonts.h"
#include "piecebundledfont.h"
#include "piececatalogmeta.h"
#include "pieceimagesource.h"
#include "privatefileio.h"

#include <QFont>
#include <QFontDatabase>
#include <QtGlobal>

namespace {

QColor parseColorOr(const QJsonValue& value, const QColor& fallback)
{
    if (!value.isString()) return fallback;
    const QColor color(value.toString().trimmed());
    return color.isValid() ? color : fallback;
}

QString colorHex(const QColor& color)
{
    return color.isValid() ? color.name(QColor::HexRgb) : QStringLiteral("#000000");
}

int clampWeight(int weight)
{
    return qBound(100, weight, 900);
}

QString fontSourceKey(PieceSetRecipe::FontSource source)
{
    switch (source) {
    case PieceSetRecipe::FontSource::System: break;
    case PieceSetRecipe::FontSource::File: return QStringLiteral("file");
    case PieceSetRecipe::FontSource::Bundled: return QStringLiteral("bundled");
    }
    return QStringLiteral("system");
}

PieceSetRecipe::FontSource fontSourceFromKey(const QString& key)
{
    if (key == QLatin1String("file")) return PieceSetRecipe::FontSource::File;
    if (key == QLatin1String("bundled")) return PieceSetRecipe::FontSource::Bundled;
    return PieceSetRecipe::FontSource::System;
}

QString imageFitKey(PieceSetRecipe::ImageFace::Fit fit)
{
    return fit == PieceSetRecipe::ImageFace::Fit::OnSurface ? QStringLiteral("surface") : QStringLiteral("cover");
}

QString imageLabelKey(PieceSetRecipe::ImageFace::LabelPlace place)
{
    switch (place) {
    case PieceSetRecipe::ImageFace::LabelPlace::None: return QStringLiteral("none");
    case PieceSetRecipe::ImageFace::LabelPlace::Top: return QStringLiteral("top");
    case PieceSetRecipe::ImageFace::LabelPlace::Bottom: break;
    }
    return QStringLiteral("bottom");
}

/// 簡体字・繁体字のプリセットが選ぶ OS の書体の候補（前にあるものから選ぶ）。同梱の駒と同じ書体
/// （1文字駒は Noto Serif CJK SC、2文字駒は LXGW WenKai・LXGW WenKai TC）を先に、OS に付く書体を後に置く。
/// 2文字駒は楷書体を探し、無ければ宋体・明体にする
QStringList chineseFontCandidates(PieceSetRecipe::LetteringPreset preset)
{
    using Preset = PieceSetRecipe::LetteringPreset;
    QStringList simplifiedSerif = {
        QStringLiteral("Noto Serif CJK SC"), QStringLiteral("Noto Serif SC"), QStringLiteral("Source Han Serif SC"),
#ifdef Q_OS_WIN
        QStringLiteral("SimSun"),
#elif defined(Q_OS_MACOS)
        QStringLiteral("Songti SC"), QStringLiteral("STSong"),
#endif
    };
    QStringList traditionalSerif = {
        QStringLiteral("Noto Serif CJK TC"), QStringLiteral("Noto Serif TC"), QStringLiteral("Source Han Serif TC"),
#ifdef Q_OS_WIN
        QStringLiteral("PMingLiU"), QStringLiteral("MingLiU"),
#elif defined(Q_OS_MACOS)
        QStringLiteral("Songti TC"),
#endif
    };
    switch (preset) {
    case Preset::OneCharChineseSimplified:
        return simplifiedSerif;
    case Preset::TwoCharChineseSimplified:
        return QStringList{
            QStringLiteral("LXGW WenKai"),
#ifdef Q_OS_WIN
            QStringLiteral("KaiTi"),
#elif defined(Q_OS_MACOS)
            QStringLiteral("Kaiti SC"), QStringLiteral("STKaiti"),
#endif
        } + simplifiedSerif;
    case Preset::TwoCharChineseTraditional:
        return QStringList{
            QStringLiteral("LXGW WenKai TC"),
#ifdef Q_OS_WIN
            QStringLiteral("DFKai-SB"),
#elif defined(Q_OS_MACOS)
            QStringLiteral("Kaiti TC"), QStringLiteral("BiauKai"),
#endif
        } + traditionalSerif;
    case Preset::OneCharStandard:
    case Preset::OneCharSimplified:
    case Preset::TwoCharShinjitai:
    case Preset::TwoCharShinjitaiOneProm:
    case Preset::TwoCharKyujitai:
    case Preset::Count:
        break;
    }
    return {};
}

/// 簡体字・繁体字のプリセットが選びうる書体か
bool isChineseCandidateFamily(const QString& family)
{
    using Preset = PieceSetRecipe::LetteringPreset;
    for (const Preset preset : {Preset::OneCharChineseSimplified, Preset::TwoCharChineseSimplified,
                                Preset::TwoCharChineseTraditional}) {
        if (chineseFontCandidates(preset).contains(family, Qt::CaseInsensitive)) return true;
    }
    return false;
}

} // namespace

void PieceSetRecipe::ImageFace::resetPlacement()
{
    scalePercent = 100;
    offsetXPercent = 0;
    offsetYPercent = 0;
}

QJsonObject PieceSetRecipe::ImageFace::toJson(const QString& sourceFileName) const
{
    QJsonObject obj;
    obj[QStringLiteral("fit")] = imageFitKey(fit);
    obj[QStringLiteral("scale")] = qBound(kMinScalePercent, scalePercent, kMaxScalePercent);
    obj[QStringLiteral("offsetX")] = qBound(kMinOffsetPercent, offsetXPercent, kMaxOffsetPercent);
    obj[QStringLiteral("offsetY")] = qBound(kMinOffsetPercent, offsetYPercent, kMaxOffsetPercent);
    obj[QStringLiteral("label")] = imageLabelKey(label);
    obj[QStringLiteral("labelSize")] = qBound(kMinLabelSizePercent, labelSizePercent, kMaxLabelSizePercent);
    obj[QStringLiteral("uprightForGote")] = uprightForGote;
    if (!sourceFileName.isEmpty()) obj[QStringLiteral("source")] = sourceFileName;
    return obj;
}

PieceSetRecipe::ImageFace PieceSetRecipe::ImageFace::fromJson(const QJsonObject& obj)
{
    ImageFace face;
    face.declared = true;
    face.fit = obj.value(QStringLiteral("fit")).toString() == QLatin1String("surface") ? Fit::OnSurface : Fit::Cover;
    face.scalePercent =
        qBound(kMinScalePercent, obj.value(QStringLiteral("scale")).toInt(face.scalePercent), kMaxScalePercent);
    face.offsetXPercent =
        qBound(kMinOffsetPercent, obj.value(QStringLiteral("offsetX")).toInt(0), kMaxOffsetPercent);
    face.offsetYPercent =
        qBound(kMinOffsetPercent, obj.value(QStringLiteral("offsetY")).toInt(0), kMaxOffsetPercent);
    const QString labelKey = obj.value(QStringLiteral("label")).toString();
    face.label = labelKey == QLatin1String("none") ? LabelPlace::None
        : labelKey == QLatin1String("top") ? LabelPlace::Top
        : LabelPlace::Bottom;
    face.labelSizePercent = qBound(kMinLabelSizePercent,
                                   obj.value(QStringLiteral("labelSize")).toInt(face.labelSizePercent),
                                   kMaxLabelSizePercent);
    face.uprightForGote = obj.value(QStringLiteral("uprightForGote")).toBool(false);
    return face;
}

bool PieceSetRecipe::hasImageFaces() const
{
    for (const ImageFace& face : imageFaces) {
        if (face.hasImage()) return true;
    }
    return false;
}

QString PieceSetRecipe::defaultFontFamily()
{
    const QStringList installed = QFontDatabase::families();
    const QStringList preferred = {
#ifdef Q_OS_WIN
        QStringLiteral("Yu Mincho"),
        QStringLiteral("BIZ UDPMincho"),
        QStringLiteral("MS PMincho"),
        QStringLiteral("Yu Gothic UI"),
        QStringLiteral("Meiryo"),
#elif defined(Q_OS_MACOS)
        QStringLiteral("Hiragino Mincho ProN"),
        QStringLiteral("YuMincho"),
        QStringLiteral("Klee"),
        QStringLiteral("Hiragino Sans"),
#endif
        QStringLiteral("Noto Serif CJK JP"),
        QStringLiteral("Noto Serif JP"),
        QStringLiteral("Source Han Serif JP"),
        QStringLiteral("IPAexMincho"),
        QStringLiteral("IPAMincho"),
        QStringLiteral("TakaoMincho"),
        QStringLiteral("Noto Sans CJK JP"),
        QStringLiteral("Noto Sans JP"),
        QStringLiteral("Source Han Sans JP"),
        QStringLiteral("IPAexGothic"),
        QStringLiteral("IPAGothic"),
        QStringLiteral("TakaoGothic"),
    };
    for (const QString& family : preferred) {
        if (installed.contains(family, Qt::CaseInsensitive)) return family;
    }
    const QStringList japanese = QFontDatabase::families(QFontDatabase::Japanese);
    if (!japanese.isEmpty()) return japanese.first();
    const QString appFamily = ApplicationFonts::japaneseFont(QFont()).family();
    if (!appFamily.isEmpty()) return appFamily;
    return QFont().family();
}

PieceSetRecipe PieceSetRecipe::defaultRecipe()
{
    PieceSetRecipe recipe;
    recipe.fontFamily = defaultFontFamily();
    recipe.fontWeight = QFont::Medium;
    recipe.applyLetteringPreset(LetteringPreset::OneCharStandard);
    return recipe;
}

QString PieceSetRecipe::pieceId(int index)
{
    return PieceCatalogMeta::pieceId(index);
}

int PieceSetRecipe::indexOfPieceId(const QString& pieceId)
{
    return PieceCatalogMeta::indexOfId(pieceId);
}

bool PieceSetRecipe::isPromotedPiece(int index)
{
    return PieceCatalogMeta::isPromoted(index);
}

QString PieceSetRecipe::pieceDisplayName(int index)
{
    return PieceCatalogMeta::displayName(index);
}

QString PieceSetRecipe::grainPatternKey(GrainPattern pattern)
{
    switch (pattern) {
    case GrainPattern::None: return QStringLiteral("none");
    case GrainPattern::Straight: return QStringLiteral("straight");
    case GrainPattern::Tiger: return QStringLiteral("tiger");
    case GrainPattern::Silk: return QStringLiteral("silk");
    case GrainPattern::Flow: return QStringLiteral("flow");
    case GrainPattern::Curl: return QStringLiteral("curl");
    case GrainPattern::Count: break;
    }
    return QStringLiteral("straight");
}

PieceSetRecipe::GrainPattern PieceSetRecipe::grainPatternFromKey(const QString& key)
{
    const QString lower = key.trimmed().toLower();
    if (lower == QLatin1String("none")) return GrainPattern::None;
    if (lower == QLatin1String("straight")) return GrainPattern::Straight;
    if (lower == QLatin1String("tiger")) return GrainPattern::Tiger;
    if (lower == QLatin1String("silk")) return GrainPattern::Silk;
    if (lower == QLatin1String("flow")) return GrainPattern::Flow;
    if (lower == QLatin1String("curl")) return GrainPattern::Curl;
    return GrainPattern::Straight;
}

QString PieceSetRecipe::grainPatternDisplayName(GrainPattern pattern)
{
    switch (pattern) {
    case GrainPattern::None: return tr("なし");
    case GrainPattern::Straight: return tr("糸柾（縦木目）");
    case GrainPattern::Tiger: return tr("虎斑");
    case GrainPattern::Silk: return tr("絹虎斑");
    case GrainPattern::Flow: return tr("流れ斑");
    case GrainPattern::Curl: return tr("杢（うねり）");
    case GrainPattern::Count: break;
    }
    return {};
}

QString PieceSetRecipe::letteringPresetName(LetteringPreset preset)
{
    switch (preset) {
    case LetteringPreset::OneCharStandard: return tr("1文字駒（標準）");
    case LetteringPreset::OneCharSimplified: return tr("1文字駒（竜）");
    case LetteringPreset::TwoCharShinjitai: return tr("2文字駒（新字体）");
    case LetteringPreset::TwoCharShinjitaiOneProm: return tr("2文字駒（新字体・成駒1文字）");
    case LetteringPreset::TwoCharKyujitai: return tr("2文字駒（旧字体）");
    case LetteringPreset::OneCharChineseSimplified: return tr("1文字駒（簡体字）");
    case LetteringPreset::TwoCharChineseSimplified: return tr("2文字駒（簡体字）");
    case LetteringPreset::TwoCharChineseTraditional: return tr("2文字駒（繁体字）");
    case LetteringPreset::Count: break;
    }
    return {};
}

std::array<QString, PieceSetRecipe::kPieceCount> PieceSetRecipe::letteringPresetLabels(LetteringPreset preset)
{
    auto fromUtf8 = [](const std::array<const char*, kPieceCount>& raw) {
        std::array<QString, kPieceCount> out;
        for (std::size_t i = 0; i < kPieceCount; ++i) out[i] = QString::fromUtf8(raw[i]);
        return out;
    };
    switch (preset) {
    case LetteringPreset::OneCharStandard:
        return fromUtf8({"歩", "香", "桂", "銀", "金", "角", "飛", "王", "玉",
                         "と", "杏", "圭", "全", "馬", "龍"});
    case LetteringPreset::OneCharSimplified:
        return fromUtf8({"歩", "香", "桂", "銀", "金", "角", "飛", "王", "玉",
                         "と", "杏", "圭", "全", "馬", "竜"});
    case LetteringPreset::TwoCharShinjitai:
        return fromUtf8({"歩兵", "香車", "桂馬", "銀将", "金将", "角行", "飛車", "王将", "玉将",
                         "と金", "成香", "成桂", "成銀", "龍馬", "龍王"});
    case LetteringPreset::TwoCharShinjitaiOneProm:
        return fromUtf8({"歩兵", "香車", "桂馬", "銀将", "金将", "角行", "飛車", "王将", "玉将",
                         "と", "杏", "圭", "全", "馬", "龍"});
    case LetteringPreset::TwoCharKyujitai:
        return fromUtf8({"步兵", "香車", "桂馬", "銀將", "金將", "角行", "飛車", "王將", "玉將",
                         "と金", "成香", "成桂", "成銀", "龍馬", "龍王"});
    // 中国語の字は、中国語の画面の指し手の表記（KifuPresentation::kanji）と同じ。と金は「と」のまま
    case LetteringPreset::OneCharChineseSimplified:
        return fromUtf8({"步", "香", "桂", "银", "金", "角", "飞", "王", "玉",
                         "と", "杏", "圭", "全", "马", "龙"});
    case LetteringPreset::TwoCharChineseSimplified:
        return fromUtf8({"步兵", "香车", "桂马", "银将", "金将", "角行", "飞车", "王将", "玉将",
                         "と", "杏", "圭", "全", "马", "龙"});
    case LetteringPreset::TwoCharChineseTraditional:
        return fromUtf8({"步兵", "香車", "桂馬", "銀將", "金將", "角行", "飛車", "王將", "玉將",
                         "と", "杏", "圭", "全", "馬", "龍"});
    case LetteringPreset::Count: break;
    }
    return letteringPresetLabels(LetteringPreset::OneCharStandard);
}

bool PieceSetRecipe::isTwoCharPreset(LetteringPreset preset)
{
    switch (preset) {
    case LetteringPreset::TwoCharShinjitai:
    case LetteringPreset::TwoCharShinjitaiOneProm:
    case LetteringPreset::TwoCharKyujitai:
    case LetteringPreset::TwoCharChineseSimplified:
    case LetteringPreset::TwoCharChineseTraditional:
        return true;
    case LetteringPreset::OneCharStandard:
    case LetteringPreset::OneCharSimplified:
    case LetteringPreset::OneCharChineseSimplified:
    case LetteringPreset::Count:
        break;
    }
    return false;
}

bool PieceSetRecipe::isChinesePreset(LetteringPreset preset)
{
    switch (preset) {
    case LetteringPreset::OneCharChineseSimplified:
    case LetteringPreset::TwoCharChineseSimplified:
    case LetteringPreset::TwoCharChineseTraditional:
        return true;
    case LetteringPreset::OneCharStandard:
    case LetteringPreset::OneCharSimplified:
    case LetteringPreset::TwoCharShinjitai:
    case LetteringPreset::TwoCharShinjitaiOneProm:
    case LetteringPreset::TwoCharKyujitai:
    case LetteringPreset::Count:
        break;
    }
    return false;
}

QString PieceSetRecipe::chineseFontFamily(LetteringPreset preset)
{
    const QStringList candidates = chineseFontCandidates(preset);
    if (candidates.isEmpty()) return {};
    const QStringList installed = QFontDatabase::families();
    for (const QString& family : candidates) {
        for (const QString& name : installed) {
            if (name.compare(family, Qt::CaseInsensitive) == 0) return name;
        }
    }
    return {};
}

void PieceSetRecipe::applyLetteringPreset(LetteringPreset preset)
{
    labels = letteringPresetLabels(preset);
    if (fontSource == FontSource::File) return;

    if (isChinesePreset(preset)) {
        // 同梱の楷書体は日本語の書体で、簡体字を持たず「步」を「歩」と同じ形で描くので使わない
        const bool wasBundled = fontSource == FontSource::Bundled;
        fontSource = FontSource::System;
        if (const QString family = chineseFontFamily(preset); !family.isEmpty()) fontFamily = family;
        if (isTwoCharPreset(preset)) {
            thickening = kBundledFontThickening;
        } else if (wasBundled) {
            thickening = 0;
        }
        return;
    }
    if (isChineseCandidateFamily(fontFamily)) fontFamily = defaultFontFamily();

    if (isTwoCharPreset(preset)) {
        if (PieceBundledFont::isAvailable()) {
            fontSource = FontSource::Bundled;
            thickening = kBundledFontThickening;
        }
    } else if (fontSource == FontSource::Bundled) {
        fontSource = FontSource::System;
        thickening = 0;
    }
}

QList<PieceSetRecipe::SurfacePreset> PieceSetRecipe::surfacePresets()
{
    struct RawPreset {
        const char* id;
        const char* name;
        const char* top;
        const char* bottom;
        const char* edge;
        const char* ink;
        const char* promoted;
        const char* grain;
        GrainPattern pattern;
        double density;
        bool gradient;
    };
    constexpr RawPreset kPresets[] = {
        {"wood_straight", QT_TRANSLATE_NOOP("PieceSetRecipe", "糸柾（標準）"),
         "#f9e8be", "#dbbd83", "#947544", "#252017", "#9f2729", "#927044", GrainPattern::Straight, 0.09, true},
        {"torafu_light", QT_TRANSLATE_NOOP("PieceSetRecipe", "淡虎斑"),
         "#ffedc3", "#dfb775", "#987040", "#211810", "#aa1e21", "#895725", GrainPattern::Tiger, 0.115, true},
        {"torafu_silk", QT_TRANSLATE_NOOP("PieceSetRecipe", "絹虎斑"),
         "#fff1d4", "#e6c78f", "#9a8055", "#272014", "#a3262b", "#896942", GrainPattern::Silk, 0.085, true},
        {"torafu_amber", QT_TRANSLATE_NOOP("PieceSetRecipe", "飴虎斑"),
         "#f7dfa7", "#c99048", "#866036", "#25190e", "#912127", "#74451f", GrainPattern::Tiger, 0.135, true},
        {"torafu_red", QT_TRANSLATE_NOOP("PieceSetRecipe", "紅虎斑"),
         "#f6dec0", "#c7936b", "#916548", "#2c1c16", "#931c27", "#885232", GrainPattern::Flow, 0.105, true},
        {"torafu_gold", QT_TRANSLATE_NOOP("PieceSetRecipe", "山吹虎斑"),
         "#f8e2ad", "#d2aa60", "#8e6d33", "#292012", "#992429", "#80612d", GrainPattern::Flow, 0.125, true},
        {"wood_pale", QT_TRANSLATE_NOOP("PieceSetRecipe", "白木"),
         "#fff5db", "#e6d3a8", "#a2916c", "#26231c", "#a12b30", "#9a845e", GrainPattern::Straight, 0.055, true},
        {"wood_amber", QT_TRANSLATE_NOOP("PieceSetRecipe", "飴柾"),
         "#f3d79d", "#c99b53", "#856333", "#251c11", "#8e2028", "#8b5e2f", GrainPattern::Straight, 0.095, true},
        {"wood_bamboo", QT_TRANSLATE_NOOP("PieceSetRecipe", "笹杢"),
         "#f4e5bc", "#cbbb88", "#837451", "#25251a", "#952b30", "#76805a", GrainPattern::Flow, 0.075, true},
        {"wood_walnut", QT_TRANSLATE_NOOP("PieceSetRecipe", "胡桃"),
         "#e9cfac", "#bd986b", "#826443", "#271c13", "#8a1e26", "#805538", GrainPattern::Curl, 0.085, true},
        {"tint_linen", QT_TRANSLATE_NOOP("PieceSetRecipe", "生成り"),
         "#fff7e5", "#e6d8b8", "#a49775", "#29261d", "#a02c31", "#9a8d71", GrainPattern::Straight, 0.035, true},
        {"tint_sakura", QT_TRANSLATE_NOOP("PieceSetRecipe", "薄桜"),
         "#fcf0e3", "#e6c6b5", "#a88775", "#35251f", "#9c263c", "#a67d68", GrainPattern::Silk, 0.035, true},
        {"tint_celadon", QT_TRANSLATE_NOOP("PieceSetRecipe", "青磁"),
         "#eaf0d9", "#b6c5a4", "#798b6a", "#21342b", "#923e35", "#758a6a", GrainPattern::Straight, 0.045, true},
        {"tint_moon", QT_TRANSLATE_NOOP("PieceSetRecipe", "月白"),
         "#f4f2e8", "#ccd5cd", "#89998f", "#23332e", "#993b39", "#8e9d95", GrainPattern::Silk, 0.035, true},
        {"tint_wisteria", QT_TRANSLATE_NOOP("PieceSetRecipe", "藤鼠"),
         "#f5eee9", "#ccc1ce", "#958298", "#342636", "#982c48", "#928297", GrainPattern::Straight, 0.035, true},
        {"deep_ebony", QT_TRANSLATE_NOOP("PieceSetRecipe", "黒檀"),
         "#51443a", "#2b2520", "#a28c69", "#f7e5bc", "#ffa59b", "#c4a47c", GrainPattern::Straight, 0.075, true},
        {"deep_navy", QT_TRANSLATE_NOOP("PieceSetRecipe", "鉄紺"),
         "#354957", "#1e2d39", "#829092", "#f0e6cb", "#ffb3a3", "#9caeb5", GrainPattern::Silk, 0.05, true},
        {"deep_green", QT_TRANSLATE_NOOP("PieceSetRecipe", "深緑"),
         "#415547", "#23372d", "#8c9c79", "#f4e7bf", "#ffb39d", "#abb797", GrainPattern::Straight, 0.07, true},
        {"deep_grape", QT_TRANSLATE_NOOP("PieceSetRecipe", "葡萄"),
         "#59404a", "#382833", "#a58b91", "#f6e4ce", "#ffb5b3", "#c0a1aa", GrainPattern::Silk, 0.05, true},
        {"deep_gold", QT_TRANSLATE_NOOP("PieceSetRecipe", "墨金"),
         "#393935", "#1e2220", "#9f8958", "#f1d587", "#ffaaa0", "#b4a175", GrainPattern::Straight, 0.045, true},
        {"flat_plain", QT_TRANSLATE_NOOP("PieceSetRecipe", "無地（単色・木目なし）"),
         "#f8ebd2", "#f8ebd2", "#8e7348", "#1d1a16", "#b22222", "#927044", GrainPattern::None, 0.0, false},
    };
    QList<SurfacePreset> result;
    result.reserve(static_cast<qsizetype>(std::size(kPresets)));
    for (const RawPreset& raw : kPresets) {
        SurfacePreset p;
        p.id = QString::fromLatin1(raw.id);
        p.name = tr(raw.name);
        p.surfaceTop = QColor(QString::fromLatin1(raw.top));
        p.surfaceBottom = QColor(QString::fromLatin1(raw.bottom));
        p.edgeColor = QColor(QString::fromLatin1(raw.edge));
        p.inkColor = QColor(QString::fromLatin1(raw.ink));
        p.promotedColor = QColor(QString::fromLatin1(raw.promoted));
        p.grainColor = QColor(QString::fromLatin1(raw.grain));
        p.grainPattern = raw.pattern;
        p.grainDensity = raw.density;
        p.useGradient = raw.gradient;
        result.append(p);
    }
    return result;
}

void PieceSetRecipe::applySurfacePreset(const SurfacePreset& preset)
{
    useGradient = preset.useGradient;
    surfaceTop = preset.surfaceTop;
    surfaceBottom = preset.surfaceBottom;
    edgeColor = preset.edgeColor;
    inkColor = preset.inkColor;
    promotedColor = preset.promotedColor;
    grainColor = preset.grainColor;
    grainPattern = preset.grainPattern;
    grainDensity = preset.grainDensity;
}

CustomPiecePack::Metadata PieceSetRecipe::toMetadata() const
{
    CustomPiecePack::Metadata meta;
    meta.name = name.trimmed();
    meta.author = author.trimmed();
    meta.license = license.trimmed();
    meta.description = description.trimmed();
    meta.hasGeneratorRecipe = true;
    meta.generator = toGeneratorJson();
    return meta;
}

QJsonObject PieceSetRecipe::toGeneratorJson() const
{
    QJsonObject fontObj;
    fontObj[QStringLiteral("source")] = fontSourceKey(fontSource);
    fontObj[QStringLiteral("family")] = fontFamily;
    fontObj[QStringLiteral("weight")] = clampWeight(fontWeight);
    if (!fontFilePath.isEmpty()) fontObj[QStringLiteral("filePath")] = fontFilePath;

    QJsonObject labelsObj;
    for (int i = 0; i < kPieceCount; ++i) {
        labelsObj[pieceId(i)] = labels[static_cast<std::size_t>(i)];
    }

    QJsonObject layoutObj;
    layoutObj[QStringLiteral("fontSizePercent")] = qBound(kMinFontSizePercent, fontSizePercent, kMaxFontSizePercent);
    layoutObj[QStringLiteral("aspectRatioPercent")] =
        qBound(kMinAspectRatioPercent, aspectRatioPercent, kMaxAspectRatioPercent);
    layoutObj[QStringLiteral("twoCharSpacingPercent")] =
        qBound(kMinTwoCharSpacingPercent, twoCharSpacingPercent, kMaxTwoCharSpacingPercent);
    layoutObj[QStringLiteral("verticalOffsetPercent")] =
        qBound(kMinVerticalOffsetPercent, verticalOffsetPercent, kMaxVerticalOffsetPercent);
    layoutObj[QStringLiteral("thickening")] = qBound(kMinThickening, thickening, kMaxThickening);

    QJsonObject surfaceObj;
    surfaceObj[QStringLiteral("useGradient")] = useGradient;
    surfaceObj[QStringLiteral("top")] = colorHex(surfaceTop);
    surfaceObj[QStringLiteral("bottom")] = colorHex(surfaceBottom);
    surfaceObj[QStringLiteral("edge")] = colorHex(edgeColor);
    surfaceObj[QStringLiteral("edgeWidth")] = qBound(kMinEdgeWidth, edgeWidth, kMaxEdgeWidth);
    surfaceObj[QStringLiteral("ink")] = colorHex(inkColor);
    surfaceObj[QStringLiteral("promoted")] = colorHex(promotedColor);

    QJsonObject grainObj;
    grainObj[QStringLiteral("pattern")] = grainPatternKey(grainPattern);
    grainObj[QStringLiteral("color")] = colorHex(grainColor);
    grainObj[QStringLiteral("density")] = qBound(kMinGrainDensity, grainDensity, kMaxGrainDensity);

    QJsonObject root;
    root[QStringLiteral("version")] = kGeneratorVersion;
    root[QStringLiteral("font")] = fontObj;
    root[QStringLiteral("labels")] = labelsObj;
    root[QStringLiteral("layout")] = layoutObj;
    root[QStringLiteral("surface")] = surfaceObj;
    root[QStringLiteral("grain")] = grainObj;

    // 画像の駒（画像のある駒だけ。元画像のファイル名は見るためのもので、読むときは決まった名前を探す）
    QJsonObject imagesObj;
    for (int i = 0; i < kPieceCount; ++i) {
        const ImageFace& face = imageFaces[static_cast<std::size_t>(i)];
        if (!face.hasImage()) continue;
        imagesObj[pieceId(i)] = face.toJson(
            face.source.isNull() ? QString() : PieceImageSource::storedFileName(pieceId(i), face.source));
    }
    if (!imagesObj.isEmpty()) root[QStringLiteral("images")] = imagesObj;
    return root;
}

bool PieceSetRecipe::isSafeFontFilePath(const QString& path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty() || PrivateFileIO::isUncLikePath(trimmed)) return false;
    for (const QChar ch : trimmed) {
        if (ch == QChar(u'\0') || ch.unicode() < 0x20 || ch.unicode() == 0x7F) return false;
    }
    const QString normalized = QString(trimmed).replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QStringList segments = normalized.split(QLatin1Char('/'));
    return !segments.contains(QStringLiteral(".."));
}

std::optional<PieceSetRecipe> PieceSetRecipe::fromGeneratorJson(const QJsonObject& obj,
                                                                const CustomPiecePack::Metadata& metadata)
{
    if (obj.value(QStringLiteral("version")).toInt(0) != kGeneratorVersion) return std::nullopt;

    PieceSetRecipe recipe = defaultRecipe();
    recipe.name = metadata.name;
    recipe.author = metadata.author;
    recipe.license = metadata.license;
    recipe.description = metadata.description;

    const QJsonObject fontObj = obj.value(QStringLiteral("font")).toObject();
    recipe.fontSource = fontSourceFromKey(fontObj.value(QStringLiteral("source")).toString());
    const QString family = fontObj.value(QStringLiteral("family")).toString().trimmed();
    if (!family.isEmpty()) recipe.fontFamily = family;
    recipe.fontWeight = clampWeight(fontObj.value(QStringLiteral("weight")).toInt(recipe.fontWeight));
    const QString rawFontPath = fontObj.value(QStringLiteral("filePath")).toString().trimmed();
    if (!rawFontPath.isEmpty()) {
        if (isSafeFontFilePath(rawFontPath)) {
            recipe.fontFilePath = rawFontPath;
        } else {
            // 不正パス（UNC・「..」・制御文字等）は破棄しシステム書体へ安全フォールバック（H2）
            recipe.fontFilePath.clear();
            if (recipe.fontSource == FontSource::File) recipe.fontSource = FontSource::System;
        }
    }

    const QJsonObject labelsObj = obj.value(QStringLiteral("labels")).toObject();
    for (int i = 0; i < kPieceCount; ++i) {
        const QJsonValue val = labelsObj.value(pieceId(i));
        if (!val.isString()) continue;
        QString label;
        const QString raw = val.toString().trimmed();
        label.reserve(qMin(raw.size(), static_cast<qsizetype>(kMaxPieceLabelLength)));
        for (const QChar ch : raw) {
            if (ch.unicode() < 0x20 || ch.unicode() == 0x7F) continue;
            label.append(ch);
            if (label.size() >= kMaxPieceLabelLength) break;
        }
        if (!label.isEmpty()) {
            recipe.labels[static_cast<std::size_t>(i)] = label;
        }
    }

    const QJsonObject layoutObj = obj.value(QStringLiteral("layout")).toObject();
    recipe.fontSizePercent = qBound(kMinFontSizePercent,
                                    layoutObj.value(QStringLiteral("fontSizePercent")).toInt(recipe.fontSizePercent),
                                    kMaxFontSizePercent);
    recipe.aspectRatioPercent =
        qBound(kMinAspectRatioPercent,
               layoutObj.value(QStringLiteral("aspectRatioPercent")).toInt(recipe.aspectRatioPercent),
               kMaxAspectRatioPercent);
    recipe.twoCharSpacingPercent =
        qBound(kMinTwoCharSpacingPercent,
               layoutObj.value(QStringLiteral("twoCharSpacingPercent")).toInt(recipe.twoCharSpacingPercent),
               kMaxTwoCharSpacingPercent);
    recipe.verticalOffsetPercent =
        qBound(kMinVerticalOffsetPercent,
               layoutObj.value(QStringLiteral("verticalOffsetPercent")).toInt(recipe.verticalOffsetPercent),
               kMaxVerticalOffsetPercent);
    recipe.thickening = qBound(kMinThickening,
                               layoutObj.value(QStringLiteral("thickening")).toInt(recipe.thickening),
                               kMaxThickening);

    const QJsonObject surfaceObj = obj.value(QStringLiteral("surface")).toObject();
    recipe.useGradient = surfaceObj.value(QStringLiteral("useGradient")).toBool(recipe.useGradient);
    recipe.surfaceTop = parseColorOr(surfaceObj.value(QStringLiteral("top")), recipe.surfaceTop);
    recipe.surfaceBottom = parseColorOr(surfaceObj.value(QStringLiteral("bottom")), recipe.surfaceBottom);
    recipe.edgeColor = parseColorOr(surfaceObj.value(QStringLiteral("edge")), recipe.edgeColor);
    recipe.edgeWidth = qBound(kMinEdgeWidth,
                              surfaceObj.value(QStringLiteral("edgeWidth")).toDouble(recipe.edgeWidth),
                              kMaxEdgeWidth);
    recipe.inkColor = parseColorOr(surfaceObj.value(QStringLiteral("ink")), recipe.inkColor);
    recipe.promotedColor = parseColorOr(surfaceObj.value(QStringLiteral("promoted")), recipe.promotedColor);

    const QJsonObject grainObj = obj.value(QStringLiteral("grain")).toObject();
    recipe.grainPattern = grainPatternFromKey(grainObj.value(QStringLiteral("pattern")).toString());
    recipe.grainColor = parseColorOr(grainObj.value(QStringLiteral("color")), recipe.grainColor);
    recipe.grainDensity = qBound(kMinGrainDensity,
                                 grainObj.value(QStringLiteral("density")).toDouble(recipe.grainDensity),
                                 kMaxGrainDensity);

    const QJsonObject imagesObj = obj.value(QStringLiteral("images")).toObject();
    for (int i = 0; i < kPieceCount; ++i) {
        const QJsonValue val = imagesObj.value(pieceId(i));
        if (val.isObject()) recipe.imageFaces[static_cast<std::size_t>(i)] = ImageFace::fromJson(val.toObject());
    }
    return recipe;
}
