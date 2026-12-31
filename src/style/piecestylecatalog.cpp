/// @file piecestylecatalog.cpp
/// @brief 駒のセットの表と外部・カスタム駒フォルダ解決の実装

#include "piecestylecatalog.h"
#include "custompiecepack.h"
#include "executabledirectory.h"
#include "piececatalogmeta.h"
#include "piecepackrepository.h"
#include "safepackstorage.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <algorithm>
#include <iterator>
#include <optional>

using Family = PieceStyleCatalog::Family;

namespace {

struct BundledDef {
    const char* id;
    Family family;
    const char* name;
    /// 画像の置き方。false は Sente_|Gote_<駒ID>45.svg の30枚、true は駒パックの形（sente_|gote_<駒ID>.png など。
    /// カスタム駒と同じ検証で読む）
    bool pack = false;
};

// 駒のセットの表（並びは外観ダイアログの一覧の並び。分類の順に、日本語の字の駒（標準・木目と色調・2文字駒）・
// 中国語の字の駒（簡体字・繁体字）・そのほかの駒（意匠・チェス・アルファベット））
constexpr BundledDef kJapaneseDefinitions[] = {
    {"standard", Family::Standard, QT_TRANSLATE_NOOP("PieceStyleCatalog", "標準の駒")},
    {"torafu_light", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑")},
    {"torafu_silk", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑")},
    {"torafu_amber", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑")},
    {"torafu_red", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑")},
    {"torafu_gold", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑")},
    {"wood_pale", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木")},
    {"wood_classic", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "木目")},
    {"wood_amber", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾")},
    {"wood_bamboo", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢")},
    {"wood_walnut", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃")},
    {"tint_linen", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り")},
    {"tint_sakura", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜")},
    {"tint_celadon", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁")},
    {"tint_moon", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白")},
    {"tint_wisteria", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠")},
    {"deep_ebony", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀")},
    {"deep_navy", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺")},
    {"deep_green", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑")},
    {"deep_grape", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄")},
    {"deep_gold", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金")},
    // 2文字駒（表は2文字・成駒は1文字の楷書。木肌は上の20種類と同じ。tests/generate_two_char_pieces で書き出す）
    {"twochar_torafu_light", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑（2文字）")},
    {"twochar_torafu_silk", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑（2文字）")},
    {"twochar_torafu_amber", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑（2文字）")},
    {"twochar_torafu_red", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑（2文字）")},
    {"twochar_torafu_gold", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑（2文字）")},
    {"twochar_wood_straight", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "糸柾（2文字）")},
    {"twochar_wood_pale", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木（2文字）")},
    {"twochar_wood_amber", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾（2文字）")},
    {"twochar_wood_bamboo", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢（2文字）")},
    {"twochar_wood_walnut", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃（2文字）")},
    {"twochar_tint_linen", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り（2文字）")},
    {"twochar_tint_sakura", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜（2文字）")},
    {"twochar_tint_celadon", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁（2文字）")},
    {"twochar_tint_moon", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白（2文字）")},
    {"twochar_tint_wisteria", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠（2文字）")},
    {"twochar_deep_ebony", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀（2文字）")},
    {"twochar_deep_navy", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺（2文字）")},
    {"twochar_deep_green", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑（2文字）")},
    {"twochar_deep_grape", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄（2文字）")},
    {"twochar_deep_gold", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金（2文字）")},
};

constexpr BundledDef kChineseDefinitions[] = {
    // 簡体字の駒（1文字は宋体、2文字は表が2文字・成駒が1文字の楷书。字は步・飞・银・马・龙・车 が日本語の駒と違う。
    // 木肌は上の20種類と同じ。tests/generate_chinese_pieces で書き出す）
    {"simplified_torafu_light", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑（簡体字）")},
    {"simplified_torafu_silk", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑（簡体字）")},
    {"simplified_torafu_amber", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑（簡体字）")},
    {"simplified_torafu_red", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑（簡体字）")},
    {"simplified_torafu_gold", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑（簡体字）")},
    {"simplified_wood_straight", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "糸柾（簡体字）")},
    {"simplified_wood_pale", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木（簡体字）")},
    {"simplified_wood_amber", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾（簡体字）")},
    {"simplified_wood_bamboo", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢（簡体字）")},
    {"simplified_wood_walnut", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃（簡体字）")},
    {"simplified_tint_linen", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り（簡体字）")},
    {"simplified_tint_sakura", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜（簡体字）")},
    {"simplified_tint_celadon", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁（簡体字）")},
    {"simplified_tint_moon", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白（簡体字）")},
    {"simplified_tint_wisteria", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠（簡体字）")},
    {"simplified_deep_ebony", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀（簡体字）")},
    {"simplified_deep_navy", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺（簡体字）")},
    {"simplified_deep_green", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑（簡体字）")},
    {"simplified_deep_grape", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄（簡体字）")},
    {"simplified_deep_gold", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金（簡体字）")},
    {"simplified_twochar_torafu_light", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑（簡体字・2文字）")},
    {"simplified_twochar_torafu_silk", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑（簡体字・2文字）")},
    {"simplified_twochar_torafu_amber", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑（簡体字・2文字）")},
    {"simplified_twochar_torafu_red", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑（簡体字・2文字）")},
    {"simplified_twochar_torafu_gold", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑（簡体字・2文字）")},
    {"simplified_twochar_wood_straight", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "糸柾（簡体字・2文字）")},
    {"simplified_twochar_wood_pale", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木（簡体字・2文字）")},
    {"simplified_twochar_wood_amber", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾（簡体字・2文字）")},
    {"simplified_twochar_wood_bamboo", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢（簡体字・2文字）")},
    {"simplified_twochar_wood_walnut", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃（簡体字・2文字）")},
    {"simplified_twochar_tint_linen", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り（簡体字・2文字）")},
    {"simplified_twochar_tint_sakura", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜（簡体字・2文字）")},
    {"simplified_twochar_tint_celadon", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁（簡体字・2文字）")},
    {"simplified_twochar_tint_moon", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白（簡体字・2文字）")},
    {"simplified_twochar_tint_wisteria", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠（簡体字・2文字）")},
    {"simplified_twochar_deep_ebony", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀（簡体字・2文字）")},
    {"simplified_twochar_deep_navy", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺（簡体字・2文字）")},
    {"simplified_twochar_deep_green", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑（簡体字・2文字）")},
    {"simplified_twochar_deep_grape", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄（簡体字・2文字）")},
    {"simplified_twochar_deep_gold", Family::Simplified, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金（簡体字・2文字）")},
    // 繁体字の2文字駒（表は2文字・成駒は1文字の楷書。日本語の2文字駒と違う字は 步 と 將 で、アプリの繁體中文の指し手の
    // 表記（步）と台湾の標準の字（將）に合わせる。木肌は上の20種類と同じ。tests/generate_chinese_pieces で書き出す）
    {"traditional_twochar_torafu_light", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑（繁体字・2文字）")},
    {"traditional_twochar_torafu_silk", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑（繁体字・2文字）")},
    {"traditional_twochar_torafu_amber", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑（繁体字・2文字）")},
    {"traditional_twochar_torafu_red", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑（繁体字・2文字）")},
    {"traditional_twochar_torafu_gold", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑（繁体字・2文字）")},
    {"traditional_twochar_wood_straight", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "糸柾（繁体字・2文字）")},
    {"traditional_twochar_wood_pale", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木（繁体字・2文字）")},
    {"traditional_twochar_wood_amber", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾（繁体字・2文字）")},
    {"traditional_twochar_wood_bamboo", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢（繁体字・2文字）")},
    {"traditional_twochar_wood_walnut", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃（繁体字・2文字）")},
    {"traditional_twochar_tint_linen", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り（繁体字・2文字）")},
    {"traditional_twochar_tint_sakura", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜（繁体字・2文字）")},
    {"traditional_twochar_tint_celadon", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁（繁体字・2文字）")},
    {"traditional_twochar_tint_moon", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白（繁体字・2文字）")},
    {"traditional_twochar_tint_wisteria", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠（繁体字・2文字）")},
    {"traditional_twochar_deep_ebony", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀（繁体字・2文字）")},
    {"traditional_twochar_deep_navy", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺（繁体字・2文字）")},
    {"traditional_twochar_deep_green", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑（繁体字・2文字）")},
    {"traditional_twochar_deep_grape", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄（繁体字・2文字）")},
    {"traditional_twochar_deep_gold", Family::Traditional, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金（繁体字・2文字）")},
};

constexpr BundledDef kOtherDefinitions[] = {
    {"sengoku", Family::Design, QT_TRANSLATE_NOOP("PieceStyleCatalog", "戦国文字")},
    // 絵の駒（駒の制作の「画像の駒」と同じ描き方で書き出した PNG。tests/generate_picture_pieces と
    // scripts/generate_picture_pieces.py で書き出す）
    {"picture_sushi", Family::Design, QT_TRANSLATE_NOOP("PieceStyleCatalog", "すし将棋"), true},
    {"picture_space", Family::Design, QT_TRANSLATE_NOOP("PieceStyleCatalog", "宇宙将棋"), true},
    {"picture_moves", Family::Design, QT_TRANSLATE_NOOP("PieceStyleCatalog", "動き方ガイド駒"), true},
    {"chess_facet_wood", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Facet（木肌）")},
    {"chess_facet_paper", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Facet（白）")},
    {"chess_facet_slate", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Facet（墨）")},
    {"chess_atelier_wood", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Atelier（木肌）")},
    {"chess_atelier_paper", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Atelier（白）")},
    {"chess_atelier_slate", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Atelier（墨）")},
    {"chess_ribbon_wood", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Ribbon（木肌）")},
    {"chess_ribbon_paper", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Ribbon（白）")},
    {"chess_ribbon_slate", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Ribbon（墨）")},
    {"alphabet_sei_wood", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "端正（木肌）")},
    {"alphabet_sei_paper", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "端正（白）")},
    {"alphabet_sei_slate", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "端正（墨）")},
    {"alphabet_rin_wood", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "凛（木肌）")},
    {"alphabet_rin_paper", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "凛（白）")},
    {"alphabet_rin_slate", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "凛（墨）")},
    {"alphabet_sumi_wood", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨（木肌）")},
    {"alphabet_sumi_paper", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨（白）")},
    {"alphabet_sumi_slate", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨（墨）")},
};

const QList<BundledDef>& allBundledDefinitions()
{
    static const QList<BundledDef> table = [] {
        QList<BundledDef> defs(std::begin(kJapaneseDefinitions), std::end(kJapaneseDefinitions));
        defs.append(QList<BundledDef>(std::begin(kChineseDefinitions), std::end(kChineseDefinitions)));
        defs.append(QList<BundledDef>(std::begin(kOtherDefinitions), std::end(kOtherDefinitions)));
        return defs;
    }();
    return table;
}

const BundledDef* findBundledDef(const QString& id)
{
    for (const auto& def : allBundledDefinitions()) {
        if (id == QLatin1String(def.id)) return &def;
    }
    return nullptr;
}

bool hasAllBundledPieceFiles(const QString& canonicalStyleDir)
{
    const QString basePrefix = SafePackStorage::withTrailingSlash(canonicalStyleDir);
    for (const char* side : {"Sente_", "Gote_"}) {
        for (const PieceCatalogMeta::Entry& piece : PieceCatalogMeta::entries()) {
            const QString path = basePrefix + QLatin1String(side) + QLatin1String(piece.id) + QStringLiteral("45.svg");
            QString canonicalFile;
            if (!SafePackStorage::isRegularFileWithin(
                    path, canonicalStyleDir, canonicalFile, nullptr, PieceStyleCatalog::kMaxPieceImageBytes)) {
                return false;
            }
        }
    }
    return true;
}

/// 同梱の駒セットのフォルダを確かめる。駒パックの形のセットは、駒ごとの画像の場所を assetsOut に入れる
bool resolveBundledStyle(const BundledDef& def, const QString& bundledDir, QString& canonicalStyleDirOut,
                         QHash<QString, CustomPiecePack::ResolvedAsset>& assetsOut)
{
    assetsOut.clear();
    if (bundledDir.isEmpty()) return false;
    if (!SafePackStorage::isRegularDirWithin(
            QDir(bundledDir).filePath(QString::fromLatin1(def.id)), bundledDir, canonicalStyleDirOut)) {
        return false;
    }
    if (!def.pack) return hasAllBundledPieceFiles(canonicalStyleDirOut);
    // 同梱のセットは30枚そろっているものだけを使う（カスタム駒のように、後手を先手の回転で・玉を王で代えない）
    const CustomPiecePack::ValidationResult validation =
        CustomPiecePack::validateDirectoryForCatalog(canonicalStyleDirOut);
    if (!validation.valid || validation.autoRotatedGote || validation.gyokuFallsBackToOu) return false;
    assetsOut = validation.assets;
    return true;
}

const PieceStyleCatalog::Entry& standardEntry()
{
    static const PieceStyleCatalog::Entry entry = []() {
        const auto& def = allBundledDefinitions().constFirst();
        PieceStyleCatalog::Entry e;
        e.id = QString::fromLatin1(def.id);
        e.family = def.family;
        e.name = QString::fromUtf8(def.name);
        return e;
    }();
    return entry;
}

QString resolveExistingDirectory(const QString& candidate)
{
    if (!SafePackStorage::isRegularDirNoSymlink(candidate)) return {};
    const QFileInfo info(SafePackStorage::stripTrailingSlashes(candidate));
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

QString discoverBundledPiecesDirectory()
{
    const QString exeDir = ExecutableDirectory::path();
    if (exeDir.isEmpty()) return {};
    const QDir base(exeDir);
    const QStringList candidates = {
        base.filePath(QStringLiteral("../Resources/pieces")),
        base.filePath(QStringLiteral("pieces")),
        base.filePath(QStringLiteral("../share/shogiboardq/pieces")),
        base.filePath(QStringLiteral("../../share/shogiboardq/pieces")),
    };
    for (const QString& candidate : candidates) {
        const QString resolved = resolveExistingDirectory(candidate);
        if (!resolved.isEmpty()) return resolved;
    }
    return {};
}

struct CatalogState {
    bool rootsLoaded = false;
    bool fullLoaded = false;
    quint64 syncedRepoGeneration = 0;
    std::optional<QString> bundledOverride;
    QString bundledDir;
    QString canonicalCustomRoot;
    QList<PieceStyleCatalog::Entry> availableEntries;
    QHash<QString, qsizetype> entryIndexById;
    QHash<QString, std::optional<PieceStyleCatalog::Entry>> singleEntries;
    QHash<QString, QString> styleDirs;
    /// 駒パックの形のセット（カスタム駒と、同梱の絵の駒）の、駒ごとの画像の場所
    QHash<QString, QHash<QString, CustomPiecePack::ResolvedAsset>> packAssets;
};

CatalogState& state()
{
    static CatalogState s;
    return s;
}

void clearCaches(CatalogState& s)
{
    s.rootsLoaded = false;
    s.fullLoaded = false;
    s.bundledDir.clear();
    s.canonicalCustomRoot.clear();
    s.availableEntries.clear();
    s.entryIndexById.clear();
    s.singleEntries.clear();
    s.styleDirs.clear();
    s.packAssets.clear();
}

void syncWithRepository()
{
    CatalogState& s = state();
    const quint64 repoGen = PiecePackRepository::instance().generation();
    if (s.syncedRepoGeneration != repoGen) {
        clearCaches(s);
        s.syncedRepoGeneration = repoGen;
    }
}

void ensureRootsResolved()
{
    syncWithRepository();
    CatalogState& s = state();
    if (s.rootsLoaded) return;
    s.rootsLoaded = true;
    s.bundledDir = s.bundledOverride.has_value()
        ? resolveExistingDirectory(*s.bundledOverride)
        : discoverBundledPiecesDirectory();
    const QString customRoot = PiecePackRepository::instance().customPiecesDirectory();
    if (!customRoot.isEmpty() && !QFileInfo(SafePackStorage::stripTrailingSlashes(customRoot)).isSymLink()) {
        s.canonicalCustomRoot = resolveExistingDirectory(customRoot);
    } else {
        s.canonicalCustomRoot.clear();
    }
}

std::optional<PieceStyleCatalog::Entry> loadCustomPackEntry(const QString& packId, const QString& canonicalCustomRoot,
                                                            QString& canonicalPackDirOut,
                                                            QHash<QString, CustomPiecePack::ResolvedAsset>& assetsOut)
{
    if (canonicalCustomRoot.isEmpty() || packId.startsWith(QLatin1Char('.')) || !CustomPiecePack::isSafePackId(packId)) {
        return std::nullopt;
    }
    const QDir customBase(canonicalCustomRoot);
    if (!SafePackStorage::isRegularDirWithin(customBase.filePath(packId), canonicalCustomRoot, canonicalPackDirOut)) {
        return std::nullopt;
    }
    const CustomPiecePack::ValidationResult validation = CustomPiecePack::validateDirectoryForCatalog(canonicalPackDirOut);
    if (!validation.valid) return std::nullopt;

    PieceStyleCatalog::Entry entry;
    entry.id = CustomPiecePack::makeCustomStyleId(packId);
    entry.family = Family::Custom;
    entry.name = validation.metadata.name;
    entry.author = validation.metadata.author;
    entry.license = validation.metadata.license;
    entry.description = validation.metadata.description;
    entry.isCustom = true;
    entry.hasGeneratorRecipe = validation.metadata.generator.has_value();
    assetsOut = validation.assets;
    return entry;
}

void ensureFullLoaded()
{
    ensureRootsResolved();
    CatalogState& s = state();
    if (s.fullLoaded) return;

    s.availableEntries.clear();
    s.entryIndexById.clear();
    for (const auto& def : allBundledDefinitions()) {
        PieceStyleCatalog::Entry entry;
        entry.id = QString::fromLatin1(def.id);
        entry.family = def.family;
        entry.name = QString::fromUtf8(def.name);
        if (def.family == Family::Standard) {
            s.entryIndexById.insert(entry.id, s.availableEntries.size());
            s.availableEntries.append(entry);
            continue;
        }
        if (s.bundledDir.isEmpty()) continue;
        if (const auto cached = s.singleEntries.constFind(entry.id); cached != s.singleEntries.cend()) {
            if (!cached->has_value()) continue;
            s.entryIndexById.insert(entry.id, s.availableEntries.size());
            s.availableEntries.append(**cached);
            continue;
        }
        QString canonicalStyleDir;
        QHash<QString, CustomPiecePack::ResolvedAsset> assets;
        if (!resolveBundledStyle(def, s.bundledDir, canonicalStyleDir, assets)) continue;
        s.entryIndexById.insert(entry.id, s.availableEntries.size());
        s.availableEntries.append(entry);
        s.styleDirs.insert(entry.id, canonicalStyleDir);
        if (def.pack) s.packAssets.insert(entry.id, std::move(assets));
    }

    // ユーザー自作駒フォルダのスキャン（シンボリックリンク不可・有効パックのみ登録）
    if (!s.canonicalCustomRoot.isEmpty()) {
        const QDir customBase(s.canonicalCustomRoot);
        QStringList subdirs = customBase.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        std::sort(subdirs.begin(), subdirs.end(), [](const QString& a, const QString& b) {
            return QString::compare(a, b, Qt::CaseInsensitive) < 0;
        });
        for (const QString& packId : std::as_const(subdirs)) {
            if (packId.startsWith(QLatin1Char('.'))) continue;
            const QString styleId = CustomPiecePack::makeCustomStyleId(packId);
            if (const auto cached = s.singleEntries.constFind(styleId); cached != s.singleEntries.cend()) {
                if (!cached->has_value()) continue;
                s.entryIndexById.insert(styleId, s.availableEntries.size());
                s.availableEntries.append(**cached);
                continue;
            }
            QString canonicalPackDir;
            QHash<QString, CustomPiecePack::ResolvedAsset> assets;
            auto entry = loadCustomPackEntry(packId, s.canonicalCustomRoot, canonicalPackDir, assets);
            if (!entry) continue;
            s.entryIndexById.insert(entry->id, s.availableEntries.size());
            s.availableEntries.append(*entry);
            s.styleDirs.insert(entry->id, canonicalPackDir);
            s.packAssets.insert(entry->id, std::move(assets));
        }
    }
    s.singleEntries.clear();
    s.fullLoaded = true;
}

const PieceStyleCatalog::Entry* findAvailable(const QString& id)
{
    if (id == QLatin1String("standard")) return &standardEntry();
    syncWithRepository();
    CatalogState& s = state();
    if (s.fullLoaded) {
        const auto it = s.entryIndexById.constFind(id);
        return it == s.entryIndexById.cend() ? nullptr : &s.availableEntries.at(it.value());
    }
    if (const auto it = s.singleEntries.constFind(id); it != s.singleEntries.cend()) {
        return it->has_value() ? &(**it) : nullptr;
    }

    ensureRootsResolved();
    if (const BundledDef* def = findBundledDef(id)) {
        QString canonicalStyleDir;
        QHash<QString, CustomPiecePack::ResolvedAsset> assets;
        if (resolveBundledStyle(*def, s.bundledDir, canonicalStyleDir, assets)) {
            PieceStyleCatalog::Entry entry;
            entry.id = id;
            entry.family = def->family;
            entry.name = QString::fromUtf8(def->name);
            s.styleDirs.insert(id, canonicalStyleDir);
            if (def->pack) s.packAssets.insert(id, std::move(assets));
            const auto inserted = s.singleEntries.insert(id, entry);
            return &(**inserted);
        }
        s.singleEntries.insert(id, std::nullopt);
        return nullptr;
    }

    if (CustomPiecePack::isCustomStyleId(id)) {
        QString canonicalPackDir;
        QHash<QString, CustomPiecePack::ResolvedAsset> assets;
        auto entry = loadCustomPackEntry(CustomPiecePack::extractPackId(id), s.canonicalCustomRoot, canonicalPackDir,
                                         assets);
        if (entry) {
            s.styleDirs.insert(id, canonicalPackDir);
            s.packAssets.insert(id, std::move(assets));
            const auto inserted = s.singleEntries.insert(id, std::move(*entry));
            return &(**inserted);
        }
    }
    s.singleEntries.insert(id, std::nullopt);
    return nullptr;
}

} // namespace

const QList<PieceStyleCatalog::Entry>& PieceStyleCatalog::entries()
{
    ensureFullLoaded();
    return state().availableEntries;
}

QStringList PieceStyleCatalog::ids()
{
    QStringList result;
    const auto& list = entries();
    result.reserve(list.size());
    for (const auto& entry : list) result.append(entry.id);
    return result;
}

bool PieceStyleCatalog::contains(const QString& id)
{
    return findAvailable(id) != nullptr;
}

std::optional<PieceStyleCatalog::Entry> PieceStyleCatalog::findEntry(const QString& id)
{
    const Entry* found = findAvailable(id);
    if (!found) return std::nullopt;
    Entry copy = *found;
    if (!copy.isCustom) {
        if (const BundledDef* def = findBundledDef(copy.id)) {
            copy.name = tr(def->name);
        }
    }
    return copy;
}

QString PieceStyleCatalog::displayName(const QString& id)
{
    const Entry* entry = findAvailable(id);
    if (!entry) return tr(allBundledDefinitions().constFirst().name);
    if (entry->isCustom) return entry->name;
    if (const BundledDef* def = findBundledDef(entry->id)) {
        return tr(def->name);
    }
    return entry->name;
}

Family PieceStyleCatalog::family(const QString& id)
{
    const Entry* entry = findAvailable(id);
    return entry ? entry->family : Family::Standard;
}

QString PieceStyleCatalog::familyName(Family family)
{
    switch (family) {
    case Family::Torafu: return tr("虎斑");
    case Family::Wood: return tr("木肌");
    case Family::Tint: return tr("淡色");
    case Family::Deep: return tr("深色");
    case Family::Design: return tr("意匠");
    case Family::Chess: return tr("チェス");
    case Family::Alphabet: return tr("アルファベット");
    case Family::Custom: return tr("カスタム");
    case Family::TwoChar: return tr("2文字駒");
    case Family::Simplified: return tr("簡体字");
    case Family::Traditional: return tr("繁体字");
    case Family::Standard:
    case Family::Count:
        break;
    }
    return {};
}

const QList<Family>& PieceStyleCatalog::filterFamilies()
{
    static const QList<Family> order = {
        Family::Torafu, Family::Wood, Family::Tint, Family::Deep, Family::TwoChar, Family::Simplified,
        Family::Traditional, Family::Design, Family::Chess, Family::Alphabet, Family::Custom,
    };
    return order;
}

QString PieceStyleCatalog::resourcePrefix(const QString& id)
{
    if (id == QLatin1String("standard") || !findAvailable(id)) return QStringLiteral(":/pieces/");
    const auto it = state().styleDirs.constFind(id);
    if (it == state().styleDirs.cend()) return QStringLiteral(":/pieces/");
    return SafePackStorage::withTrailingSlash(it.value());
}

QString PieceStyleCatalog::resolvePieceFile(const QString& id, const QString& fileName)
{
    if (!SafePackStorage::isSafeRelativeName(fileName)) return {};
    const QString fallback = QStringLiteral(":/pieces/") + fileName;
    if (id == QLatin1String("standard") || !findAvailable(id)) return fallback;
    const auto it = state().styleDirs.constFind(id);
    if (it == state().styleDirs.cend()) return fallback;

    const QString& canonicalStyleDir = it.value();
    QString canonicalFile;
    if (SafePackStorage::isRegularFileWithin(SafePackStorage::withTrailingSlash(canonicalStyleDir) + fileName,
                                             canonicalStyleDir, canonicalFile, nullptr, kMaxPieceImageBytes)) {
        return canonicalFile;
    }
    return fallback;
}

PieceStyleCatalog::ResolvedPiece PieceStyleCatalog::resolvePiece(const QString& id, const QString& pieceName, bool gote)
{
    if (!SafePackStorage::isSafeRelativeName(pieceName)) return {};
    const QString fallbackPath = PieceCatalogMeta::standardResourcePath(pieceName, gote);
    if (id == QLatin1String("standard") || !findAvailable(id)) return {fallbackPath, false};

    const auto packIt = state().packAssets.constFind(id);
    if (packIt != state().packAssets.cend()) {
        const auto assetIt = packIt.value().constFind(PieceCatalogMeta::assetKey(pieceName, gote));
        const auto dirIt = state().styleDirs.constFind(id);
        if (assetIt != packIt.value().cend() && dirIt != state().styleDirs.cend()) {
            QString canonicalFile;
            if (SafePackStorage::isRegularFileWithin(
                    assetIt.value().filePath, dirIt.value(), canonicalFile, nullptr, kMaxPieceImageBytes)) {
                return {canonicalFile, assetIt.value().rotate180};
            }
        }
        return {fallbackPath, false};
    }

    const QString fileName = PieceCatalogMeta::assetKey(pieceName, gote) + QStringLiteral("45.svg");
    return {resolvePieceFile(id, fileName), false};
}

QString PieceStyleCatalog::bundledPiecesDirectory()
{
    ensureRootsResolved();
    return state().bundledDir;
}

QString PieceStyleCatalog::customPiecesDirectory()
{
    return PiecePackRepository::instance().customPiecesDirectory();
}

void PieceStyleCatalog::setBundledPiecesDirectoryOverride(const QString& directory)
{
    state().bundledOverride = directory;
    reload();
}

void PieceStyleCatalog::setCustomPiecesDirectoryOverride(const QString& directory)
{
    clearCaches(state());
    PiecePackRepository::instance().setCustomPiecesDirectoryOverride(directory);
}

void PieceStyleCatalog::clearCustomPiecesDirectoryOverride()
{
    clearCaches(state());
    PiecePackRepository::instance().clearCustomPiecesDirectoryOverride();
}

void PieceStyleCatalog::reload()
{
    clearCaches(state());
    PiecePackRepository::instance().reload();
}

quint64 PieceStyleCatalog::generation()
{
    return PiecePackRepository::instance().generation();
}
