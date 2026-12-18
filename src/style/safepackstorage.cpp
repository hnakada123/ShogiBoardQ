/// @file safepackstorage.cpp
/// @brief カスタム駒パック向けの安全 I/O・境界検証・manifest.json 読み書きの実装

#include "safepackstorage.h"

#include "boundedfile.h"
#include "privatefileio.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QUuid>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace SafePackStorage {

namespace {

QString allocateBackupDirPath(const QDir& rootDir, const QString& packId)
{
    for (int attempt = 0; attempt < 8; ++attempt) {
        const QString token = QUuid::createUuid().toString(QUuid::Id128);
        const QString candidate = rootDir.filePath(QStringLiteral(".backup_%1_%2").arg(packId, token));
        const QFileInfo info(candidate);
        if (!info.exists() && !info.isSymLink()) return candidate;
    }
    return {};
}

} // namespace

QString withTrailingSlash(const QString& dirPath)
{
    if (dirPath.isEmpty()) return {};
    return dirPath.endsWith(QLatin1Char('/')) ? dirPath : dirPath + QLatin1Char('/');
}

QString stripTrailingSlashes(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return {};
    QString normalized = path;
    normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QString out = QDir::cleanPath(normalized);
    while (out.size() > 1 && out.endsWith(QLatin1Char('/'))) {
#ifdef Q_OS_WIN
        if (out.size() == 3 && out.at(1) == QLatin1Char(':')) break;
#endif
        out.chop(1);
    }
    return out;
}

bool isSafeRelativeName(const QString& name)
{
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")) return false;
    for (const QChar ch : name) {
        if (ch == QChar(u'\0') || ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch.unicode() < 0x20) {
            return false;
        }
    }
    return !name.contains(QLatin1String(".."));
}

namespace {
bool isWindowsReservedDeviceName(const QString& name)
{
    const qsizetype dot = name.indexOf(QLatin1Char('.'));
    const QString stem = (dot >= 0 ? name.left(dot) : name).toUpper();
    if (stem == QLatin1String("CON") || stem == QLatin1String("PRN")
        || stem == QLatin1String("AUX") || stem == QLatin1String("NUL")) {
        return true;
    }
    if (stem.size() == 4
        && (stem.startsWith(QLatin1String("COM")) || stem.startsWith(QLatin1String("LPT")))
        && stem.at(3) >= QLatin1Char('0') && stem.at(3) <= QLatin1Char('9')) {
        return true;
    }
    return false;
}
} // namespace

bool isSafePackId(const QString& packId)
{
    if (packId.isEmpty() || packId.size() > kMaxPackIdLength) return false;
    // 隠しフォルダ（.backup_* 等）・末尾ドット/空白・Windows 予約デバイス名を拒否する（M3）
    if (packId.startsWith(QLatin1Char('.')) || packId.endsWith(QLatin1Char('.'))
        || packId.endsWith(QLatin1Char(' ')) || packId.contains(QLatin1String(".."))) {
        return false;
    }
    if (isWindowsReservedDeviceName(packId)) return false;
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

bool isRegularDirNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(path)) return false;
    const QString cleaned = stripTrailingSlashes(path);
    if (cleaned.isEmpty()) return false;
    return PrivateFileIO::isSafeExistingDirectory(cleaned);
}

bool isRegularFileNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(path)) return false;
    const QString cleaned = stripTrailingSlashes(path);
    if (cleaned.isEmpty()) return false;
    const QFileInfo info(cleaned);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
    if (!PrivateFileIO::isNonSymlinkRegularOrAbsent(cleaned)) return false;
    return true;
}

bool isRegularDirWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut)
{
    canonicalOut.clear();
    if (candidatePath.isEmpty() || canonicalBase.isEmpty() || candidatePath.contains(QChar(u'\0'))) return false;
    if (!isRegularDirNoSymlink(candidatePath)) return false;
    const QString canonical = QFileInfo(stripTrailingSlashes(candidatePath)).canonicalFilePath();
    if (canonical.isEmpty() || !canonical.startsWith(withTrailingSlash(canonicalBase))) return false;
    canonicalOut = canonical;
    return true;
}

bool isRegularFileWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut,
                         qint64* sizeOut, qint64 maxBytes)
{
    canonicalOut.clear();
    if (sizeOut) *sizeOut = 0;
    if (candidatePath.isEmpty() || canonicalBase.isEmpty() || candidatePath.contains(QChar(u'\0'))) return false;

    const QString basePrefix = withTrailingSlash(canonicalBase);
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(candidatePath).constData(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    const qint64 fileSize = static_cast<qint64>(st.st_size);
    if (maxBytes >= 0 && (fileSize <= 0 || fileSize > maxBytes)) return false;
    if (candidatePath.startsWith(basePrefix)) {
        const QStringView tail = QStringView(candidatePath).sliced(basePrefix.size());
        if (!tail.isEmpty() && !tail.contains(QLatin1Char('/')) && tail != u"." && tail != u"..") {
            canonicalOut = candidatePath;
            if (sizeOut) *sizeOut = fileSize;
            return true;
        }
    }
    const QString canonical = QFileInfo(candidatePath).canonicalFilePath();
    if (canonical.isEmpty() || !canonical.startsWith(basePrefix)) return false;
    canonicalOut = canonical;
    if (sizeOut) *sizeOut = fileSize;
    return true;
#else
    const QFileInfo info(candidatePath);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
    const qint64 fileSize = info.size();
    if (maxBytes >= 0 && (fileSize <= 0 || fileSize > maxBytes)) return false;
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || !canonical.startsWith(basePrefix)) return false;
    canonicalOut = canonical;
    if (sizeOut) *sizeOut = fileSize;
    return true;
#endif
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
    if (!isRegularDirNoSymlink(cleaned)) {
        if (errorOut) *errorOut = QCoreApplication::translate("CustomPiecePack", "書き出し先が通常のフォルダではありません。");
        return false;
    }
    canonicalOut = QFileInfo(cleaned).canonicalFilePath();
    if (canonicalOut.isEmpty()) {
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
    if (!isRegularDirNoSymlink(cleaned)) {
        if (errorOut) {
            *errorOut = QCoreApplication::translate("CustomPiecePack",
                                                    "カスタム駒フォルダが安全ではありません: %1").arg(rootPath);
        }
        return false;
    }
    canonicalOut = QFileInfo(cleaned).canonicalFilePath();
    if (canonicalOut.isEmpty()) {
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
    const QString canonicalRoot = QFileInfo(stripTrailingSlashes(customRoot)).canonicalFilePath();
    const QString candidate = QDir(canonicalRoot).filePath(packId);
    if (!isRegularDirNoSymlink(candidate)) {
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

    const auto failAndCleanup = [&](const QString& message) {
        (void)QDir(canonicalStaging).removeRecursively();
        if (errorOut) *errorOut = message;
        return false;
    };

    if (!isSafePackId(targetPackId) || targetPackId.startsWith(QLatin1Char('.'))) {
        return failAndCleanup(QStringLiteral("Invalid custom piece style ID."));
    }

    const QDir rootDir(resolvedRoot);
    const QString targetDir = rootDir.filePath(targetPackId);
    const QString saveFailedMsg =
        QCoreApplication::translate("PieceSetGenerator", "保存先フォルダを作成できませんでした。");

    if (!overwrite) {
        const QFileInfo targetInfo(targetDir);
        if (targetInfo.exists() || targetInfo.isSymLink() || !QDir().rename(canonicalStaging, targetDir)) {
            return failAndCleanup(saveFailedMsg);
        }
        return true;
    }

    QString canonicalTarget;
    if (!isRegularDirWithin(targetDir, resolvedRoot, canonicalTarget) || canonicalTarget == canonicalStaging) {
        return failAndCleanup(QStringLiteral("Custom piece pack directory does not exist."));
    }

    const QString backupDir = allocateBackupDirPath(rootDir, targetPackId);
    if (backupDir.isEmpty() || !QDir().rename(canonicalTarget, backupDir)) {
        return failAndCleanup(saveFailedMsg);
    }

    if (!QDir().rename(canonicalStaging, canonicalTarget)) {
        (void)QDir().rename(backupDir, canonicalTarget);
        return failAndCleanup(saveFailedMsg);
    }

    (void)QDir(backupDir).removeRecursively();
    return true;
}

QString sanitizePackId(const QString& rawName, const QString& fallback)
{
    QString out;
    out.reserve(qMin(rawName.size(), kMaxPackIdLength));
    for (const QChar ch : rawName.trimmed()) {
        const ushort u = ch.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')
            || ch == QLatin1Char('-') || ch == QLatin1Char('_')) {
            out.append(ch.toLower());
        } else if (ch.isSpace()) {
            if (!out.isEmpty() && !out.endsWith(QLatin1Char('_'))) out.append(QLatin1Char('_'));
        }
        if (out.size() >= kMaxPackIdLength - 6) break;
    }
    while (out.startsWith(QLatin1Char('_')) || out.startsWith(QLatin1Char('-')) || out.startsWith(QLatin1Char('.'))) {
        out.remove(0, 1);
    }
    while (out.endsWith(QLatin1Char('_')) || out.endsWith(QLatin1Char('-')) || out.endsWith(QLatin1Char('.'))) {
        out.chop(1);
    }
    if (!isSafePackId(out)) out = fallback;
    return out;
}

QString allocateUniquePackId(const QDir& rootDir, const QString& baseId, QString* errorOut)
{
    const QString safeBase = isSafePackId(baseId) ? baseId : QStringLiteral("custom_pack");
    QString packId = safeBase;
    for (int suffix = 2; rootDir.exists(packId); ++suffix) {
        packId = QStringLiteral("%1-%2").arg(safeBase).arg(suffix);
        if (suffix > 1000) {
            if (errorOut) {
                *errorOut = QCoreApplication::translate("CustomPiecePack", "保存先のフォルダ名を確保できませんでした。");
            }
            return {};
        }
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
