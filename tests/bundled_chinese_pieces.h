#ifndef BUNDLED_CHINESE_PIECES_H
#define BUNDLED_CHINESE_PIECES_H

/// @file bundled_chinese_pieces.h
/// @brief 同梱の中国語の字の駒（resources/images/pieces/simplified_*・traditional_twochar_*）のレシピ
///
/// 同梱の簡体字の駒と繁体字の2文字駒は、「オリジナル駒を制作」と同じ生成器（PieceSetGenerator）で書き出したもの。
/// 書き出す道具（generate_chinese_pieces）と、同梱の画像が生成器の出力と合っているかの試験
/// （tst_piece_images）が、ここのレシピを使う。
///
/// 書体は同梱していない（文字はパス化してあるので、表示に書体は要らない）。書き出し直すときだけ使う:
/// - 簡体字の1文字駒: Noto Serif CJK SC の Black（OS の書体。Linux の noto-cjk など）
/// - 簡体字の2文字駒: LXGW WenKai（霞鹜文楷）Medium 1.520 の LXGWWenKai-Medium.ttf（ファイルの場所を渡す）
/// - 繁体字の2文字駒: LXGW WenKai TC（霞鶩文楷 TC）Medium 1.530 の LXGWWenKaiTC-Medium.ttf（同上）
/// 同梱の楷書体（Yuji Syuku）は「步」を「歩」と同じ形で描き、飞・银・马・龙・车 は持たないので使わない。

#include "bundled_two_char_pieces.h"
#include "piecesetrecipe.h"
#include "piecestylecatalog.h"

#include <QFont>
#include <QFontDatabase>
#include <QList>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <optional>

namespace BundledChinesePieces {

/// 駒のセットの種類
enum class Kind {
    Simplified,          ///< 簡体字の1文字駒（宋体）simplified_<木肌>
    SimplifiedTwoChar,   ///< 簡体字の2文字駒（楷书）simplified_twochar_<木肌>
    TraditionalTwoChar,  ///< 繁体字の2文字駒（楷書）traditional_twochar_<木肌>
};

inline constexpr std::array<Kind, 3> kKinds = {Kind::Simplified, Kind::SimplifiedTwoChar, Kind::TraditionalTwoChar};

/// 書き出しに使う書体のファイル（場所は道具の引数と試験の環境変数で渡し、SHA-256 で版を確かめる）
struct FontFile {
    const char* environmentVariable;
    const char* sha256;
    const char* description;
};

/// 簡体字の1文字駒の書体（OS の書体として探す）
inline constexpr QFont::Weight kSystemFontWeight = QFont::Black;

inline QString systemFontFamily()
{
    return QStringLiteral("Noto Serif CJK SC");
}

/// 簡体字の1文字駒の書体が、使う太さまで入っているか。太さの足りない OS（Ubuntu の fonts-noto-cjk は Regular と
/// Bold だけで、Black は fonts-noto-cjk-extra にある）では、別の太さの字になる
inline bool hasSystemFont()
{
    const QStringList styles = QFontDatabase::styles(systemFontFamily());
    return std::any_of(styles.cbegin(), styles.cend(), [](const QString& style) {
        return QFontDatabase::weight(systemFontFamily(), style) == kSystemFontWeight;
    });
}

/// 種類の書体のファイル（OS の書体を使う簡体字の1文字駒は nullopt）
inline std::optional<FontFile> fontFile(Kind kind)
{
    switch (kind) {
    case Kind::Simplified: return std::nullopt;
    case Kind::SimplifiedTwoChar:
        return FontFile{"SHOGIBOARDQ_LXGW_WENKAI_MEDIUM",
                        "d7a98ff8898087f019e5617d026c3f83158926ec9e657184920dc4bc7d7d97c8",
                        "LXGW WenKai Medium 1.520 の LXGWWenKai-Medium.ttf"};
    case Kind::TraditionalTwoChar:
        return FontFile{"SHOGIBOARDQ_LXGW_WENKAI_TC_MEDIUM",
                        "649efd8516f42d36eacc05480d5dbd2713fb28fbd2bbee8ea76fc40875045c49",
                        "LXGW WenKai TC Medium 1.530 の LXGWWenKaiTC-Medium.ttf"};
    }
    return std::nullopt;
}

/// 木肌は同梱の2文字駒と同じ20種類
inline QList<PieceSetRecipe::SurfacePreset> surfaces()
{
    return BundledTwoCharPieces::surfaces();
}

/// 駒のセットの ID（simplified_torafu_light・simplified_twochar_torafu_light・traditional_twochar_torafu_light など）
inline QString styleId(Kind kind, const PieceSetRecipe::SurfacePreset& surface)
{
    switch (kind) {
    case Kind::Simplified: return QStringLiteral("simplified_") + surface.id;
    case Kind::SimplifiedTwoChar: return QStringLiteral("simplified_twochar_") + surface.id;
    case Kind::TraditionalTwoChar: return QStringLiteral("traditional_twochar_") + surface.id;
    }
    return {};
}

/// 駒のセットの分類（外観ダイアログの絞り込み）
inline PieceStyleCatalog::Family family(Kind kind)
{
    return kind == Kind::TraditionalTwoChar ? PieceStyleCatalog::Family::Traditional
                                            : PieceStyleCatalog::Family::Simplified;
}

/// 字（並びは PieceSetRecipe::labels と同じ）。制作画面の表記プリセットの簡体字・繁体字と同じ表を使う。成駒は1文字で、と金は「と」のまま。
/// 簡体字で日本語の駒と違うのは 步・飞・银・马・龙・车 で、アプリの简体中文の指し手の表記（KifuPresentation）と同じ字。
/// 繁体字で違うのは 步（繁體中文の指し手の表記と同じ）と 將（台湾の標準の字）
inline std::array<QString, PieceSetRecipe::kPieceCount> labels(Kind kind)
{
    using Preset = PieceSetRecipe::LetteringPreset;
    return PieceSetRecipe::letteringPresetLabels(kind == Kind::Simplified          ? Preset::OneCharChineseSimplified
                                                 : kind == Kind::SimplifiedTwoChar ? Preset::TwoCharChineseSimplified
                                                                                   : Preset::TwoCharChineseTraditional);
}

/// レシピ。簡体字の1文字駒は宋体（Noto Serif CJK SC の Black）・肉付けなし、2文字駒は楷書の書体のファイル
/// （fontFilePath）・肉付け 4。大きさと位置はどれも既定
inline PieceSetRecipe recipe(Kind kind, const PieceSetRecipe::SurfacePreset& surface, const QString& fontFilePath = {})
{
    PieceSetRecipe result = PieceSetRecipe::defaultRecipe();
    result.applySurfacePreset(surface);
    if (kind == Kind::Simplified) {
        result.fontSource = PieceSetRecipe::FontSource::System;
        result.fontFamily = systemFontFamily();
        result.fontWeight = kSystemFontWeight;
        result.thickening = 0;
    } else {
        result.fontSource = PieceSetRecipe::FontSource::File;
        result.fontFilePath = fontFilePath;
        result.thickening = 4;
    }
    result.labels = labels(kind);
    return result;
}

} // namespace BundledChinesePieces

#endif // BUNDLED_CHINESE_PIECES_H
