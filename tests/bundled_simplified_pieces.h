#ifndef BUNDLED_SIMPLIFIED_PIECES_H
#define BUNDLED_SIMPLIFIED_PIECES_H

/// @file bundled_simplified_pieces.h
/// @brief 同梱の簡体字の駒（resources/images/pieces/simplified_*）のレシピ
///
/// 同梱の簡体字の駒は、「オリジナル駒を制作」と同じ生成器（PieceSetGenerator）で書き出したもの。
/// 書き出す道具（generate_simplified_pieces）と、同梱の画像が生成器の出力と合っているかの試験
/// （tst_piece_images）が、ここのレシピを使う。
///
/// 書体は同梱していない（文字はパス化してあるので、表示に書体は要らない）。書き出し直すときだけ使う:
/// - 1文字駒: Noto Serif CJK SC の Black（OS の書体。Linux の noto-cjk など）
/// - 2文字駒: LXGW WenKai（霞鹜文楷）Medium 1.520 の LXGWWenKai-Medium.ttf（ファイルの場所を渡す）

#include "bundled_two_char_pieces.h"
#include "piecesetrecipe.h"

#include <QByteArray>
#include <QFont>
#include <QList>
#include <QString>
#include <array>

namespace BundledSimplifiedPieces {

/// 1文字駒の書体（OS の書体として探す）
inline QString oneCharFontFamily()
{
    return QStringLiteral("Noto Serif CJK SC");
}

/// 2文字駒の書体のファイルの場所を試験に渡す環境変数
inline const char* twoCharFontEnvironmentVariable()
{
    return "SHOGIBOARDQ_LXGW_WENKAI_MEDIUM";
}

/// 2文字駒の書体のファイルの SHA-256（LXGW WenKai 1.520 の LXGWWenKai-Medium.ttf）
inline QByteArray twoCharFontSha256()
{
    return QByteArrayLiteral("d7a98ff8898087f019e5617d026c3f83158926ec9e657184920dc4bc7d7d97c8");
}

/// 1文字駒の駒のセットの ID（simplified_torafu_light など）
inline QString oneCharStyleId(const PieceSetRecipe::SurfacePreset& surface)
{
    return QStringLiteral("simplified_") + surface.id;
}

/// 2文字駒の駒のセットの ID（simplified_twochar_torafu_light など）
inline QString twoCharStyleId(const PieceSetRecipe::SurfacePreset& surface)
{
    return QStringLiteral("simplified_twochar_") + surface.id;
}

/// 木肌は同梱の2文字駒と同じ20種類
inline QList<PieceSetRecipe::SurfacePreset> surfaces()
{
    return BundledTwoCharPieces::surfaces();
}

/// 字（並びは PieceSetRecipe::labels と同じ）。日本語の駒と違うのは 步・飞・银・马・龙・车 で、
/// アプリの简体中文の指し手の表記（KifuPresentation）と同じ字。成駒は1文字で、と金は「と」のまま
inline std::array<QString, PieceSetRecipe::kPieceCount> labels(bool twoChar)
{
    const std::array<const char*, PieceSetRecipe::kPieceCount> oneChar = {
        "步", "香", "桂", "银", "金", "角", "飞", "王", "玉", "と", "杏", "圭", "全", "马", "龙"};
    const std::array<const char*, PieceSetRecipe::kPieceCount> twoChars = {
        "步兵", "香车", "桂马", "银将", "金将", "角行", "飞车", "王将", "玉将", "と", "杏", "圭", "全", "马", "龙"};
    std::array<QString, PieceSetRecipe::kPieceCount> out;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = QString::fromUtf8(twoChar ? twoChars[i] : oneChar[i]);
    return out;
}

/// 1文字駒のレシピ: 宋体（Noto Serif CJK SC の Black）、肉付けなし、大きさと位置は既定
inline PieceSetRecipe oneCharRecipe(const PieceSetRecipe::SurfacePreset& surface)
{
    PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
    recipe.applySurfacePreset(surface);
    recipe.fontSource = PieceSetRecipe::FontSource::System;
    recipe.fontFamily = oneCharFontFamily();
    recipe.fontWeight = QFont::Black;
    recipe.thickening = 0;
    recipe.labels = labels(false);
    return recipe;
}

/// 2文字駒のレシピ: 楷书（LXGW WenKai Medium のファイル）、肉付け 4、大きさと位置は既定
inline PieceSetRecipe twoCharRecipe(const PieceSetRecipe::SurfacePreset& surface, const QString& fontFilePath)
{
    PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
    recipe.applySurfacePreset(surface);
    recipe.fontSource = PieceSetRecipe::FontSource::File;
    recipe.fontFilePath = fontFilePath;
    recipe.thickening = 4;
    recipe.labels = labels(true);
    return recipe;
}

} // namespace BundledSimplifiedPieces

#endif // BUNDLED_SIMPLIFIED_PIECES_H
