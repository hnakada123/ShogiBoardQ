/// @file privatefileio.cpp
/// @brief 所有者限定ディレクトリ・原子的プライベートファイル I/O の共通実装

#include "privatefileio.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSaveFile>

#ifndef Q_OS_WIN
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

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
#endif

} // namespace

namespace PrivateFileIO {

namespace {

/// 末尾の '/' や "/." を除去したパスを返す（POSIX で lstat/O_NOFOLLOW が Symlink を辿るのを防ぐ）
QString stripTrailingDirDecorations(const QString& rawPath)
{
    if (rawPath.isEmpty() || rawPath.contains(QChar(u'\0'))) return {};
    QString cleaned = QDir::cleanPath(rawPath);
    while (cleaned.size() > 1 && cleaned.endsWith(QLatin1Char('/'))) {
        cleaned.chop(1);
    }
    return cleaned;
}

} // namespace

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
    if (!QDir().mkpath(cleaned)) {
        if (error) *error = QStringLiteral("Cannot create directory %1").arg(cleaned);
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
    struct stat pre {};
    if (::lstat(native.constData(), &pre) == 0) {
        // 先に Symlink・種別・所有者を確認し、シンボリックリンク先へ chmod しない
        if (S_ISLNK(pre.st_mode) || !S_ISDIR(pre.st_mode) || pre.st_uid != ::getuid()) return false;
    } else if (!mkdirPrivateRecursive(cleaned)) {
        return false;
    }
    const int fd = ::open(native.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) {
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
    if (QFileInfo(cleaned).isSymLink()) return false;
    if (!QDir().mkpath(cleaned)) return false;
    if (QFileInfo(cleaned).isSymLink()) return false;
    return QFile::setPermissions(cleaned, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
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
    if (!info.exists() || info.isSymLink() || !info.isFile()) return false;
    return QFile::setPermissions(filePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
}

namespace {

enum class AtomicDirPolicy {
    RequireExisting,  ///< 親ディレクトリの権限を変えず既存ディレクトリに書く
    PreparePrivate,   ///< preparePrivateDirectory で検証・作成する
    EnforceOwnerOnly, ///< ensureOwnerOnlyDirectory で 0700 を強制する
};

bool prepareAtomicParentDir(const QString& targetPath, AtomicDirPolicy dirPolicy, QString* error)
{
    const QString parentDir = QFileInfo(targetPath).absolutePath();
    switch (dirPolicy) {
    case AtomicDirPolicy::RequireExisting:
        return true;
    case AtomicDirPolicy::PreparePrivate:
        return preparePrivateDirectory(parentDir, error);
    case AtomicDirPolicy::EnforceOwnerOnly:
        if (ensureOwnerOnlyDirectory(parentDir)) return true;
        if (error) *error = QStringLiteral("Cannot prepare owner-only directory %1").arg(parentDir);
        return false;
    }
    return false;
}

#ifndef Q_OS_WIN
bool writeAtomicPosix(const QString& targetPath, const QByteArray& bytes, QString* error)
{
    const QByteArray targetNative = QFile::encodeName(targetPath);
    struct stat existing {};
    if (::lstat(targetNative.constData(), &existing) == 0 && !S_ISREG(existing.st_mode)) {
        if (error) *error = QStringLiteral("Refusing to overwrite non-regular file %1").arg(targetPath);
        return false;
    }
    QByteArray tmpNative;
    int fd = -1;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const QString tmpPath = QStringLiteral("%1.tmp.%2.%3")
                                    .arg(targetPath)
                                    .arg(QCoreApplication::applicationPid())
                                    .arg(QRandomGenerator::global()->generate());
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) {
        if (error) *error = QStringLiteral("Cannot create private temp file for %1: %2").arg(targetPath, qt_error_string(errno));
        return false;
    }
    qsizetype written = 0;
    while (written < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.constData() + written,
                                  static_cast<size_t>(bytes.size() - written));
        if (n < 0) {
            if (errno == EINTR) continue;
            const int err = errno;
            ::close(fd);
            ::unlink(tmpNative.constData());
            if (error) *error = QStringLiteral("Failed writing private file %1: %2").arg(targetPath, qt_error_string(err));
            return false;
        }
        written += static_cast<qsizetype>(n);
    }
    if (::fsync(fd) != 0) {
        const int err = errno;
        ::close(fd);
        ::unlink(tmpNative.constData());
        if (error) *error = QStringLiteral("Failed syncing private file %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    if (::close(fd) != 0) {
        const int err = errno;
        ::unlink(tmpNative.constData());
        if (error) *error = QStringLiteral("Failed closing private file %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    if (::lstat(targetNative.constData(), &existing) == 0 && !S_ISREG(existing.st_mode)) {
        ::unlink(tmpNative.constData());
        if (error) *error = QStringLiteral("Refusing to overwrite non-regular file %1").arg(targetPath);
        return false;
    }
    if (::rename(tmpNative.constData(), targetNative.constData()) != 0) {
        const int err = errno;
        ::unlink(tmpNative.constData());
        if (error) *error = QStringLiteral("Cannot replace private file %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    return true;
}
#else
bool writeAtomicWindows(const QString& targetPath, const QByteArray& bytes, AtomicDirPolicy dirPolicy, QString* error)
{
    if (QFileInfo(targetPath).isSymLink()) {
        if (error) *error = QStringLiteral("Refusing to write symlink %1").arg(targetPath);
        return false;
    }
    QSaveFile file(targetPath);
    const bool ownerOnly = (dirPolicy == AtomicDirPolicy::EnforceOwnerOnly);
    const QIODevice::OpenMode mode = ownerOnly
        ? (QIODevice::WriteOnly | QIODevice::Unbuffered)
        : (QIODevice::WriteOnly | QIODevice::Truncate);
    if (!file.open(mode)) {
        if (error) *error = QStringLiteral("Cannot write private file %1").arg(targetPath);
        return false;
    }
    if ((ownerOnly && !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        || file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        if (error) *error = QStringLiteral("Failed writing private file %1").arg(targetPath);
        return false;
    }
    if (!file.commit()) {
        if (error) *error = QStringLiteral("Cannot commit private file %1").arg(targetPath);
        return false;
    }
    if (!ownerOnly) {
        QFile::setPermissions(targetPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    return true;
}
#endif

bool writeAtomicImpl(const QString& targetPath, const QByteArray& bytes, AtomicDirPolicy dirPolicy, QString* error)
{
    if (targetPath.isEmpty() || targetPath.contains(QChar(u'\0'))) {
        if (error) *error = QStringLiteral("Invalid file path: %1").arg(targetPath);
        return false;
    }
    if (!prepareAtomicParentDir(targetPath, dirPolicy, error)) return false;
#ifndef Q_OS_WIN
    return writeAtomicPosix(targetPath, bytes, error);
#else
    return writeAtomicWindows(targetPath, bytes, dirPolicy, error);
#endif
}

} // namespace

bool writeAtomic(const QString& targetPath, const QByteArray& payload, QString* error)
{
    return writeAtomicImpl(targetPath, payload, AtomicDirPolicy::PreparePrivate, error);
}

bool writeOwnerOnlyAtomic(const QString& targetPath, const QByteArray& bytes)
{
    return writeAtomicImpl(targetPath, bytes, AtomicDirPolicy::EnforceOwnerOnly, nullptr);
}

bool writeOwnerOnlyAtomicFile(const QString& targetPath, const QByteArray& bytes, QString* error)
{
    return writeAtomicImpl(targetPath, bytes, AtomicDirPolicy::RequireExisting, error);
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
        const QFileInfo candInfo(candidate);
        if (candInfo.exists() || candInfo.isSymLink()) continue;
        return ReservedRegularFile{candidate, false};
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
    if (info.isSymLink() || !info.isFile() || info.size() < 0 || info.size() > maxBytes) return std::nullopt;
    QFile file(targetPath);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const QByteArray content = file.read(maxBytes + 1);
    if (content.size() > maxBytes) return std::nullopt;
    return content;
#endif
}

void scrubAndRemove(const QString& path)
{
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
    if (!info.isSymLink() && info.isFile()) {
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
