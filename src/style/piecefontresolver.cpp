/// @file piecefontresolver.cpp
/// @brief アプリ内駒制作機能の書体読み込み・キャッシュ・グリフ検査の実装

#include "piecefontresolver.h"

#include "boundedfile.h"
#include "piecebundledfont.h"
#include "safepackstorage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QFont>
#include <QMutex>
#include <QMutexLocker>

#include <atomic>
#include <cstddef>

namespace {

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
        if (PieceSetRecipe::isSafeFontFilePath(key.filePath)) {
            const QFileInfo fi(key.filePath);
            if (fi.exists() && !fi.isSymLink() && fi.isFile()) {
                key.fileSize = fi.size();
                key.fileMtimeMs = fi.lastModified().toMSecsSinceEpoch();
            }
        }
    } else if (recipe.fontSource == PieceSetRecipe::FontSource::System) {
        key.family = recipe.fontFamily.trimmed().isEmpty()
            ? PieceSetRecipe::defaultFontFamily()
            : recipe.fontFamily.trimmed();
        key.weight = qBound(100, recipe.fontWeight, 900);
    }
    return key;
}

QRawFont resolveFileRawFont(const PieceSetRecipe& recipe, QString* errorOut)
{
    const QString path = recipe.fontFilePath.trimmed();
    if (path.isEmpty()) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator", "フォントファイルを指定してください。");
        }
        return {};
    }
    if (!PieceSetRecipe::isSafeFontFilePath(path)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate(
                "PieceSetGenerator", "フォントファイルのパスが安全ではありません。");
        }
        return {};
    }
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != QLatin1String("ttf") && suffix != QLatin1String("otf") && suffix != QLatin1String("ttc")) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator",
                                                    "対応しているフォント形式は .ttf / .otf / .ttc です。");
        }
        return {};
    }
    if (!SafePackStorage::isRegularFileNoSymlink(path)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate(
                "PieceSetGenerator", "フォントファイルを読み込めません（存在しないかシンボリックリンクです）。");
        }
        return {};
    }
    QByteArray fontBytes;
    const BoundedFile::Result readRes = BoundedFile::read(path, PieceFontResolver::kMaxFontFileBytes, fontBytes);
    if (readRes == BoundedFile::Result::TooLarge) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator",
                                                    "フォントファイルのサイズが上限（32 MB）を超えています。");
        }
        return {};
    }
    if (readRes != BoundedFile::Result::Ok || fontBytes.isEmpty()) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator", "フォントファイルを読み込めませんでした。");
        }
        return {};
    }
    const QRawFont raw(fontBytes, 1000.0, QFont::PreferNoHinting);
    if (!raw.isValid()) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator", "有効なフォントファイルではありません。");
        }
        return {};
    }
    return raw;
}

struct LetteringCache {
    QMutex mutex;
    bool hasCache = false;
    FontCacheKey key;
    std::optional<PieceLettering> lettering;
};

LetteringCache& letteringCache()
{
    static LetteringCache s;
    return s;
}

void cleanupLetteringCache()
{
    LetteringCache& cache = letteringCache();
    QMutexLocker lock(&cache.mutex);
    cache.lettering.reset();
    cache.hasCache = false;
}

void ensureLetteringCleanupRegistered()
{
    static std::atomic<bool> registered{false};
    if (!registered.exchange(true)) {
        qAddPostRoutine(cleanupLetteringCache);
    }
}

} // namespace

namespace PieceFontResolver {

QRawFont resolveRawFont(const PieceSetRecipe& recipe, QString* errorOut)
{
    if (recipe.fontSource == PieceSetRecipe::FontSource::Bundled) {
        QRawFont raw = PieceBundledFont::rawFont();
        if (!raw.isValid() && errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator",
                                                    "同梱の楷書体（%1）を読み込めませんでした。")
                            .arg(PieceBundledFont::displayName());
        }
        return raw;
    }
    if (recipe.fontSource == PieceSetRecipe::FontSource::File) {
        return resolveFileRawFont(recipe, errorOut);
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
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator", "指定された書体を読み込めませんでした。");
        }
        return {};
    }
    return raw;
}

std::optional<PieceLettering> resolveLetteringCached(const PieceSetRecipe& recipe, QString* errorOut)
{
    ensureLetteringCleanupRegistered();
    LetteringCache& cache = letteringCache();

    const FontCacheKey key = fontCacheKeyFor(recipe);
    {
        QMutexLocker lock(&cache.mutex);
        if (cache.hasCache && cache.key == key && cache.lettering) {
            return *cache.lettering;
        }
    }

    const QRawFont rawFont = resolveRawFont(recipe, errorOut);
    if (!rawFont.isValid()) return std::nullopt;
    PieceLettering lettering(rawFont);
    {
        QMutexLocker lock(&cache.mutex);
        cache.key = key;
        cache.lettering = lettering;
        cache.hasCache = true;
    }
    return lettering;
}

FontCheckResult checkFontAndLabels(const PieceSetRecipe& recipe)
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

} // namespace PieceFontResolver
