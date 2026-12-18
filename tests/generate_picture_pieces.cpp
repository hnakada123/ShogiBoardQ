/// @file generate_picture_pieces.cpp
/// @brief 同梱の絵の駒（resources/images/pieces/picture_*）を書き出す開発用の道具（ctest 対象外）
///
/// 「オリジナル駒を制作」の「画像の駒」と同じ描き方（PieceImageFace）で、駒ごとの絵を先手・後手各15枚の
/// PNG（駒パックの形の sente_|gote_<駒ID>.png）にする。保存した駒パックの駒画像と同じ大きさ・同じ描き方で、
/// 元画像とレシピは置かない。絵（駒ごとの元画像）と駒セットの指定（JSON）は
/// scripts/generate_picture_pieces.py が作る。
///
/// 使い方: generate_picture_pieces <resources/images/pieces> <指定の JSON> <出力フォルダ>
///   1つ目は同梱の楷書体（fonts/）を読むフォルダ。出力フォルダに <id>/ を作る。

#include "custompiecepack.h"
#include "pieceimageface.h"
#include "pieceimagesource.h"
#include "piecesetgenerator.h"
#include "piecesetrecipe.h"
#include "piecestylecatalog.h"

#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

namespace {

using ImageFace = PieceSetRecipe::ImageFace;

void applyFace(ImageFace& face, const QJsonObject& o)
{
    if (o.contains(QLatin1String("fit"))) {
        face.fit = o[QLatin1String("fit")].toString() == QLatin1String("surface") ? ImageFace::Fit::OnSurface
                                                                                  : ImageFace::Fit::Cover;
    }
    if (o.contains(QLatin1String("scale"))) face.scalePercent = o[QLatin1String("scale")].toInt();
    if (o.contains(QLatin1String("offx"))) face.offsetXPercent = o[QLatin1String("offx")].toInt();
    if (o.contains(QLatin1String("offy"))) face.offsetYPercent = o[QLatin1String("offy")].toInt();
    if (o.contains(QLatin1String("label"))) {
        const QString place = o[QLatin1String("label")].toString();
        face.label = place == QLatin1String("top") ? ImageFace::LabelPlace::Top
            : place == QLatin1String("none") ? ImageFace::LabelPlace::None : ImageFace::LabelPlace::Bottom;
    }
    if (o.contains(QLatin1String("labelSize"))) face.labelSizePercent = o[QLatin1String("labelSize")].toInt();
    if (o.contains(QLatin1String("upright"))) face.uprightForGote = o[QLatin1String("upright")].toBool();
}

/// 指定の1セット分を駒のレシピにする
bool recipeFromSpec(const QJsonObject& spec, PieceSetRecipe& recipe, QString& error)
{
    recipe = PieceSetRecipe::defaultRecipe();
    const QString surface = spec[QLatin1String("surface")].toString();
    bool found = false;
    const auto presets = PieceSetRecipe::surfacePresets();
    for (const auto& preset : presets) {
        if (preset.id != surface) continue;
        recipe.applySurfacePreset(preset);
        found = true;
    }
    if (!found) {
        error = QStringLiteral("木肌のプリセットがありません: %1").arg(surface);
        return false;
    }
    if (spec[QLatin1String("font")].toString() == QLatin1String("bundled")) {
        recipe.fontSource = PieceSetRecipe::FontSource::Bundled;
    } else if (spec.contains(QLatin1String("fontFamily"))) {
        // OS の書体は、無いと別の書体で黙って代わりに描かれるので、先に確かめる
        recipe.fontFamily = spec[QLatin1String("fontFamily")].toString();
        if (!QFontDatabase::families().contains(recipe.fontFamily)) {
            error = QStringLiteral("書体がありません: %1").arg(recipe.fontFamily);
            return false;
        }
    }
    if (spec.contains(QLatin1String("ink"))) recipe.inkColor = QColor(spec[QLatin1String("ink")].toString());
    if (spec.contains(QLatin1String("promoted"))) {
        recipe.promotedColor = QColor(spec[QLatin1String("promoted")].toString());
    }
    const QJsonObject defaults = spec[QLatin1String("defaults")].toObject();
    const QJsonObject images = spec[QLatin1String("images")].toObject();
    for (int piece = 0; piece < PieceSetRecipe::kPieceCount; ++piece) {
        const QString pieceId = PieceSetRecipe::pieceId(piece);
        const QJsonObject image = images[pieceId].toObject();
        ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(piece)];
        face.source = PieceImageSource::load(image[QLatin1String("path")].toString(), &error);
        if (face.source.isNull()) {
            error = QStringLiteral("%1: %2").arg(pieceId, error);
            return false;
        }
        applyFace(face, defaults);
        applyFace(face, image);
    }
    const PieceSetGenerator::FontCheckResult fonts = PieceSetGenerator::checkFontAndLabels(recipe);
    if (!fonts.canGenerate()) {
        error = fonts.fontValid ? QStringLiteral("書体に無い文字があります") : fonts.errorMessage;
        return false;
    }
    return true;
}

bool writeSet(const PieceSetRecipe& recipe, const QString& directory, QString& error)
{
    if (!QDir().mkpath(directory)) {
        error = QStringLiteral("フォルダを作れません: %1").arg(directory);
        return false;
    }
    for (int piece = 0; piece < PieceSetRecipe::kPieceCount; ++piece) {
        const QList<QPainterPath> glyphs = PieceSetGenerator::labelGlyphs(recipe, piece);
        for (const bool gote : {false, true}) {
            const QImage image =
                PieceImageFace::render(recipe, piece, gote, CustomPiecePack::kPngTemplateSize, glyphs);
            const QString name = (gote ? QStringLiteral("gote_") : QStringLiteral("sente_"))
                + PieceSetRecipe::pieceId(piece) + QStringLiteral(".png");
            if (image.isNull() || !image.save(QDir(directory).filePath(name), "PNG")) {
                error = QStringLiteral("書き込めません: %1").arg(QDir(directory).filePath(name));
                return false;
            }
        }
    }
    return true;
}

} // namespace

int main(int argc, char* argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);

    const QStringList args = app.arguments();
    if (args.size() != 4) {
        err << "usage: generate_picture_pieces <resources/images/pieces> <spec.json> <output directory>\n";
        return 2;
    }
    PieceStyleCatalog::setBundledPiecesDirectoryOverride(args.at(1));

    QFile specFile(args.at(2));
    if (!specFile.open(QIODevice::ReadOnly)) {
        err << "指定の JSON を読めません: " << args.at(2) << "\n";
        return 1;
    }
    const QJsonArray sets = QJsonDocument::fromJson(specFile.readAll()).array();
    if (sets.isEmpty()) {
        err << "指定の JSON に駒セットがありません: " << args.at(2) << "\n";
        return 1;
    }
    for (const auto& value : sets) {
        const QJsonObject spec = value.toObject();
        const QString id = spec[QLatin1String("id")].toString();
        PieceSetRecipe recipe;
        QString error;
        if (!recipeFromSpec(spec, recipe, error) || !writeSet(recipe, QDir(args.at(3)).filePath(id), error)) {
            err << id << ": " << error << "\n";
            return 1;
        }
    }
    out << sets.size() << " sets, " << sets.size() * PieceSetRecipe::kPieceCount * 2 << " files: " << args.at(3)
        << "\n";
    return 0;
}
