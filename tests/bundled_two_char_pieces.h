#ifndef BUNDLED_TWO_CHAR_PIECES_H
#define BUNDLED_TWO_CHAR_PIECES_H

/// @file bundled_two_char_pieces.h
/// @brief 同梱の2文字駒（resources/images/pieces/twochar_*）のレシピ
///
/// 同梱の2文字駒は、「オリジナル駒を制作」と同じ生成器（PieceSetGenerator）で書き出したもの。
/// 書き出す道具（generate_two_char_pieces）と、同梱の画像が生成器の出力と合っているかの試験
/// （tst_piece_images）が、ここのレシピを使う。

#include "piecesetrecipe.h"

#include <QList>
#include <QString>

namespace BundledTwoCharPieces {

/// 駒のセットの ID（フォルダ名）の前半。後ろに木肌のプリセットの ID が付く
inline QString idPrefix()
{
    return QStringLiteral("twochar_");
}

/// 同梱の2文字駒にする木肌（制作ウィンドウの木肌のプリセットのうち、木目のある20種類）
inline QList<PieceSetRecipe::SurfacePreset> surfaces()
{
    QList<PieceSetRecipe::SurfacePreset> result;
    const QList<PieceSetRecipe::SurfacePreset> presets = PieceSetRecipe::surfacePresets();
    for (const auto& preset : presets) {
        if (preset.grainPattern != PieceSetRecipe::GrainPattern::None) result.append(preset);
    }
    return result;
}

/// 駒のセットの ID（twochar_torafu_light など）
inline QString styleId(const PieceSetRecipe::SurfacePreset& surface)
{
    return idPrefix() + surface.id;
}

/// 2文字駒のレシピ: 表は2文字・成駒は1文字、同梱の楷書体と肉付け、推奨の大きさと位置
/// 同梱の楷書体を読めなければ fontSource が Bundled にならないので、使う側で確かめる
inline PieceSetRecipe recipeFor(const PieceSetRecipe::SurfacePreset& surface)
{
    PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
    recipe.applyLetteringPreset(PieceSetRecipe::LetteringPreset::TwoCharShinjitaiOneProm);
    recipe.applySurfacePreset(surface);
    return recipe;
}

} // namespace BundledTwoCharPieces

#endif // BUNDLED_TWO_CHAR_PIECES_H
