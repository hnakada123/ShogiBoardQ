/// @file piecesetgenerator.cpp
/// @brief アプリ内駒制作機能の生成エンジン実装

#include "piecesetgenerator.h"

#include "boundedfile.h"
#include "piececatalogmeta.h"
#include "piecefontresolver.h"
#include "pieceimageface.h"
#include "pieceimagesource.h"
#include "piecelettering.h"
#include "piecepackrepository.h"
#include "piecestandardshape.h"
#include "piecesvgserializer.h"
#include "safepackstorage.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPixmap>
#include <QTemporaryDir>
#include <QTransform>

#include <cstddef>

namespace {

using StandardShape = PieceStandardShape;

QByteArray pngBytes(const QImage& image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return {};
    return bytes;
}

/// 画像の駒に重ねる文字（重ねない駒は空）
QList<QPainterPath> imageLabelGlyphs(const PieceSetRecipe& recipe, const PieceLettering& lettering, int pieceIndex)
{
    const PieceSetRecipe::ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(pieceIndex)];
    if (!face.showsLabel()) return {};
    return lettering.unitPaths(recipe.labels[static_cast<std::size_t>(pieceIndex)]);
}

/// 文字の駒1種類の SVG（先手・後手）を書く
bool writeTextPiece(const PieceSetRecipe& recipe, const PieceLettering& lettering, int pieceIndex,
                    const QDir& targetDir, QString* errorOut)
{
    const QString pieceId = PieceSetRecipe::pieceId(pieceIndex);
    const QPainterPath glyphPath = lettering.path(recipe.labels[static_cast<std::size_t>(pieceIndex)], recipe);
    if (glyphPath.isEmpty()) {
        if (errorOut) {
            *errorOut = PieceSetGenerator::tr("駒の文字パスを生成できませんでした: %1")
                            .arg(PieceSetRecipe::pieceDisplayName(pieceIndex));
        }
        return false;
    }
    for (const bool gote : {false, true}) {
        const StandardShape* shape = PieceStandardShape::forPiece(pieceIndex, gote);
        if (!shape) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("標準の駒の輪郭を読み込めませんでした: %1").arg(pieceId);
            return false;
        }
        const QByteArray svg = PieceSvgSerializer::serializeSvgPiece(recipe, *shape, glyphPath, pieceIndex, gote);
        const QString fileName = (gote ? QStringLiteral("gote_") : QStringLiteral("sente_"))
            + pieceId + QStringLiteral(".svg");
        if (!SafePackStorage::writeBytesAtomically(targetDir.filePath(fileName), svg, errorOut)) return false;
    }
    return true;
}

/// 画像の駒1種類の PNG（先手・後手）と、再編集のための元画像を書く。元画像の無い画像の駒は、
/// できあがった駒画像をそのまま書き戻す
bool writeImagePiece(const PieceSetRecipe& recipe, const PieceLettering& lettering, int pieceIndex,
                     const QDir& targetDir, QString* errorOut)
{
    const QString pieceId = PieceSetRecipe::pieceId(pieceIndex);
    const PieceSetRecipe::ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(pieceIndex)];
    const QList<QPainterPath> glyphs = imageLabelGlyphs(recipe, lettering, pieceIndex);
    for (const bool gote : {false, true}) {
        const QImage image = face.isFixed()
            ? (gote ? face.fixedGote : face.fixedSente)
            : PieceImageFace::render(recipe, pieceIndex, gote, CustomPiecePack::kPngTemplateSize, glyphs);
        const QByteArray png = pngBytes(image);
        if (png.isEmpty()) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("画像の駒を作れませんでした: %1")
                                .arg(PieceSetRecipe::pieceDisplayName(pieceIndex));
            }
            return false;
        }
        const QString fileName = (gote ? QStringLiteral("gote_") : QStringLiteral("sente_"))
            + pieceId + QStringLiteral(".png");
        if (!SafePackStorage::writeBytesAtomically(targetDir.filePath(fileName), png, errorOut)) return false;
    }
    if (face.source.isNull()) return true;

    const QByteArray source = PieceImageSource::encode(face.source);
    if (source.isEmpty()) {
        if (errorOut) {
            *errorOut = PieceSetGenerator::tr("元の画像を保存できませんでした: %1")
                            .arg(PieceSetRecipe::pieceDisplayName(pieceIndex));
        }
        return false;
    }
    return SafePackStorage::writeBytesAtomically(
        targetDir.filePath(PieceImageSource::storedFileName(pieceId, face.source)), source, errorOut);
}

bool writeAllPackFilesToDir(const PieceSetRecipe& recipe, const PieceLettering& lettering,
                            const QDir& targetDir, QString* errorOut)
{
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const bool written = recipe.imageFaces[static_cast<std::size_t>(i)].hasImage()
            ? writeImagePiece(recipe, lettering, i, targetDir, errorOut)
            : writeTextPiece(recipe, lettering, i, targetDir, errorOut);
        if (!written) return false;
    }
    return SafePackStorage::writeBytesAtomically(targetDir.filePath(QStringLiteral("manifest.json")),
                                                 SafePackStorage::serializeManifest(recipe.toMetadata()), errorOut);
}

/// 駒パックの駒画像（PNG・WebP）を読む。後手の画像を省いたパックは先手の画像を回す
QImage readPackRaster(const CustomPiecePack::ResolvedAsset& asset)
{
    const QString suffix = QFileInfo(asset.filePath).suffix().toLower();
    if (suffix != QLatin1String("png") && suffix != QLatin1String("webp")) return {};
    QByteArray bytes;
    if (BoundedFile::read(asset.filePath, CustomPiecePack::kMaxImageBytes, bytes) != BoundedFile::Result::Ok) {
        return {};
    }
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAllocationLimit(32);
    if (reader.format().toLower() != suffix.toLatin1()) return {};
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0
        || size.width() > CustomPiecePack::kMaxRasterDimension
        || size.height() > CustomPiecePack::kMaxRasterDimension) {
        return {};
    }
    QImage image = reader.read().convertToFormat(QImage::Format_ARGB32);
    if (asset.rotate180 && !image.isNull()) image = image.transformed(QTransform().rotate(180.0));
    return image;
}

/// manifest に記載のあった画像の駒の画像を読む。元画像が無い駒は、できあがった駒画像をそのまま持ち
/// （位置や文字を変えられない）、駒の名前を fixedPiecesOut に入れる。どちらも読めなければ文字の駒にする
void loadImageFaces(PieceSetRecipe& recipe, const CustomPiecePack::ValidationResult& validation,
                    QStringList* fixedPiecesOut)
{
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        PieceSetRecipe::ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(i)];
        if (!face.declared) continue;
        const QString pieceId = PieceSetRecipe::pieceId(i);
        if (const auto it = validation.sourceImages.constFind(pieceId); it != validation.sourceImages.cend()) {
            face.source = PieceImageSource::loadStored(it.value());
        }
        if (!face.source.isNull()) continue;

        face.fixedSente = readPackRaster(validation.assets.value(QStringLiteral("Sente_") + pieceId));
        face.fixedGote = readPackRaster(validation.assets.value(QStringLiteral("Gote_") + pieceId));
        if (face.isFixed()) {
            if (fixedPiecesOut) fixedPiecesOut->append(PieceSetRecipe::pieceDisplayName(i));
        } else {
            face.clear();
        }
    }
}

QString resolvePackDirForReadOrWrite(const QString& styleId, QString* errorOut)
{
    if (!CustomPiecePack::isCustomStyleId(styleId)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("カスタム駒ではありません。");
        return {};
    }
    return SafePackStorage::resolvePackDirectory(
        PiecePackRepository::instance().customPiecesDirectory(),
        CustomPiecePack::extractPackId(styleId), errorOut);
}

bool validateRecipeBeforeSave(const PieceSetRecipe& recipe, QString* errorOut)
{
    if (recipe.name.trimmed().isEmpty()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("駒セットの名前を入力してください。");
        return false;
    }
    SafePackStorage::Manifest manifest;
    manifest.name = recipe.name;
    manifest.author = recipe.author;
    manifest.license = recipe.license;
    manifest.description = recipe.description;
    if (!SafePackStorage::validateMetadata(manifest, errorOut)) return false;

    const PieceSetGenerator::FontCheckResult check = PieceSetGenerator::checkFontAndLabels(recipe);
    if (!check.fontValid) {
        if (errorOut) *errorOut = check.errorMessage;
        return false;
    }
    if (!check.emptyLabelPieces.isEmpty()) {
        if (errorOut) {
            *errorOut = PieceSetGenerator::tr("文字が空の駒があります: %1")
                            .arg(check.emptyLabelPieces.join(QStringLiteral(", ")));
        }
        return false;
    }
    if (!check.missingGlyphs.isEmpty()) {
        QStringList details;
        for (const auto& entry : check.missingGlyphs) {
            details.append(QStringLiteral("%1(%2)").arg(entry.pieceName, entry.missingChars));
        }
        if (errorOut) {
            *errorOut = PieceSetGenerator::tr("選択した書体に含まれない文字があります: %1")
                            .arg(details.join(QStringLiteral(", ")));
        }
        return false;
    }
    return true;
}

} // namespace

QIcon PieceSetGenerator::PreviewSet::iconFor(Piece piece, bool flipped) const
{
    if (!valid || piece == Piece::None) return {};
    const int idx = PieceCatalogMeta::indexForPiece(piece);
    if (idx < 0) return {};
    const bool isGote = (isBlackPiece(piece) == flipped);
    return isGote ? gote[static_cast<std::size_t>(idx)] : sente[static_cast<std::size_t>(idx)];
}

PieceSetGenerator::FontCheckResult PieceSetGenerator::checkFontAndLabels(const PieceSetRecipe& recipe)
{
    return PieceFontResolver::checkFontAndLabels(recipe);
}

PieceSetGenerator::PreviewSet PieceSetGenerator::renderPreviewSet(const PieceSetRecipe& recipe, int pixelSize)
{
    PreviewSet preview;
    const int safeSize = qBound(32, pixelSize, 512);
    const std::optional<PieceLettering> lettering = PieceFontResolver::resolveLetteringCached(recipe, nullptr);
    if (!lettering) return preview;

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        if (recipe.imageFaces[static_cast<std::size_t>(i)].hasImage()) {
            const QList<QPainterPath> glyphs = imageLabelGlyphs(recipe, *lettering, i);
            preview.sente[static_cast<std::size_t>(i)] =
                QIcon(QPixmap::fromImage(PieceImageFace::render(recipe, i, false, safeSize, glyphs)));
            preview.gote[static_cast<std::size_t>(i)] =
                QIcon(QPixmap::fromImage(PieceImageFace::render(recipe, i, true, safeSize, glyphs)));
            continue;
        }
        const QPainterPath glyphPath = lettering->path(recipe.labels[static_cast<std::size_t>(i)], recipe);
        const StandardShape* senteShape = PieceStandardShape::forPiece(i, false);
        const StandardShape* goteShape = PieceStandardShape::forPiece(i, true);
        if (!senteShape || !goteShape) return {};
        preview.sente[static_cast<std::size_t>(i)] =
            PieceSvgSerializer::renderSinglePreview(recipe, *senteShape, glyphPath, i, false, safeSize);
        preview.gote[static_cast<std::size_t>(i)] =
            PieceSvgSerializer::renderSinglePreview(recipe, *goteShape, glyphPath, i, true, safeSize);
    }
    preview.valid = true;
    return preview;
}

QList<QPainterPath> PieceSetGenerator::labelGlyphs(const PieceSetRecipe& recipe, int pieceIndex)
{
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) return {};
    const std::optional<PieceLettering> lettering = PieceFontResolver::resolveLetteringCached(recipe, nullptr);
    if (!lettering) return {};
    return lettering->unitPaths(recipe.labels[static_cast<std::size_t>(pieceIndex)]);
}

QByteArray PieceSetGenerator::generateSvg(const PieceSetRecipe& recipe, int pieceIndex, bool gote, QString* errorOut)
{
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) {
        if (errorOut) *errorOut = tr("不正な駒番号です。");
        return {};
    }
    const std::optional<PieceLettering> lettering = PieceFontResolver::resolveLetteringCached(recipe, errorOut);
    if (!lettering) return {};
    const StandardShape* shape = PieceStandardShape::forPiece(pieceIndex, gote);
    if (!shape) {
        if (errorOut) *errorOut = tr("標準の駒の輪郭を読み込めませんでした。");
        return {};
    }
    const QPainterPath glyphPath =
        lettering->path(recipe.labels[static_cast<std::size_t>(pieceIndex)], recipe);
    if (glyphPath.isEmpty()) {
        if (errorOut) *errorOut = tr("駒の文字パスを生成できませんでした。");
        return {};
    }
    return PieceSvgSerializer::serializeSvgPiece(recipe, *shape, glyphPath, pieceIndex, gote);
}

QString PieceSetGenerator::savePack(const PieceSetRecipe& recipe, const QString& overwriteStyleId, QString* errorOut)
{
    if (!validateRecipeBeforeSave(recipe, errorOut)) return {};

    const std::optional<PieceLettering> lettering = PieceFontResolver::resolveLetteringCached(recipe, errorOut);
    if (!lettering) return {};

    const bool overwrite = !overwriteStyleId.isEmpty();
    if (overwrite && resolvePackDirForReadOrWrite(overwriteStyleId, errorOut).isEmpty()) return {};

    QString canonicalRoot;
    if (!SafePackStorage::prepareCustomRoot(
            PiecePackRepository::instance().customPiecesDirectory(), canonicalRoot, errorOut)) {
        return {};
    }

    // 同一ファイルシステム上の隠しステージングフォルダへ全ファイルを生成・検証してから原子的に配置する
    QTemporaryDir staging(QDir(canonicalRoot).filePath(QStringLiteral(".staging_XXXXXX")));
    if (!staging.isValid()) {
        if (errorOut) *errorOut = tr("一時作業フォルダを作成できませんでした。");
        return {};
    }
    if (!writeAllPackFilesToDir(recipe, *lettering, QDir(staging.path()), errorOut)) return {};

    const CustomPiecePack::ValidationResult validation = CustomPiecePack::validateDirectory(staging.path(), true);
    if (!validation.valid) {
        QStringList issues;
        for (const auto& issue : validation.errors) issues.append(CustomPiecePack::formatIssueForUi(issue));
        if (errorOut) *errorOut = issues.join(QLatin1Char('\n'));
        return {};
    }

    const QString packId = overwrite
        ? CustomPiecePack::extractPackId(overwriteStyleId)
        : SafePackStorage::allocateUniquePackId(
              QDir(canonicalRoot),
              SafePackStorage::sanitizePackId(recipe.name.trimmed(), QStringLiteral("custom_piece")),
              errorOut);
    if (packId.isEmpty()) return {};

    staging.setAutoRemove(false);
    if (!SafePackStorage::commitStagedPack(canonicalRoot, staging.path(), packId, overwrite, errorOut)) {
        return {};
    }

    const QString resultStyleId = overwrite ? overwriteStyleId : CustomPiecePack::makeCustomStyleId(packId);
    PiecePackRepository::instance().notifyChanged(
        overwrite ? PiecePackRepository::ChangeKind::Updated : PiecePackRepository::ChangeKind::Added,
        resultStyleId);
    return resultStyleId;
}

std::optional<PieceSetRecipe> PieceSetGenerator::loadRecipeFromPack(const QString& styleId, QString* errorOut,
                                                                    QStringList* fixedPiecesOut)
{
    const QString packDir = resolvePackDirForReadOrWrite(styleId, errorOut);
    if (packDir.isEmpty()) return std::nullopt;

    const CustomPiecePack::ValidationResult validation = CustomPiecePack::validateDirectory(packDir, false);
    if (!validation.metadata.hasGeneratorRecipe) {
        if (errorOut) *errorOut = tr("このカスタム駒には再編集用のレシピ情報が含まれていません。");
        return std::nullopt;
    }
    auto recipe = PieceSetRecipe::fromGeneratorJson(validation.metadata.generator, validation.metadata);
    if (!recipe) {
        if (errorOut) *errorOut = tr("このカスタム駒のレシピ形式には対応していません。");
        return std::nullopt;
    }
    loadImageFaces(*recipe, validation, fixedPiecesOut);
    return recipe;
}
