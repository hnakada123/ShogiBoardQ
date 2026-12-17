/// @file piecesetgenerator.cpp
/// @brief アプリ内駒制作機能の生成エンジン実装

#include "piecesetgenerator.h"

#include "boardappearance.h"
#include "boundedfile.h"
#include "piecebundledfont.h"
#include "piecegraingenerator.h"
#include "pieceimageface.h"
#include "pieceimageprovider.h"
#include "pieceimagesource.h"
#include "piecelettering.h"
#include "piecestandardshape.h"
#include "piecestylecatalog.h"
#include "piecesurfacepainter.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QRawFont>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <cmath>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace {

using StandardShape = PieceStandardShape;

bool isRegularFileNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
#endif
    return true;
}

bool isRegularDirNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isDir()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
#endif
    return true;
}

QRawFont resolveRawFont(const PieceSetRecipe& recipe, QString* errorOut)
{
    if (recipe.fontSource == PieceSetRecipe::FontSource::Bundled) {
        QRawFont raw = PieceBundledFont::rawFont();
        if (!raw.isValid() && errorOut) {
            *errorOut = PieceSetGenerator::tr("同梱の楷書体（%1）を読み込めませんでした。")
                            .arg(PieceBundledFont::displayName());
        }
        return raw;
    }
    if (recipe.fontSource == PieceSetRecipe::FontSource::File) {
        const QString path = recipe.fontFilePath.trimmed();
        if (path.isEmpty()) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("フォントファイルを指定してください。");
            return {};
        }
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix != QLatin1String("ttf") && suffix != QLatin1String("otf") && suffix != QLatin1String("ttc")) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("対応しているフォント形式は .ttf / .otf / .ttc です。");
            }
            return {};
        }
        if (!isRegularFileNoSymlink(path)) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("フォントファイルを読み込めません（存在しないかシンボリックリンクです）。");
            }
            return {};
        }
        QByteArray fontBytes;
        const BoundedFile::Result readRes = BoundedFile::read(path, PieceSetGenerator::kMaxFontFileBytes, fontBytes);
        if (readRes == BoundedFile::Result::TooLarge) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("フォントファイルのサイズが上限（32 MB）を超えています。");
            }
            return {};
        }
        if (readRes != BoundedFile::Result::Ok || fontBytes.isEmpty()) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("フォントファイルを読み込めませんでした。");
            return {};
        }
        const QRawFont raw(fontBytes, 1000.0, QFont::PreferNoHinting);
        if (!raw.isValid()) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("有効なフォントファイルではありません。");
            return {};
        }
        return raw;
    }

    QFont font;
    if (!recipe.fontFamily.trimmed().isEmpty()) {
        font.setFamily(recipe.fontFamily.trimmed());
    } else {
        font.setFamily(PieceSetRecipe::defaultFontFamily());
    }
    font.setWeight(static_cast<QFont::Weight>(qBound(100, recipe.fontWeight, 900)));
    font.setPixelSize(1000);
    const QRawFont raw = QRawFont::fromFont(font);
    if (!raw.isValid()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("指定された書体を読み込めませんでした。");
        return {};
    }
    return raw;
}

struct FontCacheKey {
    PieceSetRecipe::FontSource source = PieceSetRecipe::FontSource::System;
    QString family;
    int weight = 0;
    QString filePath;
    qint64 fileSize = -1;
    qint64 fileMtimeMs = -1;

    bool operator==(const FontCacheKey& other) const
    {
        return source == other.source && family == other.family && weight == other.weight
            && filePath == other.filePath && fileSize == other.fileSize && fileMtimeMs == other.fileMtimeMs;
    }
};

FontCacheKey fontCacheKeyFor(const PieceSetRecipe& recipe)
{
    FontCacheKey key;
    key.source = recipe.fontSource;
    if (recipe.fontSource == PieceSetRecipe::FontSource::File) {
        key.filePath = recipe.fontFilePath.trimmed();
        const QFileInfo fi(key.filePath);
        if (fi.exists() && !fi.isSymLink() && fi.isFile()) {
            key.fileSize = fi.size();
            key.fileMtimeMs = fi.lastModified().toMSecsSinceEpoch();
        }
    } else if (recipe.fontSource == PieceSetRecipe::FontSource::System) {
        key.family = recipe.fontFamily.trimmed().isEmpty()
            ? PieceSetRecipe::defaultFontFamily()
            : recipe.fontFamily.trimmed();
        key.weight = qBound(100, recipe.fontWeight, 900);
    }
    return key;
}

/// 同一書体に対する QRawFont 読込と PieceLettering（基準14字計測）を連続呼び出し間で再利用する
std::optional<PieceLettering> resolveLetteringCached(const PieceSetRecipe& recipe, QString* errorOut)
{
    static QMutex cacheMutex;
    static bool hasCache = false;
    static FontCacheKey cachedKey;
    static std::optional<PieceLettering> cachedLettering;

    const FontCacheKey key = fontCacheKeyFor(recipe);
    {
        QMutexLocker lock(&cacheMutex);
        if (hasCache && cachedKey == key && cachedLettering) {
            return *cachedLettering;
        }
    }

    const QRawFont rawFont = resolveRawFont(recipe, errorOut);
    if (!rawFont.isValid()) return std::nullopt;
    PieceLettering lettering(rawFont);
    {
        QMutexLocker lock(&cacheMutex);
        cachedKey = key;
        cachedLettering = lettering;
        hasCache = true;
    }
    return lettering;
}

/// 肉付けの線（文字と同じ色で輪郭をなぞる。幅 0 なら線なし）
QPen thickeningPen(const QColor& ink, qreal width)
{
    if (width <= 0.0) return Qt::NoPen;
    return QPen(ink, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

QString painterPathToSvgData(const QPainterPath& path)
{
    QString data;
    QTextStream out(&data);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out.setRealNumberPrecision(3);
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            out << "M" << e.x << " " << e.y;
        } else if (e.isLineTo()) {
            out << "L" << e.x << " " << e.y;
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            const QPainterPath::Element c = path.elementAt(++i);
            const QPainterPath::Element end = path.elementAt(++i);
            out << "C" << e.x << " " << e.y << " " << c.x << " " << c.y << " " << end.x << " " << end.y;
        }
    }
    out.flush();
    return data;
}

QIcon renderSinglePreview(const PieceSetRecipe& recipe, const StandardShape& shape,
                          const QPainterPath& glyphPath, int pieceIndex, bool gote, int pixelSize)
{
    QPixmap pixmap(pixelSize, pixelSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    PieceSurfacePainter::begin(painter, shape, pixelSize);
    PieceSurfacePainter::paint(painter, recipe, shape, pieceIndex, gote);

    if (!glyphPath.isEmpty()) {
        const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;
        painter.setPen(thickeningPen(ink, PieceLettering::thickeningWidth(recipe)));
        painter.setBrush(ink);
        painter.drawPath(glyphPath);
    }
    painter.end();
    return QIcon(pixmap);
}

QByteArray serializeSvgPiece(const PieceSetRecipe& recipe, const StandardShape& shape,
                             const QPainterPath& glyphPath, int pieceIndex, bool gote)
{
    const QString pieceId = PieceSetRecipe::pieceId(pieceIndex);
    const QString label = recipe.labels[static_cast<std::size_t>(pieceIndex)].trimmed();
    const QString titleText = ((gote ? QStringLiteral("後手 ") : QStringLiteral("先手 ")) + label).toHtmlEscaped();

    const QString seedKey = (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
        + pieceId + QStringLiteral("45.svg");
    const auto strokes =
        PieceGrainGenerator::buildStrokes(seedKey, recipe.grainPattern, recipe.grainColor, recipe.grainDensity);
    const auto clippedGrain = PieceGrainGenerator::clipToPolygon(strokes, shape.polygon);

    const qreal edgeW = qBound(PieceSetRecipe::kMinEdgeWidth, recipe.edgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;

    QByteArray data;
    QTextStream out(&data);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"45\" height=\"45\" viewBox=\"0 0 45 45\">\n"
        << "  <title>" << titleText << "</title>\n";

    if (recipe.useGradient) {
        // 後手は 180° 回転変換が入るため y1="100%" y2="0%" とし、画面上で上→下の光源方向を先手と統一する
        out << "  <defs>\n"
            << "    <linearGradient id=\"surface\" x1=\"0%\" y1=\"" << (gote ? "100%" : "0%")
            << "\" x2=\"0%\" y2=\"" << (gote ? "0%" : "100%") << "\">\n"
            << "      <stop offset=\"0%\" stop-color=\"" << recipe.surfaceTop.name(QColor::HexRgb) << "\" />\n"
            << "      <stop offset=\"100%\" stop-color=\"" << recipe.surfaceBottom.name(QColor::HexRgb) << "\" />\n"
            << "    </linearGradient>\n"
            << "  </defs>\n";
    }

    for (const QString& trAttr : shape.transformAttrs) {
        out << "  <g transform=\"" << trAttr.toHtmlEscaped() << "\">\n";
    }

    out << "    <polygon points=\"" << shape.pointsText.toHtmlEscaped()
        << "\" fill=\"" << (recipe.useGradient ? QStringLiteral("url(#surface)") : recipe.surfaceTop.name(QColor::HexRgb))
        << "\"";
    if (edgeW > 0.001) {
        out.setRealNumberPrecision(2);
        out << " stroke=\"" << recipe.edgeColor.name(QColor::HexRgb) << "\" stroke-width=\"" << edgeW << "\"";
    } else {
        out << " stroke=\"none\"";
    }
    out << " />\n";

    if (!clippedGrain.isEmpty()) {
        out << "    <g>\n";
        out.setRealNumberPrecision(4);
        for (const auto& g : clippedGrain) {
            out << "      <path d=\"" << g.svgPathData << "\" fill=\"" << g.color.name(QColor::HexRgb)
                << "\" opacity=\"" << g.opacity << "\" />\n";
        }
        out << "    </g>\n";
    }

    const QString glyphData = painterPathToSvgData(glyphPath);
    out << "    <path fill=\"" << ink.name(QColor::HexRgb) << "\" fill-rule=\"nonzero\"";
    const qreal thickening = PieceLettering::thickeningWidth(recipe);
    if (thickening > 0.0) {
        out.setRealNumberPrecision(3);
        out << " stroke=\"" << ink.name(QColor::HexRgb) << "\" stroke-width=\"" << thickening
            << "\" stroke-linejoin=\"round\" stroke-linecap=\"round\"";
    }
    out << " d=\"" << glyphData << "\" />\n";

    for (qsizetype i = 0; i < shape.transformAttrs.size(); ++i) {
        out << "  </g>\n";
    }
    out << "</svg>\n";
    out.flush();
    return data;
}

bool writeBytesAtomically(const QString& targetPath, const QByteArray& bytes, QString* errorOut)
{
    if (QFileInfo(targetPath).isSymLink()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("シンボリックリンクには書き込めません: %1").arg(targetPath);
        return false;
    }
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        file.cancelWriting();
        return false;
    }
    return true;
}

QByteArray serializeManifestBytes(const PieceSetRecipe& recipe)
{
    QJsonObject obj;
    obj[QStringLiteral("schemaVersion")] = CustomPiecePack::kSchemaVersion;
    obj[QStringLiteral("name")] = recipe.name.trimmed();
    if (!recipe.author.trimmed().isEmpty()) obj[QStringLiteral("author")] = recipe.author.trimmed();
    if (!recipe.license.trimmed().isEmpty()) obj[QStringLiteral("license")] = recipe.license.trimmed();
    if (!recipe.description.trimmed().isEmpty()) obj[QStringLiteral("description")] = recipe.description.trimmed();
    obj[QStringLiteral("generator")] = recipe.toGeneratorJson();
    return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

QString sanitizePackIdFromName(const QString& name)
{
    QString out;
    out.reserve(qMin(name.size(), CustomPiecePack::kMaxPackIdLength));
    for (const QChar ch : name.trimmed()) {
        const ushort u = ch.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')
            || ch == QLatin1Char('-') || ch == QLatin1Char('_')) {
            out.append(ch.toLower());
        } else if (ch.isSpace()) {
            if (!out.isEmpty() && !out.endsWith(QLatin1Char('_'))) out.append(QLatin1Char('_'));
        }
        if (out.size() >= CustomPiecePack::kMaxPackIdLength - 6) break;
    }
    while (out.startsWith(QLatin1Char('_')) || out.startsWith(QLatin1Char('-'))) out.remove(0, 1);
    while (out.endsWith(QLatin1Char('_')) || out.endsWith(QLatin1Char('-'))) out.chop(1);
    if (!CustomPiecePack::isSafePackId(out)) out = QStringLiteral("custom_piece");
    return out;
}

QString allocateNewPackId(const QDir& rootDir, const QString& name, QString* errorOut)
{
    const QString baseId = sanitizePackIdFromName(name);
    QString packId = baseId;
    for (int suffix = 2; rootDir.exists(packId); ++suffix) {
        packId = QStringLiteral("%1-%2").arg(baseId).arg(suffix);
        if (suffix > 1000) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("保存先のフォルダ名を確保できませんでした。");
            return {};
        }
    }
    return packId;
}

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
        const QByteArray svg = serializeSvgPiece(recipe, *shape, glyphPath, pieceIndex, gote);
        const QString fileName = (gote ? QStringLiteral("gote_") : QStringLiteral("sente_"))
            + pieceId + QStringLiteral(".svg");
        if (!writeBytesAtomically(targetDir.filePath(fileName), svg, errorOut)) return false;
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
        if (!writeBytesAtomically(targetDir.filePath(fileName), png, errorOut)) return false;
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
    return writeBytesAtomically(targetDir.filePath(PieceImageSource::storedFileName(pieceId, face.source)), source,
                                errorOut);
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
    return writeBytesAtomically(targetDir.filePath(QStringLiteral("manifest.json")),
                                serializeManifestBytes(recipe), errorOut);
}

/// 上書き保存で、生成器が書く名前のうち今回書かなかったファイルを消す。駒の画像は .svg を .png より先に
/// 使うので、文字の駒から画像の駒に替えた駒の古い SVG を残すと、古い駒のまま表示される（逆も、元画像が残る）
bool removeStaleGeneratedFiles(const QDir& destDir, const QStringList& writtenFiles, QString* errorOut)
{
    static constexpr const char* kPieceSuffixes[] = {"svg", "png", "webp"};
    static constexpr const char* kSourceSuffixes[] = {"png", "jpg"};
    QStringList candidates;
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const QString pieceId = PieceSetRecipe::pieceId(i);
        for (const char* suffix : kPieceSuffixes) {
            candidates.append(QStringLiteral("sente_") + pieceId + QLatin1Char('.') + QLatin1String(suffix));
            candidates.append(QStringLiteral("gote_") + pieceId + QLatin1Char('.') + QLatin1String(suffix));
        }
        for (const char* suffix : kSourceSuffixes) {
            candidates.append(QStringLiteral("source_") + pieceId + QLatin1Char('.') + QLatin1String(suffix));
        }
    }
    for (const QString& fileName : std::as_const(candidates)) {
        if (writtenFiles.contains(fileName)) continue;
        const QString path = destDir.filePath(fileName);
        const QFileInfo info(path);
        if (!info.exists() && !info.isSymLink()) continue;
        if (!QFile::remove(path)) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("古い駒画像を削除できませんでした: %1").arg(fileName);
            return false;
        }
    }
    return true;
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
    QImageReader reader(&buffer, suffix.toLatin1());
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > CustomPiecePack::kMaxRasterDimension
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
    const QString packId = CustomPiecePack::extractPackId(styleId);
    const QString root = PieceStyleCatalog::customPiecesDirectory();
    if (!CustomPiecePack::isSafePackId(packId) || !isRegularDirNoSymlink(root)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("カスタム駒フォルダが見つかりません。");
        return {};
    }
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    const QString candidate = QDir(canonicalRoot).filePath(packId);
    if (!isRegularDirNoSymlink(candidate)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("対象のカスタム駒フォルダが見つかりません。");
        return {};
    }
    const QString canonicalPack = QFileInfo(candidate).canonicalFilePath();
    const QString prefix = canonicalRoot.endsWith(QLatin1Char('/')) ? canonicalRoot : canonicalRoot + QLatin1Char('/');
    if (!canonicalPack.startsWith(prefix)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("対象パスがカスタム駒フォルダ外を指しています。");
        return {};
    }
    return canonicalPack;
}

bool validateRecipeBeforeSave(const PieceSetRecipe& recipe, QString* errorOut)
{
    const QString trimmedName = recipe.name.trimmed();
    if (trimmedName.isEmpty()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("駒セットの名前を入力してください。");
        return false;
    }
    if (trimmedName.size() > CustomPiecePack::kMaxMetadataFieldLength
        || recipe.author.trimmed().size() > CustomPiecePack::kMaxMetadataFieldLength
        || recipe.license.trimmed().size() > CustomPiecePack::kMaxMetadataFieldLength
        || recipe.description.trimmed().size() > CustomPiecePack::kMaxDescriptionLength) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("入力文字数が上限を超えています。");
        return false;
    }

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
    static constexpr const char* kNames[kPieceKindCount] = {
        "fu", "kyou", "kei", "gin", "kin", "kaku", "hi", "ou",
        "to", "narikyou", "narikei", "narigin", "uma", "ryuu"};
    const PieceKind kind = pieceKind(piece);
    const QString id = (kind == PieceKind::King && isWhitePiece(piece))
        ? QStringLiteral("gyoku")
        : QString::fromLatin1(kNames[static_cast<int>(kind)]);
    const int idx = PieceSetRecipe::indexOfPieceId(id);
    if (idx < 0) return {};
    const bool isGote = (isBlackPiece(piece) == flipped);
    return isGote ? gote[static_cast<std::size_t>(idx)] : sente[static_cast<std::size_t>(idx)];
}

PieceSetGenerator::FontCheckResult PieceSetGenerator::checkFontAndLabels(const PieceSetRecipe& recipe)
{
    FontCheckResult result;
    const std::optional<PieceLettering> lettering = resolveLetteringCached(recipe, &result.errorMessage);
    if (!lettering) return result;
    result.fontValid = true;

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        // 文字を重ねない画像の駒は、文字を使わない
        const PieceSetRecipe::ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(i)];
        if (face.hasImage() && !face.showsLabel()) continue;
        const QStringList chars = PieceLettering::characters(recipe.labels[static_cast<std::size_t>(i)]);
        if (chars.isEmpty()) {
            result.emptyLabelPieces.append(PieceSetRecipe::pieceDisplayName(i));
            continue;
        }
        QString missing;
        for (const QString& ch : chars) {
            if (!lettering->hasGlyph(ch) && !missing.contains(ch)) missing.append(ch);
        }
        if (!missing.isEmpty()) {
            result.missingGlyphs.append({PieceSetRecipe::pieceId(i), PieceSetRecipe::pieceDisplayName(i), missing});
        }
    }
    return result;
}

PieceSetGenerator::PreviewSet PieceSetGenerator::renderPreviewSet(const PieceSetRecipe& recipe, int pixelSize)
{
    PreviewSet preview;
    const int safeSize = qBound(32, pixelSize, 512);
    const std::optional<PieceLettering> lettering = resolveLetteringCached(recipe, nullptr);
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
            renderSinglePreview(recipe, *senteShape, glyphPath, i, false, safeSize);
        preview.gote[static_cast<std::size_t>(i)] =
            renderSinglePreview(recipe, *goteShape, glyphPath, i, true, safeSize);
    }
    preview.valid = true;
    return preview;
}

QList<QPainterPath> PieceSetGenerator::labelGlyphs(const PieceSetRecipe& recipe, int pieceIndex)
{
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) return {};
    const std::optional<PieceLettering> lettering = resolveLetteringCached(recipe, nullptr);
    if (!lettering) return {};
    return lettering->unitPaths(recipe.labels[static_cast<std::size_t>(pieceIndex)]);
}

QByteArray PieceSetGenerator::generateSvg(const PieceSetRecipe& recipe, int pieceIndex, bool gote, QString* errorOut)
{
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) {
        if (errorOut) *errorOut = tr("不正な駒番号です。");
        return {};
    }
    const std::optional<PieceLettering> lettering = resolveLetteringCached(recipe, errorOut);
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
    return serializeSvgPiece(recipe, *shape, glyphPath, pieceIndex, gote);
}

QString PieceSetGenerator::savePack(const PieceSetRecipe& recipe, const QString& overwriteStyleId, QString* errorOut)
{
    if (!validateRecipeBeforeSave(recipe, errorOut)) return {};

    const std::optional<PieceLettering> lettering = resolveLetteringCached(recipe, errorOut);
    if (!lettering) return {};

    // 一時フォルダで全ファイルを生成・検証してから最終配置する
    QTemporaryDir staging;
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

    QString targetDirPath;
    QString resultStyleId;
    bool createdNewDir = false;
    if (!overwriteStyleId.isEmpty()) {
        targetDirPath = resolvePackDirForReadOrWrite(overwriteStyleId, errorOut);
        if (targetDirPath.isEmpty()) return {};
        resultStyleId = overwriteStyleId;
    } else {
        const QString rootPath = PieceStyleCatalog::customPiecesDirectory();
        if (rootPath.isEmpty() || (!QFileInfo::exists(rootPath) && !QDir().mkpath(rootPath))
            || !isRegularDirNoSymlink(rootPath)) {
            if (errorOut) *errorOut = tr("カスタム駒フォルダを準備できませんでした。");
            return {};
        }
        const QDir rootDir(QFileInfo(rootPath).canonicalFilePath());
        const QString packId = allocateNewPackId(rootDir, recipe.name.trimmed(), errorOut);
        if (packId.isEmpty()) return {};
        if (!rootDir.mkdir(packId)) {
            if (errorOut) *errorOut = tr("保存先フォルダを作成できませんでした。");
            return {};
        }
        targetDirPath = rootDir.filePath(packId);
        resultStyleId = CustomPiecePack::makeCustomStyleId(packId);
        createdNewDir = true;
    }

    const QDir stagingDir(staging.path());
    const QDir destDir(targetDirPath);
    const QStringList files = stagingDir.entryList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QString& fileName : files) {
        QFile src(stagingDir.filePath(fileName));
        if (!src.open(QIODevice::ReadOnly)
            || !writeBytesAtomically(destDir.filePath(fileName), src.readAll(), errorOut)) {
            if (createdNewDir) QDir(targetDirPath).removeRecursively();
            return {};
        }
    }
    if (!createdNewDir && !removeStaleGeneratedFiles(destDir, files, errorOut)) return {};

    PieceStyleCatalog::reload();
    PieceImageProvider::instance().clearCache();
    if (!overwriteStyleId.isEmpty() && BoardAppearance::instance().pieceStyle() == resultStyleId) {
        BoardAppearance::instance().notifyPieceStyleReloaded();
    }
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
