/// @file safepackstorage.cpp
/// @brief カスタム駒パック向けの安全 I/O・境界検証・manifest.json 読み書きの実装

#include "safepackstorage.h"

#include "boundedfile.h"
#include "packpathguard.h"
#include "privatefileio.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

namespace SafePackStorage {

QString withTrailingSlash(const QString& dirPath)
{
    return PackPathGuard::withTrailingSlash(dirPath);
}

QString stripTrailingSlashes(const QString& path)
{
    return PackPathGuard::stripTrailingSlashes(path);
}

bool isSafeRelativeName(const QString& name)
{
    return PackPathGuard::isSafeRelativeName(name);
}

bool isSafePackId(const QString& packId)
{
    return PackPathGuard::isSafePackId(packId);
}

bool isRegularDirNoSymlink(const QString& path)
{
    return PackPathGuard::isRegularDirNoSymlink(path);
}

bool isRegularFileNoSymlink(const QString& path)
{
    return PackPathGuard::isRegularFileNoSymlink(path);
}

bool isRegularDirWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut)
{
    return PackPathGuard::isRegularDirWithin(candidatePath, canonicalBase, canonicalOut);
}

bool isRegularFileWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut,
                         qint64* sizeOut, qint64 maxBytes)
{
    return PackPathGuard::isRegularFileWithin(candidatePath, canonicalBase, canonicalOut, sizeOut, maxBytes);
}

bool prepareWritableDirectory(const QString& dirPath, QString& canonicalOut, QString* errorOut)
{
    canonicalOut.clear();
    if (dirPath.isEmpty() || dirPath.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(dirPath)) {
        if (errorOut) *errorOut = QCoreApplication::translate("CustomPiecePack", "書き出し先のフォルダを指定してください。");
        return false;
    }
    const QString cleaned = stripTrailingSlashes(dirPath);
    if (cleaned.isEmpty() || QFileInfo(cleaned).isSymLink()) {
        if (errorOut) *errorOut = QCoreApplication::translate("CustomPiecePack", "シンボリックリンクには書き出せません。");
        return false;
    }
    if (!PrivateFileIO::ensureSafeDirectory(cleaned)) {
        if (errorOut) *errorOut = QCoreApplication::translate("CustomPiecePack", "書き出し先フォルダを作成できませんでした。");
        return false;
    }
    if (!PackPathGuard::prepareDirectory(cleaned, canonicalOut)) {
        if (errorOut) *errorOut = QCoreApplication::translate("CustomPiecePack", "書き出し先が通常のフォルダではありません。");
        return false;
    }
    return true;
}

bool prepareCustomRoot(const QString& rootPath, QString& canonicalOut, QString* errorOut)
{
    canonicalOut.clear();
    if (rootPath.isEmpty() || rootPath.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(rootPath)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack",
                                                    "カスタム駒フォルダの保存先を決定できませんでした。");
        }
        return false;
    }
    const QString cleaned = stripTrailingSlashes(rootPath);
    if (cleaned.isEmpty() || QFileInfo(cleaned).isSymLink()) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack",
                                                    "カスタム駒フォルダが安全ではありません: %1").arg(rootPath);
        }
        return false;
    }
    if (!PrivateFileIO::ensureSafeDirectory(cleaned)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack",
                                                    "カスタム駒フォルダを作成できませんでした: %1").arg(rootPath);
        }
        return false;
    }
    if (!PackPathGuard::prepareDirectory(cleaned, canonicalOut)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack",
                                                    "カスタム駒フォルダが安全ではありません: %1").arg(rootPath);
        }
        return false;
    }
    return true;
}

QString resolvePackDirectory(const QString& customRoot, const QString& packId, QString* errorOut)
{
    if (!isSafePackId(packId)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid custom piece style ID.");
        return {};
    }
    if (customRoot.isEmpty() || !isRegularDirNoSymlink(customRoot)) {
        if (errorOut) *errorOut = QStringLiteral("Custom pieces directory is unavailable.");
        return {};
    }
    const QString resolved = PackPathGuard::resolvePackDirectory(customRoot, packId);
    if (resolved.isEmpty()) {
        const QString canonicalRoot = QFileInfo(stripTrailingSlashes(customRoot)).canonicalFilePath();
        const QString candidate = QDir(canonicalRoot).filePath(packId);
        if (errorOut) {
            *errorOut = isRegularDirNoSymlink(candidate)
                ? QStringLiteral("Custom piece pack directory escaped base directory.")
                : QStringLiteral("Custom piece pack directory does not exist.");
        }
    }
    return resolved;
}

bool removeFlatDirectory(const QString& packDirPath, QString* errorOut)
{
    QDir dir(packDirPath);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : entries) {
        if (entry.isDir() && !entry.isSymLink()) {
            if (errorOut) {
                *errorOut = QCoreApplication::translate(
                    "CustomPiecePack", "予期しないサブフォルダが含まれているため削除を中止しました。");
            }
            return false;
        }
    }
    for (const QFileInfo& entry : entries) {
        if (!QFile::remove(dir.filePath(entry.fileName()))) {
            if (errorOut) {
                *errorOut = QCoreApplication::translate(
                    "CustomPiecePack", "ファイルの削除に失敗しました: %1").arg(entry.fileName());
            }
            return false;
        }
    }
    if (!QDir().rmdir(packDirPath)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack", "フォルダの削除に失敗しました。");
        }
        return false;
    }
    return true;
}

bool writeBytesAtomically(const QString& targetPath, const QByteArray& bytes, QString* errorOut)
{
    return PrivateFileIO::writeRegularAtomicFile(targetPath, bytes, errorOut);
}

bool commitStagedPack(const QString& canonicalRoot, const QString& stagingDirPath,
                      const QString& targetPackId, bool overwrite, QString* errorOut)
{
    if (canonicalRoot.isEmpty() || !isRegularDirNoSymlink(canonicalRoot)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack",
                                                    "カスタム駒フォルダが安全ではありません: %1").arg(canonicalRoot);
        }
        return false;
    }
    const QString resolvedRoot = QFileInfo(stripTrailingSlashes(canonicalRoot)).canonicalFilePath();
    QString canonicalStaging;
    if (resolvedRoot.isEmpty() || !isRegularDirWithin(stagingDirPath, resolvedRoot, canonicalStaging)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("PieceSetGenerator", "一時作業フォルダを作成できませんでした。");
        }
        return false;
    }
    if (!isSafePackId(targetPackId) || targetPackId.startsWith(QLatin1Char('.'))) {
        (void)QDir(canonicalStaging).removeRecursively();
        if (errorOut) *errorOut = QStringLiteral("Invalid custom piece style ID.");
        return false;
    }
    if (!PackPathGuard::commitStagedDirectory(resolvedRoot, canonicalStaging, targetPackId, overwrite)) {
        if (errorOut) {
            const QString targetDir = QDir(resolvedRoot).filePath(targetPackId);
            *errorOut = (overwrite && !isRegularDirNoSymlink(targetDir))
                ? QStringLiteral("Custom piece pack directory does not exist.")
                : QCoreApplication::translate("PieceSetGenerator", "保存先フォルダを作成できませんでした。");
        }
        return false;
    }
    return true;
}

QString sanitizePackId(const QString& rawName, const QString& fallback)
{
    return PackPathGuard::sanitizePackId(rawName, fallback);
}

QString allocateUniquePackId(const QDir& rootDir, const QString& baseId, QString* errorOut)
{
    const QString packId = PackPathGuard::allocateUniquePackId(rootDir, baseId);
    if (packId.isEmpty() && errorOut) {
        *errorOut = QCoreApplication::translate("CustomPiecePack", "保存先のフォルダ名を確保できませんでした。");
    }
    return packId;
}

bool validateMetadata(const Manifest& manifest, QString* errorOut)
{
    if (manifest.name.trimmed().size() > kMaxMetadataFieldLength
        || manifest.author.trimmed().size() > kMaxMetadataFieldLength
        || manifest.license.trimmed().size() > kMaxMetadataFieldLength
        || manifest.description.trimmed().size() > kMaxDescriptionLength) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack", "入力文字数が上限を超えています。");
        }
        return false;
    }
    return true;
}

bool parseManifestFile(const QString& manifestPath, Manifest& out, QList<ManifestIssue>& errorsOut)
{
    QByteArray bytes;
    const BoundedFile::Result readResult = BoundedFile::read(manifestPath, kMaxManifestBytes, bytes);
    if (readResult != BoundedFile::Result::Ok) {
        errorsOut.append({QStringLiteral("invalid_manifest"),
                          BoundedFile::describe(readResult, manifestPath, kMaxManifestBytes)});
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        errorsOut.append({QStringLiteral("invalid_manifest"),
                          QStringLiteral("Invalid JSON in manifest.json: %1").arg(parseError.errorString())});
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("schemaVersion"))) {
        const QJsonValue ver = obj.value(QStringLiteral("schemaVersion"));
        if (!ver.isDouble() || ver.toInt(-1) != kSchemaVersion
            || static_cast<double>(ver.toInt(-1)) != ver.toDouble()) {
            errorsOut.append({QStringLiteral("unsupported_schema"),
                              QStringLiteral("manifest.json schemaVersion must be %1").arg(kSchemaVersion)});
            return false;
        }
    }

    const qsizetype errorsBefore = errorsOut.size();
    const auto readStringField = [&](const QString& key, int maxLen, QString& target) {
        if (!obj.contains(key) || obj.value(key).isNull()) return;
        const QJsonValue val = obj.value(key);
        if (!val.isString()) {
            errorsOut.append({QStringLiteral("invalid_manifest"),
                              QStringLiteral("manifest.json field \"%1\" must be a string").arg(key)});
            return;
        }
        const QString text = val.toString().trimmed();
        if (text.size() > maxLen) {
            errorsOut.append({QStringLiteral("invalid_manifest"),
                              QStringLiteral("manifest.json field \"%1\" exceeds %2 characters").arg(key).arg(maxLen)});
            return;
        }
        target = text;
    };

    readStringField(QStringLiteral("name"), kMaxMetadataFieldLength, out.name);
    readStringField(QStringLiteral("author"), kMaxMetadataFieldLength, out.author);
    readStringField(QStringLiteral("license"), kMaxMetadataFieldLength, out.license);
    readStringField(QStringLiteral("description"), kMaxDescriptionLength, out.description);

    if (obj.contains(QStringLiteral("generator")) && !obj.value(QStringLiteral("generator")).isNull()) {
        if (obj.value(QStringLiteral("generator")).isObject()) {
            out.hasGeneratorRecipe = true;
            out.generator = obj.value(QStringLiteral("generator")).toObject();
        } else {
            errorsOut.append({QStringLiteral("invalid_manifest"),
                              QStringLiteral("manifest.json field \"generator\" must be an object")});
        }
    }
    return errorsOut.size() == errorsBefore;
}

QByteArray serializeManifest(const Manifest& metadata)
{
    QJsonObject obj;
    obj[QStringLiteral("schemaVersion")] = kSchemaVersion;
    if (!metadata.name.trimmed().isEmpty()) obj[QStringLiteral("name")] = metadata.name.trimmed();
    if (!metadata.author.trimmed().isEmpty()) obj[QStringLiteral("author")] = metadata.author.trimmed();
    if (!metadata.license.trimmed().isEmpty()) obj[QStringLiteral("license")] = metadata.license.trimmed();
    if (!metadata.description.trimmed().isEmpty()) obj[QStringLiteral("description")] = metadata.description.trimmed();
    if (metadata.hasGeneratorRecipe) obj[QStringLiteral("generator")] = metadata.generator;
    return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

bool hasVisiblePixels(const QImage& image)
{
    if (image.isNull()) return false;
    const bool directArgb = (image.format() == QImage::Format_ARGB32
                             || image.format() == QImage::Format_ARGB32_Premultiplied);
    const QImage argb = directArgb ? image : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < argb.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(line[x]) > 0) return true;
        }
    }
    return false;
}

} // namespace SafePackStorage
