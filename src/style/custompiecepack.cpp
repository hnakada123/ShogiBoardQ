/// @file custompiecepack.cpp
/// @brief カスタム駒パック（公開仕様 v1）の検証・取り込み・管理の実装

#include "custompiecepack.h"

#include "appearancesettings.h"
#include "apppaths.h"
#include "boardappearance.h"
#include "boundedfile.h"
#include "piecestylecatalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QXmlStreamReader>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace {

constexpr const char* kCustomPrefix = "custom:";

struct PieceSpec {
    const char* id;
    bool required;
};

constexpr PieceSpec kPieceSpecs[] = {
    {"fu", true}, {"kyou", true}, {"kei", true}, {"gin", true}, {"kin", true},
    {"kaku", true}, {"hi", true}, {"ou", true}, {"gyoku", false},
    {"to", true}, {"narikyou", true}, {"narikei", true}, {"narigin", true},
    {"uma", true}, {"ryuu", true},
};

constexpr const char* kSupportedSuffixes[] = {"svg", "png", "webp"};

QString withTrailingSlash(const QString& dirPath)
{
    if (dirPath.isEmpty()) return {};
    return dirPath.endsWith(QLatin1Char('/')) ? dirPath : dirPath + QLatin1Char('/');
}

bool isRegularDirectoryNoSymlink(const QString& path)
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

bool isRegularFileNoSymlinkWithin(const QString& candidatePath, const QString& canonicalBase,
                                  QString& canonicalOut, qint64& sizeOut)
{
    canonicalOut.clear();
    sizeOut = 0;
    if (candidatePath.isEmpty() || canonicalBase.isEmpty() || candidatePath.contains(QChar(u'\0'))) return false;
    const QFileInfo info(candidatePath);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(candidatePath).constData(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
#endif
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || !canonical.startsWith(withTrailingSlash(canonicalBase))) return false;
    canonicalOut = canonical;
    sizeOut = info.size();
    return true;
}

bool hasVisiblePixels(const QImage& image)
{
    if (image.isNull()) return false;
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < argb.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(line[x]) > 0) return true;
        }
    }
    return false;
}

bool validateSvgFile(const QString& filePath, bool verifyRendering, QString& errorMessage)
{
    QByteArray bytes;
    const BoundedFile::Result readResult = BoundedFile::read(filePath, CustomPiecePack::kMaxImageBytes, bytes);
    if (readResult != BoundedFile::Result::Ok) {
        errorMessage = BoundedFile::describe(readResult, filePath, CustomPiecePack::kMaxImageBytes);
        return false;
    }
    QXmlStreamReader xml(bytes);
    bool foundSvgRoot = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            foundSvgRoot = (xml.name().compare(QLatin1String("svg"), Qt::CaseInsensitive) == 0);
            break;
        }
    }
    if (!foundSvgRoot) {
        errorMessage = QStringLiteral("Root element is not <svg>");
        return false;
    }
    while (!xml.atEnd()) xml.readNext();
    if (xml.hasError()) {
        errorMessage = QStringLiteral("Invalid SVG XML: %1").arg(xml.errorString());
        return false;
    }
    if (verifyRendering && qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        const QPixmap rendered = QIcon(filePath).pixmap(45, 45);
        if (rendered.isNull() || !hasVisiblePixels(rendered.toImage())) {
            errorMessage = QStringLiteral("SVG failed to render visible pixels");
            return false;
        }
    }
    return true;
}

bool validateRasterFile(const QString& filePath, const QString& expectedFormat, bool decodePixels,
                        QString& errorMessage)
{
    QImageReader reader(filePath);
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
        if (image.isNull() || !hasVisiblePixels(image)) {
            errorMessage = QStringLiteral("Image failed to decode or is completely transparent");
            return false;
        }
    }
    return true;
}

void parseManifest(const QString& manifestPath, CustomPiecePack::ValidationResult& result)
{
    QByteArray bytes;
    const BoundedFile::Result readResult = BoundedFile::read(manifestPath, CustomPiecePack::kMaxManifestBytes, bytes);
    if (readResult != BoundedFile::Result::Ok) {
        result.errors.append({QStringLiteral("invalid_manifest"), {}, QStringLiteral("manifest.json"),
                              BoundedFile::describe(readResult, manifestPath, CustomPiecePack::kMaxManifestBytes)});
        return;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        result.errors.append({QStringLiteral("invalid_manifest"), {}, QStringLiteral("manifest.json"),
                              QStringLiteral("Invalid JSON in manifest.json: %1").arg(parseError.errorString())});
        return;
    }
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("schemaVersion"))) {
        const QJsonValue ver = obj.value(QStringLiteral("schemaVersion"));
        if (!ver.isDouble() || ver.toInt(-1) != CustomPiecePack::kSchemaVersion
            || static_cast<double>(ver.toInt(-1)) != ver.toDouble()) {
            result.errors.append({QStringLiteral("unsupported_schema"), {}, QStringLiteral("manifest.json"),
                                  QStringLiteral("manifest.json schemaVersion must be %1")
                                      .arg(CustomPiecePack::kSchemaVersion)});
            return;
        }
    }

    const auto readStringField = [&](const QString& key, int maxLen, QString& out) {
        if (!obj.contains(key) || obj.value(key).isNull()) return;
        const QJsonValue val = obj.value(key);
        if (!val.isString()) {
            result.errors.append({QStringLiteral("invalid_manifest"), {}, QStringLiteral("manifest.json"),
                                  QStringLiteral("manifest.json field \"%1\" must be a string").arg(key)});
            return;
        }
        const QString text = val.toString().trimmed();
        if (text.size() > maxLen) {
            result.errors.append({QStringLiteral("invalid_manifest"), {}, QStringLiteral("manifest.json"),
                                  QStringLiteral("manifest.json field \"%1\" exceeds %2 characters")
                                      .arg(key).arg(maxLen)});
            return;
        }
        out = text;
    };

    readStringField(QStringLiteral("name"), CustomPiecePack::kMaxMetadataFieldLength, result.metadata.name);
    readStringField(QStringLiteral("author"), CustomPiecePack::kMaxMetadataFieldLength, result.metadata.author);
    readStringField(QStringLiteral("license"), CustomPiecePack::kMaxMetadataFieldLength, result.metadata.license);
    readStringField(QStringLiteral("description"), CustomPiecePack::kMaxDescriptionLength, result.metadata.description);

    if (obj.contains(QStringLiteral("generator")) && !obj.value(QStringLiteral("generator")).isNull()) {
        if (obj.value(QStringLiteral("generator")).isObject()) {
            result.metadata.hasGeneratorRecipe = true;
            result.metadata.generator = obj.value(QStringLiteral("generator")).toObject();
        } else {
            result.errors.append({QStringLiteral("invalid_manifest"), {}, QStringLiteral("manifest.json"),
                                  QStringLiteral("manifest.json field \"generator\" must be an object")});
        }
    }
}

QHash<QString, QString> collectRegularFiles(const QString& canonicalRoot, CustomPiecePack::ValidationResult& result)
{
    QHash<QString, QString> filesByName;
    const QDir dir(canonicalRoot);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : entries) {
        const QString entryName = entry.fileName();
        if (entry.isSymLink()) {
            result.errors.append({QStringLiteral("symlink_rejected"), {}, entryName,
                                  QStringLiteral("Symbolic link is not allowed: %1").arg(entryName)});
            continue;
        }
        if (entry.isDir()) continue;
        QString canonicalFile;
        qint64 fileSize = 0;
        if (!isRegularFileNoSymlinkWithin(dir.filePath(entryName), canonicalRoot, canonicalFile, fileSize)) {
            result.errors.append({QStringLiteral("not_regular_file"), {}, entryName,
                                  QStringLiteral("Not a regular file inside pack directory: %1").arg(entryName)});
            continue;
        }
        result.totalBytes += fileSize;
        ++result.fileCount;
        filesByName.insert(entryName, canonicalFile);
    }
    if (result.totalBytes > CustomPiecePack::kMaxPackTotalBytes) {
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
    for (const PieceSpec& spec : kPieceSpecs) {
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

    for (const PieceSpec& spec : kPieceSpecs) {
        const QString id = QString::fromLatin1(spec.id);
        if (!senteResolved.contains(id)) {
            if (spec.required) {
                result.errors.append({QStringLiteral("missing_piece"), id, {},
                                      QStringLiteral("Missing required piece image: %1").arg(id)});
            }
            continue;
        }
        result.assets.insert(QStringLiteral("Sente_") + id, {senteResolved.value(id), false});
        if (goteResolved.contains(id)) {
            result.assets.insert(QStringLiteral("Gote_") + id, goteResolved.value(id));
        } else {
            result.assets.insert(QStringLiteral("Gote_") + id, {senteResolved.value(id), true});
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

    for (const PieceSpec& spec : kPieceSpecs) {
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

QString sanitizePackIdFromFolderName(const QString& folderName)
{
    QString cleaned;
    cleaned.reserve(folderName.size());
    for (const QChar ch : folderName.trimmed()) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
            cleaned.append(ch);
        } else if (ch == QLatin1Char(' ')) {
            cleaned.append(QLatin1Char('_'));
        }
    }
    while (cleaned.startsWith(QLatin1Char('.'))) cleaned.remove(0, 1);
    while (cleaned.endsWith(QLatin1Char('.'))) cleaned.chop(1);
    if (cleaned.size() > CustomPiecePack::kMaxPackIdLength - 6) {
        cleaned.truncate(CustomPiecePack::kMaxPackIdLength - 6);
    }
    if (!CustomPiecePack::isSafePackId(cleaned)) cleaned = QStringLiteral("custom_pack");
    return cleaned;
}

bool writeTextAtomically(const QString& targetPath, const QByteArray& data, QString* errorOut)
{
    if (QFileInfo(targetPath).isSymLink()) {
        if (errorOut) *errorOut = QStringLiteral("Refusing to overwrite symbolic link: %1").arg(targetPath);
        return false;
    }
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    if (file.write(data) != data.size() || !file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        file.cancelWriting();
        return false;
    }
    return true;
}

QByteArray serializeManifest(const CustomPiecePack::Metadata& metadata)
{
    QJsonObject obj;
    obj[QStringLiteral("schemaVersion")] = CustomPiecePack::kSchemaVersion;
    if (!metadata.name.trimmed().isEmpty()) obj[QStringLiteral("name")] = metadata.name.trimmed();
    if (!metadata.author.trimmed().isEmpty()) obj[QStringLiteral("author")] = metadata.author.trimmed();
    if (!metadata.license.trimmed().isEmpty()) obj[QStringLiteral("license")] = metadata.license.trimmed();
    if (!metadata.description.trimmed().isEmpty()) obj[QStringLiteral("description")] = metadata.description.trimmed();
    if (metadata.hasGeneratorRecipe) obj[QStringLiteral("generator")] = metadata.generator;
    return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

QString resolveCustomPackDirectory(const QString& styleId, QString* errorOut)
{
    const QString packId = CustomPiecePack::extractPackId(styleId);
    if (!CustomPiecePack::isSafePackId(packId)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid custom piece style ID.");
        return {};
    }
    const QString root = PieceStyleCatalog::customPiecesDirectory();
    if (root.isEmpty() || !isRegularDirectoryNoSymlink(root)) {
        if (errorOut) *errorOut = QStringLiteral("Custom pieces directory is unavailable.");
        return {};
    }
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    const QString candidate = QDir(canonicalRoot).filePath(packId);
    if (!isRegularDirectoryNoSymlink(candidate)) {
        if (errorOut) *errorOut = QStringLiteral("Custom piece pack directory does not exist.");
        return {};
    }
    const QString canonicalDir = QFileInfo(candidate).canonicalFilePath();
    if (canonicalDir.isEmpty() || !canonicalDir.startsWith(withTrailingSlash(canonicalRoot))) {
        if (errorOut) *errorOut = QStringLiteral("Custom piece pack directory escaped base directory.");
        return {};
    }
    return canonicalDir;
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
        if (!writeTextAtomically(destDir.filePath(QFileInfo(srcFile).fileName()), bytes, errorOut)) return false;
    }

    const QString srcManifest = QDir(validation.canonicalDirectory).filePath(QStringLiteral("manifest.json"));
    if (QFileInfo::exists(srcManifest)) {
        QByteArray bytes;
        const BoundedFile::Result res = BoundedFile::read(srcManifest, CustomPiecePack::kMaxManifestBytes, bytes);
        if (res != BoundedFile::Result::Ok) {
            if (errorOut) *errorOut = BoundedFile::describe(res, srcManifest, CustomPiecePack::kMaxManifestBytes);
            return false;
        }
        if (!writeTextAtomically(destDir.filePath(QStringLiteral("manifest.json")), bytes, errorOut)) return false;
    }
    return true;
}

} // namespace

QStringList CustomPiecePack::pieceIdentifiers()
{
    QStringList list;
    list.reserve(static_cast<qsizetype>(std::size(kPieceSpecs)));
    for (const PieceSpec& spec : kPieceSpecs) list.append(QString::fromLatin1(spec.id));
    return list;
}

bool CustomPiecePack::isCustomStyleId(const QString& styleId)
{
    return styleId.startsWith(QLatin1String(kCustomPrefix));
}

bool CustomPiecePack::isSafePackId(const QString& packId)
{
    if (packId.isEmpty() || packId.size() > kMaxPackIdLength) return false;
    if (packId == QLatin1String(".") || packId == QLatin1String("..") || packId.contains(QLatin1String(".."))) {
        return false;
    }
    for (const QChar ch : packId) {
        if (ch == QChar(u'\0') || ch.unicode() < 0x20) return false;
        switch (ch.unicode()) {
        case '/': case '\\': case ':': case '<': case '>': case '"': case '|': case '?': case '*':
            return false;
        default:
            break;
        }
    }
    return true;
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
    const QString dataDir = AppPaths::dataDirectory();
    return dataDir.isEmpty() ? QString() : QDir(dataDir).filePath(QStringLiteral("pieces"));
}

static CustomPiecePack::ValidationResult validateDirectoryImpl(const QString& directoryPath, bool verifyRendering,
                                                               bool decodeRasterPixels, bool includeSourceImages)
{
    CustomPiecePack::ValidationResult result;
    if (directoryPath.isEmpty() || directoryPath.contains(QChar(u'\0'))) {
        result.errors.append({QStringLiteral("invalid_directory"), {}, {}, QStringLiteral("Directory path is empty.")});
        return result;
    }
    const QFileInfo dirInfo(directoryPath);
    if (dirInfo.isSymLink()) {
        result.errors.append({QStringLiteral("symlink_rejected"), {}, dirInfo.fileName(),
                              QStringLiteral("Symbolic link directories are not allowed.")});
        return result;
    }
    if (!isRegularDirectoryNoSymlink(directoryPath)) {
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
        parseManifest(it.value(), result);
    }
    if (result.metadata.name.trimmed().isEmpty()) result.metadata.name = dirInfo.fileName();

    resolvePieceAssets(filesByName, result);
    validateReferencedImages(verifyRendering, decodeRasterPixels, result);
    if (includeSourceImages) {
        resolveSourceImages(filesByName, result);
    }
    result.valid = result.errors.isEmpty() && result.assets.size() == 30;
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

    const QString rootPath = PieceStyleCatalog::customPiecesDirectory();
    if (rootPath.isEmpty()) {
        if (uiErrorsOut) *uiErrorsOut = {tr("カスタム駒フォルダの保存先を決定できませんでした。")};
        return {};
    }
    if (!QFileInfo::exists(rootPath) && !QDir().mkpath(rootPath)) {
        if (uiErrorsOut) *uiErrorsOut = {tr("カスタム駒フォルダを作成できませんでした: %1").arg(rootPath)};
        return {};
    }
    if (!isRegularDirectoryNoSymlink(rootPath)) {
        if (uiErrorsOut) *uiErrorsOut = {tr("カスタム駒フォルダが安全ではありません: %1").arg(rootPath)};
        return {};
    }

    const QDir rootDir(QFileInfo(rootPath).canonicalFilePath());
    const QString baseId = sanitizePackIdFromFolderName(QFileInfo(validation.canonicalDirectory).fileName());
    QString packId = baseId;
    for (int suffix = 2; rootDir.exists(packId); ++suffix) {
        packId = QStringLiteral("%1-%2").arg(baseId).arg(suffix);
        if (suffix > 1000) {
            if (uiErrorsOut) *uiErrorsOut = {tr("保存先のフォルダ名を確保できませんでした。")};
            return {};
        }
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

    PieceStyleCatalog::reload();
    if (displayNameOut) *displayNameOut = validation.metadata.name;
    return makeCustomStyleId(packId);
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
    if (merged.name.size() > kMaxMetadataFieldLength || merged.author.size() > kMaxMetadataFieldLength
        || merged.license.size() > kMaxMetadataFieldLength || merged.description.size() > kMaxDescriptionLength) {
        if (errorOut) *errorOut = tr("入力文字数が上限を超えています。");
        return false;
    }

    const ValidationResult current = validateDirectory(packDir, false);
    if (current.metadata.hasGeneratorRecipe && !merged.hasGeneratorRecipe) {
        merged.hasGeneratorRecipe = true;
        merged.generator = current.metadata.generator;
    }

    if (!writeTextAtomically(QDir(packDir).filePath(QStringLiteral("manifest.json")),
                             serializeManifest(merged), errorOut)) {
        return false;
    }
    PieceStyleCatalog::reload();
    return true;
}

bool CustomPiecePack::exportToDirectory(const QString& styleId, const QString& destDirPath, QString* errorOut)
{
    const QString packDir = resolveCustomPackDirectory(styleId, errorOut);
    if (packDir.isEmpty()) return false;
    if (destDirPath.isEmpty() || destDirPath.contains(QChar(u'\0'))) {
        if (errorOut) *errorOut = tr("書き出し先のフォルダを指定してください。");
        return false;
    }
    if (QFileInfo(destDirPath).isSymLink()) {
        if (errorOut) *errorOut = tr("シンボリックリンクには書き出せません。");
        return false;
    }
    if (!QFileInfo::exists(destDirPath) && !QDir().mkpath(destDirPath)) {
        if (errorOut) *errorOut = tr("書き出し先フォルダを作成できませんでした。");
        return false;
    }
    if (!isRegularDirectoryNoSymlink(destDirPath)) {
        if (errorOut) *errorOut = tr("書き出し先が通常のフォルダではありません。");
        return false;
    }
    if (QFileInfo(destDirPath).canonicalFilePath() == packDir) {
        if (errorOut) *errorOut = tr("書き出し先に元のフォルダと同じ場所は指定できません。");
        return false;
    }

    const ValidationResult validation = validateDirectory(packDir, false);
    if (!validation.valid) {
        if (errorOut) *errorOut = tr("書き出し元のカスタム駒パックが有効ではありません。");
        return false;
    }
    return copyValidatedPackFiles(validation, QDir(QFileInfo(destDirPath).canonicalFilePath()), SourceImages::Omit,
                                  errorOut);
}

bool CustomPiecePack::removePack(const QString& styleId, QString* errorOut)
{
    const QString packDirPath = resolveCustomPackDirectory(styleId, errorOut);
    if (packDirPath.isEmpty()) return false;

    QDir dir(packDirPath);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : entries) {
        if (entry.isDir() && !entry.isSymLink()) {
            if (errorOut) *errorOut = tr("予期しないサブフォルダが含まれているため削除を中止しました。");
            return false;
        }
    }
    for (const QFileInfo& entry : entries) {
        if (!QFile::remove(dir.filePath(entry.fileName()))) {
            if (errorOut) *errorOut = tr("ファイルの削除に失敗しました: %1").arg(entry.fileName());
            return false;
        }
    }
    if (!QDir().rmdir(packDirPath)) {
        if (errorOut) *errorOut = tr("フォルダの削除に失敗しました。");
        return false;
    }

    const bool wasSelected = (AppearanceSettings::pieceStyle() == styleId);
    if (wasSelected) {
        BoardAppearance::instance().setPieceStyle(PieceStyleCatalog::standardId());
    }
    PieceStyleCatalog::reload();
    return true;
}
