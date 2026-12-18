/// @file custompiecepack.cpp
/// @brief カスタム駒パック（公開仕様 v1）の検証・取り込み・管理の実装

#include "custompiecepack.h"

#include "boundedfile.h"
#include "piececatalogmeta.h"
#include "piecepackrepository.h"
#include "privatefileio.h"
#include "safepackstorage.h"
#include "safesvg.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QSet>

#include <limits>

namespace {

constexpr const char* kCustomPrefix = "custom:";
constexpr const char* kSupportedSuffixes[] = {"svg", "png", "webp"};

bool validateSvgFile(const QString& filePath, bool verifyRendering, QString& errorMessage)
{
    QByteArray bytes;
    const BoundedFile::Result readResult = BoundedFile::read(filePath, CustomPiecePack::kMaxImageBytes, bytes);
    if (readResult != BoundedFile::Result::Ok) {
        errorMessage = BoundedFile::describe(readResult, filePath, CustomPiecePack::kMaxImageBytes);
        return false;
    }
    if (!SafeSvg::validateSvgBytes(bytes, SafeSvg::Policy::StrictCustom, errorMessage)) {
        return false;
    }
    if (verifyRendering && qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        // 読み込み済みバイト列から直接描画し、ファイル再オープン TOCTOU を排除する（H1）
        const QImage rendered = SafeSvg::renderSvgBytes(bytes, QSize(45, 45));
        if (rendered.isNull() || !SafePackStorage::hasVisiblePixels(rendered)) {
            errorMessage = QStringLiteral("SVG failed to render visible pixels");
            return false;
        }
    }
    return true;
}

bool validateRasterFile(const QString& filePath, const QString& expectedFormat, bool decodePixels,
                        QString& errorMessage)
{
    QByteArray bytes;
    const BoundedFile::Result readResult = BoundedFile::read(filePath, CustomPiecePack::kMaxImageBytes, bytes);
    if (readResult != BoundedFile::Result::Ok) {
        errorMessage = BoundedFile::describe(readResult, filePath, CustomPiecePack::kMaxImageBytes);
        return false;
    }
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::ReadOnly)) {
        errorMessage = QStringLiteral("Failed to open image buffer");
        return false;
    }
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAllocationLimit(32);
    const QByteArray detected = reader.format().toLower();
    if (detected.isEmpty()) {
        errorMessage = QStringLiteral("Unrecognized image format: %1").arg(reader.errorString());
        return false;
    }
    if (detected != expectedFormat.toLatin1()) {
        errorMessage = QStringLiteral("File content (%1) does not match extension (.%2)")
                           .arg(QString::fromLatin1(detected), expectedFormat);
        return false;
    }
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
        errorMessage = QStringLiteral("Image has invalid dimensions");
        return false;
    }
    if (size.width() > CustomPiecePack::kMaxRasterDimension || size.height() > CustomPiecePack::kMaxRasterDimension) {
        errorMessage = QStringLiteral("Image dimensions %1x%2 exceed maximum %3x%3")
                           .arg(size.width()).arg(size.height()).arg(CustomPiecePack::kMaxRasterDimension);
        return false;
    }
    if (decodePixels) {
        const QImage image = reader.read();
        if (image.isNull() || !SafePackStorage::hasVisiblePixels(image)) {
            errorMessage = QStringLiteral("Image failed to decode or is completely transparent");
            return false;
        }
    }
    return true;
}

QHash<QString, QString> collectRegularFiles(const QString& canonicalRoot, CustomPiecePack::ValidationResult& result)
{
    QHash<QString, QString> filesByName;
    const QDir dir(canonicalRoot);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    bool fileLimitExceeded = false;
    bool sizeLimitExceeded = false;
    for (const QFileInfo& entry : entries) {
        if (result.fileCount >= CustomPiecePack::kMaxPackFiles) {
            fileLimitExceeded = true;
            break;
        }
        const QString entryName = entry.fileName();
        if (entry.isSymLink()) {
            result.errors.append({QStringLiteral("symlink_rejected"), {}, entryName,
                                  QStringLiteral("Symbolic link is not allowed: %1").arg(entryName)});
            continue;
        }
        if (entry.isDir()) continue;
        QString canonicalFile;
        qint64 fileSize = 0;
        if (!SafePackStorage::isRegularFileWithin(dir.filePath(entryName), canonicalRoot, canonicalFile, &fileSize)) {
            result.errors.append({QStringLiteral("not_regular_file"), {}, entryName,
                                  QStringLiteral("Not a regular file inside pack directory: %1").arg(entryName)});
            continue;
        }
        if (fileSize < 0 || fileSize > std::numeric_limits<qint64>::max() - result.totalBytes) {
            result.totalBytes = std::numeric_limits<qint64>::max();
            sizeLimitExceeded = true;
            break;
        }
        result.totalBytes += fileSize;
        ++result.fileCount;
        filesByName.insert(entryName, canonicalFile);
        if (result.totalBytes > CustomPiecePack::kMaxPackTotalBytes) {
            sizeLimitExceeded = true;
            break;
        }
    }
    if (fileLimitExceeded) {
        result.errors.append({QStringLiteral("too_many_files"), {}, {},
                              QStringLiteral("Pack exceeds maximum file count (%1).").arg(CustomPiecePack::kMaxPackFiles)});
    }
    if (sizeLimitExceeded || result.totalBytes > CustomPiecePack::kMaxPackTotalBytes) {
        result.errors.append({QStringLiteral("pack_too_large"), {}, {},
                              QStringLiteral("Total pack size (%1 bytes) exceeds limit (%2 bytes).")
                                  .arg(result.totalBytes).arg(CustomPiecePack::kMaxPackTotalBytes)});
    }
    return filesByName;
}

void resolvePieceAssets(const QHash<QString, QString>& filesByName, CustomPiecePack::ValidationResult& result)
{
    const auto findExisting = [&](const QStringList& baseNames) -> QString {
        for (const QString& base : baseNames) {
            for (const char* suffix : kSupportedSuffixes) {
                const auto it = filesByName.constFind(base + QLatin1Char('.') + QLatin1String(suffix));
                if (it != filesByName.cend()) return it.value();
            }
        }
        return {};
    };

    QHash<QString, QString> senteResolved;
    QHash<QString, CustomPiecePack::ResolvedAsset> goteResolved;
    for (const PieceCatalogMeta::Entry& spec : PieceCatalogMeta::entries()) {
        const QString id = QString::fromLatin1(spec.id);
        const QString sentePath = findExisting({
            QStringLiteral("sente_") + id,
            QStringLiteral("Sente_") + id + QStringLiteral("45"),
            id,
        });
        if (!sentePath.isEmpty()) senteResolved.insert(id, sentePath);

        const QString gotePath = findExisting({
            QStringLiteral("gote_") + id,
            QStringLiteral("Gote_") + id + QStringLiteral("45"),
        });
        if (!gotePath.isEmpty()) {
            goteResolved.insert(id, {gotePath, false});
        } else if (!sentePath.isEmpty()) {
            goteResolved.insert(id, {sentePath, true});
            result.autoRotatedGote = true;
        }
    }

    if (!senteResolved.contains(QStringLiteral("gyoku")) && senteResolved.contains(QStringLiteral("ou"))) {
        senteResolved.insert(QStringLiteral("gyoku"), senteResolved.value(QStringLiteral("ou")));
        result.gyokuFallsBackToOu = true;
    }
    if (!goteResolved.contains(QStringLiteral("gyoku")) && goteResolved.contains(QStringLiteral("ou"))) {
        goteResolved.insert(QStringLiteral("gyoku"), goteResolved.value(QStringLiteral("ou")));
        result.gyokuFallsBackToOu = true;
    }

    for (const PieceCatalogMeta::Entry& spec : PieceCatalogMeta::entries()) {
        const QString id = QString::fromLatin1(spec.id);
        if (!senteResolved.contains(id)) {
            if (spec.required) {
                result.errors.append({QStringLiteral("missing_piece"), id, {},
                                      QStringLiteral("Missing required piece image: %1").arg(id)});
            }
            continue;
        }
        result.assets.insert(PieceCatalogMeta::assetKey(id, false), {senteResolved.value(id), false});
        if (goteResolved.contains(id)) {
            result.assets.insert(PieceCatalogMeta::assetKey(id, true), goteResolved.value(id));
        } else {
            result.assets.insert(PieceCatalogMeta::assetKey(id, true), {senteResolved.value(id), true});
            result.autoRotatedGote = true;
        }
    }

    if (result.autoRotatedGote) {
        result.warnings.append(QStringLiteral(
            "Gote piece images are omitted; Sente images will be rotated 180 degrees automatically."));
    }
    if (result.gyokuFallsBackToOu) {
        result.warnings.append(QStringLiteral("gyoku image is omitted; ou image will be used for gyoku."));
    }
}

void validateReferencedImages(bool verifyRendering, bool decodeRasterPixels, CustomPiecePack::ValidationResult& result)
{
    QSet<QString> validatedFiles;
    for (auto it = result.assets.constBegin(); it != result.assets.constEnd(); ++it) {
        const QString& filePath = it.value().filePath;
        if (validatedFiles.contains(filePath)) continue;
        validatedFiles.insert(filePath);

        const QFileInfo fi(filePath);
        const QString fileName = fi.fileName();
        const qint64 fileSize = fi.size();
        if (fileSize <= 0) {
            result.errors.append({QStringLiteral("empty_file"), {}, fileName,
                                  QStringLiteral("Image file is empty: %1").arg(fileName)});
            continue;
        }
        if (fileSize > CustomPiecePack::kMaxImageBytes) {
            result.errors.append({QStringLiteral("file_too_large"), {}, fileName,
                                  QStringLiteral("Image file exceeds %1 bytes: %2 (%3 bytes)")
                                      .arg(CustomPiecePack::kMaxImageBytes).arg(fileName).arg(fileSize)});
            continue;
        }
        const QString suffix = fi.suffix().toLower();
        QString detailError;
        bool ok = false;
        if (suffix == QLatin1String("svg")) {
            ok = validateSvgFile(filePath, verifyRendering, detailError);
        } else if (suffix == QLatin1String("png") || suffix == QLatin1String("webp")) {
            ok = validateRasterFile(filePath, suffix, decodeRasterPixels, detailError);
        } else {
            detailError = QStringLiteral("Unsupported extension: .%1").arg(suffix);
        }
        if (!ok) {
            result.errors.append({QStringLiteral("invalid_image"), {}, fileName,
                                  QStringLiteral("%1: %2").arg(fileName, detailError)});
        }
    }
}

/// 画像の駒の元画像（`source_<piece>.png|jpg`）を確かめる。駒の表示には使わないので、読めないものは
/// エラーにせず警告にして入れない
void resolveSourceImages(const QHash<QString, QString>& filesByName, CustomPiecePack::ValidationResult& result)
{
    struct SourceSuffix {
        const char* suffix;
        const char* format;
    };
    static constexpr SourceSuffix kSourceSuffixes[] = {{"png", "png"}, {"jpg", "jpeg"}};

    for (const PieceCatalogMeta::Entry& spec : PieceCatalogMeta::entries()) {
        const QString id = QString::fromLatin1(spec.id);
        for (const SourceSuffix& candidate : kSourceSuffixes) {
            const QString fileName = QStringLiteral("source_") + id + QLatin1Char('.') + QLatin1String(candidate.suffix);
            const auto it = filesByName.constFind(fileName);
            if (it == filesByName.cend()) continue;
            QString detailError;
            const qint64 fileSize = QFileInfo(it.value()).size();
            if (fileSize <= 0 || fileSize > CustomPiecePack::kMaxImageBytes) {
                detailError = QStringLiteral("File size %1 bytes is out of range").arg(fileSize);
            } else if (validateRasterFile(it.value(), QString::fromLatin1(candidate.format), true, detailError)) {
                result.sourceImages.insert(id, it.value());
                break;
            }
            result.warnings.append(QStringLiteral("Source image ignored: %1: %2").arg(fileName, detailError));
        }
    }
}

QString resolveCustomPackDirectory(const QString& styleId, QString* errorOut)
{
    return SafePackStorage::resolvePackDirectory(
        PiecePackRepository::instance().customPiecesDirectory(),
        CustomPiecePack::extractPackId(styleId), errorOut);
}

/// 元画像を写すか（取り込みは写し、配るための書き出しは写さない）
enum class SourceImages { Copy, Omit };

bool copyValidatedPackFiles(const CustomPiecePack::ValidationResult& validation, const QDir& destDir,
                            SourceImages sourceImages, QString* errorOut)
{
    QStringList srcFiles;
    for (auto it = validation.assets.constBegin(); it != validation.assets.constEnd(); ++it) {
        srcFiles.append(it.value().filePath);
    }
    if (sourceImages == SourceImages::Copy) srcFiles.append(validation.sourceImages.values());

    QSet<QString> copied;
    for (const QString& srcFile : std::as_const(srcFiles)) {
        if (copied.contains(srcFile)) continue;
        copied.insert(srcFile);
        QByteArray bytes;
        const BoundedFile::Result res = BoundedFile::read(srcFile, CustomPiecePack::kMaxImageBytes, bytes);
        if (res != BoundedFile::Result::Ok) {
            if (errorOut) *errorOut = BoundedFile::describe(res, srcFile, CustomPiecePack::kMaxImageBytes);
            return false;
        }
        if (!SafePackStorage::writeBytesAtomically(destDir.filePath(QFileInfo(srcFile).fileName()), bytes, errorOut)) {
            return false;
        }
    }

    const QString srcManifest = QDir(validation.canonicalDirectory).filePath(QStringLiteral("manifest.json"));
    if (QFileInfo::exists(srcManifest)) {
        // 書き出し・外部取り込みの双方でローカル専用 font.filePath を除去し、プライバシー漏洩と
        // Windows UNC 自動アクセスを防ぐ（H2）
        SafePackStorage::Manifest sanitized;
        QList<SafePackStorage::ManifestIssue> issues;
        if (!SafePackStorage::parseManifestFile(srcManifest, sanitized, issues)) {
            if (errorOut) {
                *errorOut = issues.isEmpty() ? QStringLiteral("Invalid manifest.json") : issues.first().message;
            }
            return false;
        }
        if (sanitized.hasGeneratorRecipe && sanitized.generator.value(QStringLiteral("font")).isObject()) {
            QJsonObject fontObj = sanitized.generator.value(QStringLiteral("font")).toObject();
            if (fontObj.contains(QStringLiteral("filePath"))) {
                fontObj.remove(QStringLiteral("filePath"));
                if (fontObj.value(QStringLiteral("source")).toString() == QLatin1String("file")) {
                    fontObj[QStringLiteral("source")] = QStringLiteral("system");
                }
                sanitized.generator[QStringLiteral("font")] = fontObj;
            }
        }
        const QByteArray bytes = SafePackStorage::serializeManifest(sanitized);
        if (!SafePackStorage::writeBytesAtomically(destDir.filePath(QStringLiteral("manifest.json")), bytes, errorOut)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool CustomPiecePack::isCustomStyleId(const QString& styleId)
{
    return styleId.startsWith(QLatin1String(kCustomPrefix));
}

bool CustomPiecePack::isSafePackId(const QString& packId)
{
    return SafePackStorage::isSafePackId(packId);
}

QString CustomPiecePack::makeCustomStyleId(const QString& packId)
{
    return QLatin1String(kCustomPrefix) + packId;
}

QString CustomPiecePack::extractPackId(const QString& styleId)
{
    if (!isCustomStyleId(styleId)) return {};
    return styleId.mid(static_cast<qsizetype>(std::char_traits<char>::length(kCustomPrefix)));
}

QString CustomPiecePack::defaultRootDirectory()
{
    return PiecePackRepository::defaultRootDirectory();
}

static CustomPiecePack::ValidationResult validateDirectoryImpl(const QString& directoryPath, bool verifyRendering,
                                                               bool decodeRasterPixels, bool includeSourceImages)
{
    CustomPiecePack::ValidationResult result;
    if (directoryPath.isEmpty() || directoryPath.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(directoryPath)) {
        result.errors.append({QStringLiteral("invalid_directory"), {}, {}, QStringLiteral("Directory path is empty.")});
        return result;
    }
    const QString cleanedPath = SafePackStorage::stripTrailingSlashes(directoryPath);
    const QFileInfo dirInfo(cleanedPath);
    if (dirInfo.isSymLink()) {
        result.errors.append({QStringLiteral("symlink_rejected"), {}, dirInfo.fileName(),
                              QStringLiteral("Symbolic link directories are not allowed.")});
        return result;
    }
    if (!SafePackStorage::isRegularDirNoSymlink(cleanedPath)) {
        result.errors.append({QStringLiteral("invalid_directory"), {}, {},
                              QStringLiteral("Directory does not exist or is not a regular directory.")});
        return result;
    }

    const QString canonicalRoot = dirInfo.canonicalFilePath();
    if (canonicalRoot.isEmpty()) {
        result.errors.append({QStringLiteral("invalid_directory"), {}, {},
                              QStringLiteral("Could not resolve canonical directory path.")});
        return result;
    }
    result.canonicalDirectory = canonicalRoot;
    result.metadata.name = dirInfo.fileName();

    const QHash<QString, QString> filesByName = collectRegularFiles(canonicalRoot, result);
    if (const auto it = filesByName.constFind(QStringLiteral("manifest.json")); it != filesByName.cend()) {
        QList<SafePackStorage::ManifestIssue> manifestIssues;
        SafePackStorage::parseManifestFile(it.value(), result.metadata, manifestIssues);
        for (const SafePackStorage::ManifestIssue& issue : std::as_const(manifestIssues)) {
            result.errors.append({issue.code, {}, QStringLiteral("manifest.json"), issue.message});
        }
    }
    if (result.metadata.name.trimmed().isEmpty()) result.metadata.name = dirInfo.fileName();

    resolvePieceAssets(filesByName, result);
    validateReferencedImages(verifyRendering, decodeRasterPixels, result);
    if (includeSourceImages) {
        resolveSourceImages(filesByName, result);
    }
    result.valid = result.errors.isEmpty() && result.assets.size() == PieceCatalogMeta::kPieceCount * 2;
    return result;
}

CustomPiecePack::ValidationResult CustomPiecePack::validateDirectory(const QString& directoryPath, bool verifyRendering)
{
    return validateDirectoryImpl(directoryPath, verifyRendering, /*decodeRasterPixels=*/true,
                                 /*includeSourceImages=*/true);
}

CustomPiecePack::ValidationResult CustomPiecePack::validateDirectoryForCatalog(const QString& directoryPath)
{
    return validateDirectoryImpl(directoryPath, /*verifyRendering=*/false, /*decodeRasterPixels=*/false,
                                 /*includeSourceImages=*/false);
}

QString CustomPiecePack::formatIssueForUi(const Issue& issue)
{
    if (issue.code == QLatin1String("missing_piece")) return tr("必須の駒画像が不足しています: %1").arg(issue.piece);
    if (issue.code == QLatin1String("file_too_large")) {
        return tr("画像サイズが上限（2 MB）を超えています: %1").arg(issue.file);
    }
    if (issue.code == QLatin1String("pack_too_large")) return tr("駒パック全体のサイズが上限（32 MB）を超えています。");
    if (issue.code == QLatin1String("symlink_rejected")) return tr("シンボリックリンクは読み込めません: %1").arg(issue.file);
    if (issue.code == QLatin1String("invalid_manifest") || issue.code == QLatin1String("unsupported_schema")) {
        return tr("manifest.json が不正です: %1").arg(issue.message);
    }
    if (issue.code == QLatin1String("invalid_image") || issue.code == QLatin1String("empty_file")) {
        return tr("画像ファイルを読み込めません: %1").arg(issue.message);
    }
    return issue.message;
}

QJsonObject CustomPiecePack::validationToJson(const ValidationResult& result)
{
    QJsonArray errors;
    for (const Issue& issue : result.errors) {
        QJsonObject e;
        e[QStringLiteral("code")] = issue.code;
        if (!issue.piece.isEmpty()) e[QStringLiteral("piece")] = issue.piece;
        if (!issue.file.isEmpty()) e[QStringLiteral("file")] = issue.file;
        e[QStringLiteral("message")] = issue.message;
        errors.append(e);
    }
    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("valid")] = result.valid;
    obj[QStringLiteral("directory")] = result.canonicalDirectory;
    obj[QStringLiteral("name")] = result.metadata.name;
    obj[QStringLiteral("author")] = result.metadata.author;
    obj[QStringLiteral("license")] = result.metadata.license;
    obj[QStringLiteral("description")] = result.metadata.description;
    obj[QStringLiteral("has_generator_recipe")] = result.metadata.hasGeneratorRecipe;
    obj[QStringLiteral("file_count")] = result.fileCount;
    obj[QStringLiteral("total_bytes")] = static_cast<double>(result.totalBytes);
    obj[QStringLiteral("auto_rotated_gote")] = result.autoRotatedGote;
    obj[QStringLiteral("gyoku_falls_back_to_ou")] = result.gyokuFallsBackToOu;
    obj[QStringLiteral("errors")] = errors;
    obj[QStringLiteral("warnings")] = QJsonArray::fromStringList(result.warnings);
    return obj;
}

QString CustomPiecePack::importFromDirectory(const QString& sourceDir, QStringList* uiErrorsOut, QString* displayNameOut)
{
    const ValidationResult validation = validateDirectory(sourceDir, true);
    if (!validation.valid) {
        if (uiErrorsOut) {
            uiErrorsOut->clear();
            for (const Issue& issue : validation.errors) uiErrorsOut->append(formatIssueForUi(issue));
        }
        return {};
    }

    QString canonicalRoot;
    QString rootError;
    if (!SafePackStorage::prepareCustomRoot(
            PiecePackRepository::instance().customPiecesDirectory(), canonicalRoot, &rootError)) {
        if (uiErrorsOut) *uiErrorsOut = {rootError};
        return {};
    }

    const QDir rootDir(canonicalRoot);
    const QString baseId = SafePackStorage::sanitizePackId(QFileInfo(validation.canonicalDirectory).fileName(),
                                                           QStringLiteral("custom_pack"));
    QString allocError;
    const QString packId = SafePackStorage::allocateUniquePackId(rootDir, baseId, &allocError);
    if (packId.isEmpty()) {
        if (uiErrorsOut) *uiErrorsOut = {allocError};
        return {};
    }

    const QString destPath = rootDir.filePath(packId);
    if (!rootDir.mkdir(packId)) {
        if (uiErrorsOut) *uiErrorsOut = {tr("取り込み先フォルダを作成できませんでした: %1").arg(destPath)};
        return {};
    }

    QString copyError;
    if (!copyValidatedPackFiles(validation, QDir(destPath), SourceImages::Copy, &copyError)) {
        QDir(destPath).removeRecursively();
        if (uiErrorsOut) *uiErrorsOut = {tr("ファイルのコピーに失敗しました: %1").arg(copyError)};
        return {};
    }

    const QString styleId = makeCustomStyleId(packId);
    PiecePackRepository::instance().notifyChanged(PiecePackRepository::ChangeKind::Added, styleId);
    if (displayNameOut) *displayNameOut = validation.metadata.name;
    return styleId;
}

bool CustomPiecePack::updateMetadata(const QString& styleId, const Metadata& metadata, QString* errorOut)
{
    const QString packDir = resolveCustomPackDirectory(styleId, errorOut);
    if (packDir.isEmpty()) return false;

    Metadata merged = metadata;
    merged.name = merged.name.trimmed();
    merged.author = merged.author.trimmed();
    merged.license = merged.license.trimmed();
    merged.description = merged.description.trimmed();
    if (merged.name.isEmpty()) {
        if (errorOut) *errorOut = tr("表示名を入力してください。");
        return false;
    }
    if (!SafePackStorage::validateMetadata(merged, errorOut)) return false;

    const ValidationResult current = validateDirectory(packDir, false);
    if (current.metadata.hasGeneratorRecipe && !merged.hasGeneratorRecipe) {
        merged.hasGeneratorRecipe = true;
        merged.generator = current.metadata.generator;
    }

    if (!SafePackStorage::writeBytesAtomically(QDir(packDir).filePath(QStringLiteral("manifest.json")),
                                               SafePackStorage::serializeManifest(merged), errorOut)) {
        return false;
    }
    PiecePackRepository::instance().notifyChanged(PiecePackRepository::ChangeKind::Updated, styleId);
    return true;
}

bool CustomPiecePack::exportToDirectory(const QString& styleId, const QString& destDirPath, QString* errorOut)
{
    const QString packDir = resolveCustomPackDirectory(styleId, errorOut);
    if (packDir.isEmpty()) return false;

    QString canonicalDest;
    if (!SafePackStorage::prepareWritableDirectory(destDirPath, canonicalDest, errorOut)) return false;
    if (canonicalDest == packDir) {
        if (errorOut) *errorOut = tr("書き出し先に元のフォルダと同じ場所は指定できません。");
        return false;
    }

    const ValidationResult validation = validateDirectory(packDir, false);
    if (!validation.valid) {
        if (errorOut) *errorOut = tr("書き出し元のカスタム駒パックが有効ではありません。");
        return false;
    }
    return copyValidatedPackFiles(validation, QDir(canonicalDest), SourceImages::Omit, errorOut);
}

bool CustomPiecePack::removePack(const QString& styleId, QString* errorOut)
{
    const QString packDirPath = resolveCustomPackDirectory(styleId, errorOut);
    if (packDirPath.isEmpty()) return false;
    if (!SafePackStorage::removeFlatDirectory(packDirPath, errorOut)) return false;

    PiecePackRepository::instance().notifyChanged(PiecePackRepository::ChangeKind::Removed, styleId);
    return true;
}
