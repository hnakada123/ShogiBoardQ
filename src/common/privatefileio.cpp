/// @file privatefileio.cpp
/// @brief 所有者限定ディレクトリ・原子的プライベートファイル I/O の共通実装

#include "privatefileio.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#ifndef Q_OS_WIN
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <qt_windows.h>
#include <aclapi.h>
#include <array>
#include <string>
#include <vector>
#endif

namespace {

/// パス末尾の '/' や '/.' を除去した正規化パスを返す（POSIX で lstat/O_NOFOLLOW が Symlink を辿るのを防ぐ）
QString stripTrailingDirDecorations(const QString& rawPath)
{
    if (rawPath.isEmpty() || rawPath.contains(QChar(u'\0'))) return {};
    QString normalized = rawPath;
#ifdef Q_OS_WIN
    normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
#endif
    QString cleaned = QDir::cleanPath(normalized);
    while (cleaned.size() > 1 && cleaned.endsWith(QLatin1Char('/'))) {
#ifdef Q_OS_WIN
        // Windows のドライブ ルート ("C:/") は末尾 '/' を残す
        if (cleaned.size() == 3 && cleaned.at(1) == QLatin1Char(':')) break;
#endif
        cleaned.chop(1);
    }
    return cleaned;
}

#ifndef Q_OS_WIN
bool mkdirPrivateRecursive(const QString& dirPath)
{
    const QString cleaned = QDir::cleanPath(dirPath);
    if (cleaned.isEmpty()) return false;
    const QByteArray native = QFile::encodeName(cleaned);
    struct stat info {};
    if (::lstat(native.constData(), &info) == 0) {
        return S_ISDIR(info.st_mode);
    }
    const QString parent = QFileInfo(cleaned).path();
    if (parent != cleaned && !parent.isEmpty()) {
        if (!mkdirPrivateRecursive(parent)) return false;
    }
    if (::mkdir(native.constData(), 0700) == 0) return true;
    if (errno == EEXIST) {
        return ::lstat(native.constData(), &info) == 0 && S_ISDIR(info.st_mode);
    }
    return false;
}
#else
bool isReparsePointWindows(const std::wstring& wpath)
{
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

/// Windows NTFS で対象パスに保護付き DACL（現在のユーザー・SYSTEM・Administrators のみ）を設定する（L-1）
bool setOwnerOnlyAclWindows(const QString& path, bool isDirectory)
{
    std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    if (wpath.empty()) return false;
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return false;
    }

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    DWORD tokenLen = 0;
    (void)GetTokenInformation(token, TokenUser, nullptr, 0, &tokenLen);
    if (tokenLen == 0) {
        CloseHandle(token);
        return false;
    }
    std::vector<BYTE> tokenBuf(tokenLen);
    if (!GetTokenInformation(token, TokenUser, tokenBuf.data(), tokenLen, &tokenLen)) {
        CloseHandle(token);
        return false;
    }
    PSID userSid = reinterpret_cast<PTOKEN_USER>(tokenBuf.data())->User.Sid;

    struct alignas(DWORD) SidBuf : std::array<BYTE, SECURITY_MAX_SID_SIZE> {};
    SidBuf systemSid{};
    DWORD systemSidLen = static_cast<DWORD>(systemSid.size());
    const bool haveSystem =
        CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid.data(), &systemSidLen) != 0;
    SidBuf adminsSid{};
    DWORD adminsSidLen = static_cast<DWORD>(adminsSid.size());
    const bool haveAdmins =
        CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, adminsSid.data(), &adminsSidLen) != 0;

    std::array<EXPLICIT_ACCESSW, 3> entries{};
    DWORD count = 0;
    const DWORD inheritance = isDirectory ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) : NO_INHERITANCE;
    auto addGrant = [&](PSID sid, TRUSTEE_TYPE type) {
        EXPLICIT_ACCESSW& ea = entries[count++];
        ea.grfAccessPermissions = GENERIC_ALL;
        ea.grfAccessMode = GRANT_ACCESS;
        ea.grfInheritance = inheritance;
        ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        ea.Trustee.TrusteeType = type;
        ea.Trustee.ptstrName = static_cast<LPWSTR>(sid);
    };
    addGrant(userSid, TRUSTEE_IS_USER);
    if (haveSystem) addGrant(systemSid.data(), TRUSTEE_IS_WELL_KNOWN_GROUP);
    if (haveAdmins) addGrant(adminsSid.data(), TRUSTEE_IS_WELL_KNOWN_GROUP);

    PACL dacl = nullptr;
    const DWORD aclRc = SetEntriesInAclW(count, entries.data(), nullptr, &dacl);
    DWORD setRc = ERROR_GEN_FAILURE;
    if (aclRc == ERROR_SUCCESS && dacl != nullptr) {
        setRc = SetNamedSecurityInfoW(wpath.data(), SE_FILE_OBJECT,
                                      DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      nullptr, nullptr, dacl, nullptr);
    }
    if (dacl != nullptr) LocalFree(dacl);
    CloseHandle(token);
    return aclRc == ERROR_SUCCESS && setRc == ERROR_SUCCESS;
}
#endif

} // namespace

namespace PrivateFileIO {

bool isUncLikePath(const QString& rawPath)
{
    return rawPath.startsWith(QStringLiteral("\\\\"))
        || rawPath.startsWith(QStringLiteral("//"))
        || rawPath.startsWith(QStringLiteral("\\?\\"))
        || rawPath.startsWith(QStringLiteral("/?/"));
}

bool isSafeExistingDirectory(const QString& dirPath)
{
    if (dirPath.isEmpty() || dirPath.contains(QChar(u'\0'))) return false;
#ifdef Q_OS_WIN
    if (isUncLikePath(dirPath)) return false;
#endif
    const QString cleaned = stripTrailingDirDecorations(dirPath);
    if (cleaned.isEmpty()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(cleaned).constData(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
#else
    const std::wstring wpath = QDir::toNativeSeparators(cleaned).toStdWString();
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return false;
    return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 && !QFileInfo(cleaned).isSymLink();
#endif
}

bool ensureSafeDirectory(const QString& dirPath)
{
    if (dirPath.isEmpty() || dirPath.contains(QChar(u'\0'))) return false;
#ifdef Q_OS_WIN
    if (isUncLikePath(dirPath)) return false;
#endif
    const QString cleaned = stripTrailingDirDecorations(dirPath);
    if (cleaned.isEmpty()) return false;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(cleaned);
    struct stat st {};
    if (::lstat(native.constData(), &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    if (errno != ENOENT) return false;
    // 既存の親コンポーネントにシンボリックリンクが含まれていないか確認する
    QString ancestor = QFileInfo(cleaned).path();
    while (!ancestor.isEmpty()) {
        struct stat ancSt {};
        if (::lstat(QFile::encodeName(ancestor).constData(), &ancSt) == 0) {
            if (!S_ISDIR(ancSt.st_mode)) return false;
            break;
        }
        const QString next = QFileInfo(ancestor).path();
        if (next == ancestor) break;
        ancestor = next;
    }
    if (!QDir().mkpath(cleaned)) return false;
    return isSafeExistingDirectory(cleaned);
#else
    const std::wstring wpath = QDir::toNativeSeparators(cleaned).toStdWString();
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        return (attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0 && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0
            && !QFileInfo(cleaned).isSymLink();
    }
    if (!QDir().mkpath(cleaned)) return false;
    return isSafeExistingDirectory(cleaned);
#endif
}

bool isNonSymlinkRegularOrAbsent(const QString& filePath)
{
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(filePath).constData(), &st) == 0) {
        return S_ISREG(st.st_mode);
    }
    return errno == ENOENT;
#else
    const std::wstring wpath = QDir::toNativeSeparators(filePath).toStdWString();
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0 || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    return !QFileInfo(filePath).isSymLink();
#endif
}

bool precreateOwnerOnlyFileIfAbsent(const QString& filePath)
{
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) return false;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(filePath);
    const int fd = ::open(native.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0) {
        const bool chmodOk = (::fchmod(fd, 0600) == 0);
        ::close(fd);
        return chmodOk;
    }
    if (errno == EEXIST) {
        return restrictFileToOwner(filePath);
    }
    return false;
#else
    const std::wstring wpath = QDir::toNativeSeparators(filePath).toStdWString();
    if (QFileInfo(filePath).isSymLink() || isReparsePointWindows(wpath)) return false;
    const HANDLE h = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return setOwnerOnlyAclWindows(filePath, false);
    }
    if (GetLastError() == ERROR_FILE_EXISTS) {
        return restrictFileToOwner(filePath);
    }
    return false;
#endif
}

bool preparePrivateDirectory(const QString& dirPath, QString* error)
{
    const QString cleaned = stripTrailingDirDecorations(dirPath);
    if (cleaned.isEmpty()) {
        if (error) *error = QStringLiteral("Invalid directory path");
        return false;
    }
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(cleaned);
    struct stat info {};
    if (::lstat(native.constData(), &info) != 0) {
        if (!mkdirPrivateRecursive(cleaned) || ::lstat(native.constData(), &info) != 0) {
            if (error) *error = QStringLiteral("Cannot create directory %1").arg(cleaned);
            return false;
        }
    }
    if (!S_ISDIR(info.st_mode) || info.st_uid != ::geteuid() || (info.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
        if (error) {
            *error = QStringLiteral("The directory %1 must be a directory owned by you that others cannot write to")
                         .arg(cleaned);
        }
        return false;
    }
    return true;
#else
    const std::wstring wpath = QDir::toNativeSeparators(cleaned).toStdWString();
    if (isReparsePointWindows(wpath)) {
        if (error) *error = QStringLiteral("Refusing symlink directory %1").arg(cleaned);
        return false;
    }
    const bool existed = QDir(cleaned).exists();
    if (!existed && !QDir().mkpath(cleaned)) {
        if (error) *error = QStringLiteral("Cannot create directory %1").arg(cleaned);
        return false;
    }
    if (isReparsePointWindows(wpath) || (!existed && !setOwnerOnlyAclWindows(cleaned, true))) {
        if (error) *error = QStringLiteral("Cannot secure directory %1").arg(cleaned);
        return false;
    }
    return true;
#endif
}

bool ensureOwnerOnlyDirectory(const QString& dirPath)
{
    const QString cleaned = stripTrailingDirDecorations(dirPath);
    if (cleaned.isEmpty()) return false;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(cleaned);
    const uid_t myUid = ::geteuid();
    struct stat pre {};
    if (::lstat(native.constData(), &pre) == 0) {
        // 先に Symlink・種別・所有者を確認し、シンボリックリンク先へ chmod しない
        if (S_ISLNK(pre.st_mode) || !S_ISDIR(pre.st_mode) || pre.st_uid != myUid) return false;
    } else if (!mkdirPrivateRecursive(cleaned)) {
        return false;
    }
    const int fd = ::open(native.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != myUid) {
        ::close(fd);
        return false;
    }
    if (::fchmod(fd, 0700) != 0 || ::fstat(fd, &st) != 0 || (st.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        ::close(fd);
        return false;
    }
    ::close(fd);
    return true;
#else
    const std::wstring wpath = QDir::toNativeSeparators(cleaned).toStdWString();
    if (QFileInfo(cleaned).isSymLink() || isReparsePointWindows(wpath)) return false;
    if (!QDir().mkpath(cleaned)) return false;
    if (QFileInfo(cleaned).isSymLink() || isReparsePointWindows(wpath)) return false;
    return setOwnerOnlyAclWindows(cleaned, true);
#endif
}

bool restrictFileToOwner(const QString& filePath)
{
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) return false;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(filePath);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st {};
    const bool ok = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid()
        && ::fchmod(fd, 0600) == 0;
    ::close(fd);
    return ok;
#else
    const QFileInfo info(filePath);
    const std::wstring wpath = QDir::toNativeSeparators(filePath).toStdWString();
    if (!info.exists() || info.isSymLink() || !info.isFile() || isReparsePointWindows(wpath)) return false;
    return setOwnerOnlyAclWindows(filePath, false);
#endif
}

std::optional<ReservedRegularFile> reserveUniqueRegularFile(const QString& initialPath, int maxSerial)
{
    if (initialPath.isEmpty() || initialPath.contains(QChar(u'\0')) || maxSerial < 1) return std::nullopt;
    const QFileInfo info(initialPath);
    const QDir dir = info.dir();
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix();

    for (int serial = 1; serial <= maxSerial; ++serial) {
        const QString candidate = serial == 1
            ? initialPath
            : dir.filePath(suffix.isEmpty()
                               ? QStringLiteral("%1_%2").arg(base).arg(serial)
                               : QStringLiteral("%1_%2.%3").arg(base).arg(serial).arg(suffix));
#ifndef Q_OS_WIN
        const QByteArray nativePath = QFile::encodeName(candidate);
        const int fd = ::open(nativePath.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) {
            ::close(fd);
            return ReservedRegularFile{candidate, true};
        }
        if (errno == EEXIST || errno == ELOOP) continue;
        return std::nullopt;
#else
        const std::wstring wpath = QDir::toNativeSeparators(candidate).toStdWString();
        if (QFileInfo(candidate).isSymLink() || isReparsePointWindows(wpath)) continue;
        const HANDLE h = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            (void)setOwnerOnlyAclWindows(candidate, false);
            return ReservedRegularFile{candidate, true};
        }
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS) continue;
        return std::nullopt;
#endif
    }
    return std::nullopt;
}

std::optional<QByteArray> readSmallRegularFile(const QString& targetPath, qsizetype maxBytes)
{
    if (maxBytes <= 0 || targetPath.isEmpty() || targetPath.contains(QChar(u'\0'))) return std::nullopt;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(targetPath);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return std::nullopt;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > maxBytes) {
        ::close(fd);
        return std::nullopt;
    }
    QByteArray content;
    content.resize(static_cast<qsizetype>(st.st_size));
    qsizetype total = 0;
    while (total < content.size()) {
        const ssize_t n = ::read(fd, content.data() + total,
                                 static_cast<size_t>(content.size() - total));
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return std::nullopt;
        }
        if (n == 0) break;
        total += static_cast<qsizetype>(n);
    }
    ::close(fd);
    content.truncate(total);
    return content;
#else
    const QFileInfo info(targetPath);
    const std::wstring wpath = QDir::toNativeSeparators(targetPath).toStdWString();
    if (info.isSymLink() || isReparsePointWindows(wpath) || !info.isFile()
        || info.size() < 0 || info.size() > maxBytes) {
        return std::nullopt;
    }
    QFile file(targetPath);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const QByteArray content = file.read(maxBytes + 1);
    if (content.size() > maxBytes) return std::nullopt;
    return content;
#endif
}

void scrubAndRemove(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return;
#ifndef Q_OS_WIN
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        struct stat st {};
        if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            const qint64 size = qMin<qint64>(static_cast<qint64>(st.st_size), 64 * 1024);
            const QByteArray zeros(static_cast<qsizetype>(size), '\0');
            qsizetype written = 0;
            while (written < zeros.size()) {
                const ssize_t n = ::write(fd, zeros.constData() + written,
                                          static_cast<size_t>(zeros.size() - written));
                if (n < 0) {
                    if (errno == EINTR) continue;
                    break;
                }
                written += static_cast<qsizetype>(n);
            }
            ::fsync(fd);
        }
        ::close(fd);
    }
    ::unlink(native.constData());
#else
    const QFileInfo info(path);
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    if (!info.isSymLink() && !isReparsePointWindows(wpath) && info.isFile()) {
        QFile file(path);
        if (file.open(QIODevice::ReadWrite)) {
            const qint64 size = qMin<qint64>(file.size(), 64 * 1024);
            file.write(QByteArray(static_cast<qsizetype>(size), '\0'));
            file.flush();
            file.close();
        }
    }
    QFile::remove(path);
#endif
}

} // namespace PrivateFileIO
