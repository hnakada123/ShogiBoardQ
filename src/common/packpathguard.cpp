/// @file packpathguard.cpp
/// @brief 外部アセットパック共通の安全パス検証・ID 正規化・原子的配置の実装

#include "packpathguard.h"

#include "privatefileio.h"

#include <QFile>
#include <QFileInfo>
#include <QUuid>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace PackPathGuard {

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

bool isSafePackId(const QString& packId)
{
    if (packId.isEmpty() || packId.size() > kMaxPackIdLength) return false;
    // 隠しフォルダ（.backup_* 等）・末尾ドット/空白・Windows 予約デバイス名を拒否する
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
    return PrivateFileIO::isNonSymlinkRegularOrAbsent(cleaned);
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

bool prepareDirectory(const QString& dirPath, QString& canonicalOut)
{
    canonicalOut.clear();
    if (dirPath.isEmpty() || dirPath.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(dirPath)) return false;
    const QString cleaned = stripTrailingSlashes(dirPath);
    if (cleaned.isEmpty() || QFileInfo(cleaned).isSymLink()) return false;
    if (!PrivateFileIO::ensureSafeDirectory(cleaned)) return false;
    if (!isRegularDirNoSymlink(cleaned)) return false;
    canonicalOut = QFileInfo(cleaned).canonicalFilePath();
    return !canonicalOut.isEmpty();
}

QString resolvePackDirectory(const QString& rootPath, const QString& packId)
{
    if (!isSafePackId(packId) || rootPath.isEmpty() || !isRegularDirNoSymlink(rootPath)) return {};
    const QString canonicalRoot = QFileInfo(stripTrailingSlashes(rootPath)).canonicalFilePath();
    if (canonicalRoot.isEmpty()) return {};
    QString canonicalDir;
    if (!isRegularDirWithin(QDir(canonicalRoot).filePath(packId), canonicalRoot, canonicalDir)) return {};
    return canonicalDir;
}

bool commitStagedDirectory(const QString& canonicalRoot, const QString& stagingDirPath,
                           const QString& targetPackId, bool overwrite)
{
    if (canonicalRoot.isEmpty() || !isRegularDirNoSymlink(canonicalRoot)) return false;
    const QString resolvedRoot = QFileInfo(stripTrailingSlashes(canonicalRoot)).canonicalFilePath();
    QString canonicalStaging;
    if (resolvedRoot.isEmpty() || !isRegularDirWithin(stagingDirPath, resolvedRoot, canonicalStaging)) return false;

    const auto failAndCleanup = [&]() {
        (void)QDir(canonicalStaging).removeRecursively();
        return false;
    };

    if (!isSafePackId(targetPackId) || targetPackId.startsWith(QLatin1Char('.'))) return failAndCleanup();

    const QDir rootDir(resolvedRoot);
    const QString targetDir = rootDir.filePath(targetPackId);
    if (!overwrite) {
        const QFileInfo targetInfo(targetDir);
        if (targetInfo.exists() || targetInfo.isSymLink() || !QDir().rename(canonicalStaging, targetDir)) {
            return failAndCleanup();
        }
        return true;
    }

    QString canonicalTarget;
    if (!isRegularDirWithin(targetDir, resolvedRoot, canonicalTarget) || canonicalTarget == canonicalStaging) {
        return failAndCleanup();
    }

    const QString backupDir = allocateBackupDirPath(rootDir, targetPackId);
    if (backupDir.isEmpty() || !QDir().rename(canonicalTarget, backupDir)) return failAndCleanup();

    if (!QDir().rename(canonicalStaging, canonicalTarget)) {
        (void)QDir().rename(backupDir, canonicalTarget);
        return failAndCleanup();
    }

    (void)QDir(backupDir).removeRecursively();
    return true;
}

QString sanitizePackId(const QString& rawName, const QString& fallback)
{
    QString out;
    out.reserve(qMin(rawName.size(), kMaxPackIdLength));
    const QString name = rawName.trimmed();
    for (const QChar ch : name) {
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

QString allocateUniquePackId(const QDir& rootDir, const QString& baseId)
{
    const QString safeBase = isSafePackId(baseId) ? baseId : QStringLiteral("custom_pack");
    QString packId = safeBase;
    for (int suffix = 2; rootDir.exists(packId); ++suffix) {
        packId = QStringLiteral("%1-%2").arg(safeBase).arg(suffix);
        if (suffix > 1000) return {};
    }
    return packId;
}

} // namespace PackPathGuard
