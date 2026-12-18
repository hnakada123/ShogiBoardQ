/// @file privatefileio_atomic.cpp
/// @brief 原子的ファイル書き込み（所有者限定・通常権限・ストリーミング）の共通実装

#include "privatefileio.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

#ifndef Q_OS_WIN
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <qt_windows.h>
#include <string>
#endif

namespace {

#ifndef Q_OS_WIN
bool writeAllFd(int fd, const char* data, qsizetype size, int* errOut)
{
    qsizetype written = 0;
    while (written < size) {
        const ssize_t n = ::write(fd, data + written, static_cast<size_t>(size - written));
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errOut) *errOut = errno;
            return false;
        }
        written += static_cast<qsizetype>(n);
    }
    return true;
}

int createTempInDir(int dirFd, const QByteArray& baseName, mode_t mode, QByteArray* tempNameOut)
{
    const qint64 pid = QCoreApplication::applicationPid();
    for (int attempt = 0; attempt < 16; ++attempt) {
        const quint64 rnd = QRandomGenerator::system()->generate64();
        const QByteArray candidate = QByteArrayLiteral(".") + baseName + QByteArrayLiteral(".tmp.")
            + QByteArray::number(pid) + QByteArrayLiteral(".") + QByteArray::number(rnd, 16);
        const int fd = ::openat(dirFd, candidate.constData(),
                                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
        if (fd >= 0) {
            if (tempNameOut) *tempNameOut = candidate;
            return fd;
        }
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}

bool checkExistingTargetInDir(int dirFd, const QByteArray& baseName, struct stat* stOut, bool* existedOut)
{
    struct stat st {};
    if (::fstatat(dirFd, baseName.constData(), &st, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(st.st_mode)) return false;
        if (stOut) *stOut = st;
        if (existedOut) *existedOut = true;
        return true;
    }
    if (errno == ENOENT) {
        if (existedOut) *existedOut = false;
        return true;
    }
    return false;
}
#else
bool isReparsePointWindows(const std::wstring& wpath)
{
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool writeAllHandleWindows(HANDLE hFile, const char* data, qsizetype size)
{
    constexpr qsizetype kChunk = 16 * 1024 * 1024;
    qsizetype writtenTotal = 0;
    while (writtenTotal < size) {
        const DWORD toWrite = static_cast<DWORD>(qMin(size - writtenTotal, kChunk));
        DWORD written = 0;
        if (!WriteFile(hFile, data + writtenTotal, toWrite, &written, nullptr) || written == 0) {
            return false;
        }
        writtenTotal += static_cast<qsizetype>(written);
    }
    return true;
}

HANDLE createTempFileWindows(const QString& targetPath, QString* tempQPathOut, std::wstring* tempWPathOut)
{
    const QFileInfo fi(targetPath);
    const QString parentDir = fi.absolutePath();
    const QString baseName = fi.fileName();
    if (parentDir.isEmpty() || baseName.isEmpty()) return INVALID_HANDLE_VALUE;
    const qint64 pid = QCoreApplication::applicationPid();
    for (int attempt = 0; attempt < 16; ++attempt) {
        const quint64 rnd = QRandomGenerator::system()->generate64();
        const QString candQ = QDir(parentDir).filePath(
            QStringLiteral(".%1.tmp.%2.%3").arg(baseName).arg(pid).arg(rnd, 16, 16, QLatin1Char('0')));
        const std::wstring candW = QDir::toNativeSeparators(candQ).toStdWString();
        const HANDLE h = CreateFileW(candW.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            if (tempQPathOut) *tempQPathOut = candQ;
            if (tempWPathOut) *tempWPathOut = candW;
            return h;
        }
        if (GetLastError() != ERROR_FILE_EXISTS) return INVALID_HANDLE_VALUE;
    }
    return INVALID_HANDLE_VALUE;
}
#endif

} // namespace

namespace PrivateFileIO {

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
bool writeAtomicPosix(const QString& targetPath, const QByteArray& bytes, bool ownerOnly, QString* error)
{
    const QFileInfo fi(targetPath);
    const QString parentDir = fi.absolutePath();
    const QByteArray baseName = QFile::encodeName(fi.fileName());
    if (parentDir.isEmpty() || baseName.isEmpty() || baseName == "." || baseName == "..") {
        if (error) *error = QStringLiteral("Invalid target file path: %1").arg(targetPath);
        return false;
    }
    const int dirFd = ::open(QFile::encodeName(parentDir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd < 0) {
        if (error) *error = QStringLiteral("Cannot open directory for %1: %2").arg(targetPath, qt_error_string(errno));
        return false;
    }

    struct stat existing {};
    bool existed = false;
    if (!checkExistingTargetInDir(dirFd, baseName, &existing, &existed)) {
        ::close(dirFd);
        if (error) *error = QStringLiteral("Refusing to overwrite non-regular file %1").arg(targetPath);
        return false;
    }

    QByteArray tempName;
    const mode_t createMode = ownerOnly ? 0600 : 0666;
    const int fd = createTempInDir(dirFd, baseName, createMode, &tempName);
    if (fd < 0) {
        const int err = errno;
        ::close(dirFd);
        if (error) *error = QStringLiteral("Cannot create temp file for %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    if (ownerOnly) {
        if (::fchmod(fd, 0600) != 0) {
            const int err = errno;
            ::close(fd);
            ::unlinkat(dirFd, tempName.constData(), 0);
            ::close(dirFd);
            if (error) *error = QStringLiteral("Failed securing temp file for %1: %2").arg(targetPath, qt_error_string(err));
            return false;
        }
    } else if (existed) {
        // 既存通常ファイルの権限ビット（rwx のみ、SUID/SGID は引き継がない）を維持する
        const int chmodRc = ::fchmod(fd, existing.st_mode & 0777);
        Q_UNUSED(chmodRc)
    }

    int ioErr = 0;
    if (!writeAllFd(fd, bytes.constData(), bytes.size(), &ioErr)) {
        ::close(fd);
        ::unlinkat(dirFd, tempName.constData(), 0);
        ::close(dirFd);
        if (error) *error = QStringLiteral("Failed writing file %1: %2").arg(targetPath, qt_error_string(ioErr));
        return false;
    }
    if (::fsync(fd) != 0) {
        const int err = errno;
        ::close(fd);
        ::unlinkat(dirFd, tempName.constData(), 0);
        ::close(dirFd);
        if (error) *error = QStringLiteral("Failed syncing file %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    if (::close(fd) != 0) {
        const int err = errno;
        ::unlinkat(dirFd, tempName.constData(), 0);
        ::close(dirFd);
        if (error) *error = QStringLiteral("Failed closing file %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    if (!checkExistingTargetInDir(dirFd, baseName, nullptr, nullptr)) {
        ::unlinkat(dirFd, tempName.constData(), 0);
        ::close(dirFd);
        if (error) *error = QStringLiteral("Refusing to overwrite non-regular file %1").arg(targetPath);
        return false;
    }
    if (::renameat(dirFd, tempName.constData(), dirFd, baseName.constData()) != 0) {
        const int err = errno;
        ::unlinkat(dirFd, tempName.constData(), 0);
        ::close(dirFd);
        if (error) *error = QStringLiteral("Cannot replace file %1: %2").arg(targetPath, qt_error_string(err));
        return false;
    }
    const int dirSyncRc = ::fsync(dirFd);
    Q_UNUSED(dirSyncRc)
    ::close(dirFd);
    return true;
}
#else
bool writeAtomicWindows(const QString& targetPath, const QByteArray& bytes, bool ownerOnly, QString* error)
{
    const std::wstring targetWPath = QDir::toNativeSeparators(targetPath).toStdWString();
    const DWORD existingAttrs = GetFileAttributesW(targetWPath.c_str());
    if (QFileInfo(targetPath).isSymLink()
        || (existingAttrs != INVALID_FILE_ATTRIBUTES
            && ((existingAttrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0
                || (existingAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0))) {
        if (error) *error = QStringLiteral("Refusing to overwrite non-regular file %1").arg(targetPath);
        return false;
    }

    QString tempQPath;
    std::wstring tempWPath;
    const HANDLE hFile = createTempFileWindows(targetPath, &tempQPath, &tempWPath);
    if (hFile == INVALID_HANDLE_VALUE) {
        if (error) *error = QStringLiteral("Cannot create temp file for %1").arg(targetPath);
        return false;
    }
    // ownerOnly の場合はデータ書き込み前に一時ファイルへ保護付き DACL を設定し、露出窓をなくす（L3）
    if (ownerOnly && !restrictFileToOwner(tempQPath)) {
        CloseHandle(hFile);
        DeleteFileW(tempWPath.c_str());
        if (error) *error = QStringLiteral("Cannot apply owner-only ACL to temp file for %1").arg(targetPath);
        return false;
    }
    const bool written = writeAllHandleWindows(hFile, bytes.constData(), bytes.size());
    const bool flushed = written && (FlushFileBuffers(hFile) != 0);
    CloseHandle(hFile);
    if (!flushed) {
        DeleteFileW(tempWPath.c_str());
        if (error) *error = QStringLiteral("Failed writing file %1").arg(targetPath);
        return false;
    }
    if (QFileInfo(targetPath).isSymLink() || isReparsePointWindows(targetWPath)) {
        DeleteFileW(tempWPath.c_str());
        if (error) *error = QStringLiteral("Refusing to overwrite symlink %1").arg(targetPath);
        return false;
    }
    if (!MoveFileExW(tempWPath.c_str(), targetWPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tempWPath.c_str());
        if (error) *error = QStringLiteral("Cannot replace file %1").arg(targetPath);
        return false;
    }
    return true;
}
#endif

bool writeAtomicImpl(const QString& targetPath, const QByteArray& bytes, AtomicDirPolicy dirPolicy,
                     bool ownerOnly, QString* error)
{
    if (targetPath.isEmpty() || targetPath.contains(QChar(u'\0'))) {
        if (error) *error = QStringLiteral("Invalid file path: %1").arg(targetPath);
        return false;
    }
    if (!prepareAtomicParentDir(targetPath, dirPolicy, error)) return false;
#ifndef Q_OS_WIN
    return writeAtomicPosix(targetPath, bytes, ownerOnly, error);
#else
    return writeAtomicWindows(targetPath, bytes, ownerOnly, error);
#endif
}

} // namespace

bool writeAtomic(const QString& targetPath, const QByteArray& payload, QString* error)
{
    return writeAtomicImpl(targetPath, payload, AtomicDirPolicy::PreparePrivate, true, error);
}

bool writeOwnerOnlyAtomic(const QString& targetPath, const QByteArray& bytes)
{
    return writeAtomicImpl(targetPath, bytes, AtomicDirPolicy::EnforceOwnerOnly, true, nullptr);
}

bool writeOwnerOnlyAtomicFile(const QString& targetPath, const QByteArray& bytes, QString* error)
{
    return writeAtomicImpl(targetPath, bytes, AtomicDirPolicy::RequireExisting, true, error);
}

bool writeRegularAtomicFile(const QString& targetPath, const QByteArray& bytes, QString* error)
{
    return writeAtomicImpl(targetPath, bytes, AtomicDirPolicy::RequireExisting, false, error);
}

// ============================================================
// AtomicRegularFileWriter
// ============================================================

struct AtomicRegularFileWriter::Impl {
    QString targetPath;
    QString errorString;
    bool opened = false;
#ifndef Q_OS_WIN
    int dirFd = -1;
    int fd = -1;
    QByteArray baseName;
    QByteArray tempName;
#else
    std::wstring targetWPath;
    std::wstring tempWPath;
    HANDLE hFile = INVALID_HANDLE_VALUE;
#endif
};

AtomicRegularFileWriter::AtomicRegularFileWriter(const QString& targetPath)
    : m_impl(std::make_unique<Impl>())
{
    m_impl->targetPath = targetPath;
}

AtomicRegularFileWriter::~AtomicRegularFileWriter()
{
    cancel();
}

bool AtomicRegularFileWriter::open(QString* error)
{
    cancel();
    m_impl->errorString.clear();
    const QString& targetPath = m_impl->targetPath;
    if (targetPath.isEmpty() || targetPath.contains(QChar(u'\0'))) {
        m_impl->errorString = QStringLiteral("Invalid file path.");
        if (error) *error = m_impl->errorString;
        return false;
    }
#ifndef Q_OS_WIN
    const QFileInfo fi(targetPath);
    const QString parentDir = fi.absolutePath();
    const QByteArray baseName = QFile::encodeName(fi.fileName());
    if (parentDir.isEmpty() || baseName.isEmpty() || baseName == "." || baseName == "..") {
        m_impl->errorString = QStringLiteral("Invalid target file path.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    const int dirFd = ::open(QFile::encodeName(parentDir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd < 0) {
        m_impl->errorString = qt_error_string(errno);
        if (error) *error = m_impl->errorString;
        return false;
    }
    struct stat existing {};
    bool existed = false;
    if (!checkExistingTargetInDir(dirFd, baseName, &existing, &existed)) {
        ::close(dirFd);
        m_impl->errorString = QStringLiteral("Refusing to overwrite non-regular file.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    QByteArray tempName;
    const int fd = createTempInDir(dirFd, baseName, 0666, &tempName);
    if (fd < 0) {
        const int err = errno;
        ::close(dirFd);
        m_impl->errorString = qt_error_string(err);
        if (error) *error = m_impl->errorString;
        return false;
    }
    if (existed) {
        const int chmodRc = ::fchmod(fd, existing.st_mode & 0777);
        Q_UNUSED(chmodRc)
    }
    m_impl->dirFd = dirFd;
    m_impl->fd = fd;
    m_impl->baseName = baseName;
    m_impl->tempName = tempName;
    m_impl->opened = true;
    return true;
#else
    const std::wstring targetWPath = QDir::toNativeSeparators(targetPath).toStdWString();
    const DWORD existingAttrs = GetFileAttributesW(targetWPath.c_str());
    if (QFileInfo(targetPath).isSymLink()
        || (existingAttrs != INVALID_FILE_ATTRIBUTES
            && ((existingAttrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0
                || (existingAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0))) {
        m_impl->errorString = QStringLiteral("Refusing to overwrite non-regular file.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    QString tempQPath;
    std::wstring tempWPath;
    const HANDLE hFile = createTempFileWindows(targetPath, &tempQPath, &tempWPath);
    if (hFile == INVALID_HANDLE_VALUE) {
        m_impl->errorString = QStringLiteral("Cannot create temporary file.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    m_impl->targetWPath = targetWPath;
    m_impl->tempWPath = tempWPath;
    m_impl->hFile = hFile;
    m_impl->opened = true;
    return true;
#endif
}

bool AtomicRegularFileWriter::write(const QByteArray& data, QString* error)
{
    return write(data.constData(), data.size(), error);
}

bool AtomicRegularFileWriter::write(const char* data, qsizetype size, QString* error)
{
    if (!m_impl->opened) {
        m_impl->errorString = QStringLiteral("File is not open.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    if (size <= 0) return true;
#ifndef Q_OS_WIN
    int ioErr = 0;
    if (!writeAllFd(m_impl->fd, data, size, &ioErr)) {
        m_impl->errorString = qt_error_string(ioErr);
        if (error) *error = m_impl->errorString;
        return false;
    }
    return true;
#else
    if (!writeAllHandleWindows(m_impl->hFile, data, size)) {
        m_impl->errorString = QStringLiteral("Failed writing temporary file.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    return true;
#endif
}

bool AtomicRegularFileWriter::commit(QString* error)
{
    if (!m_impl->opened) {
        m_impl->errorString = QStringLiteral("File is not open.");
        if (error) *error = m_impl->errorString;
        return false;
    }
#ifndef Q_OS_WIN
    const int fd = m_impl->fd;
    const int dirFd = m_impl->dirFd;
    const QByteArray baseName = m_impl->baseName;
    const QByteArray tempName = m_impl->tempName;
    m_impl->fd = -1;
    m_impl->dirFd = -1;
    m_impl->opened = false;

    int err = 0;
    if (::fsync(fd) != 0) err = errno;
    if (::close(fd) != 0 && err == 0) err = errno;
    if (err == 0 && !checkExistingTargetInDir(dirFd, baseName, nullptr, nullptr)) {
        err = ELOOP;
    }
    if (err == 0 && ::renameat(dirFd, tempName.constData(), dirFd, baseName.constData()) != 0) {
        err = errno;
    }
    if (err != 0) {
        ::unlinkat(dirFd, tempName.constData(), 0);
        ::close(dirFd);
        m_impl->errorString = qt_error_string(err);
        if (error) *error = m_impl->errorString;
        return false;
    }
    const int dirSyncRc = ::fsync(dirFd);
    Q_UNUSED(dirSyncRc)
    ::close(dirFd);
    return true;
#else
    const HANDLE hFile = m_impl->hFile;
    const std::wstring targetWPath = m_impl->targetWPath;
    const std::wstring tempWPath = m_impl->tempWPath;
    m_impl->hFile = INVALID_HANDLE_VALUE;
    m_impl->opened = false;

    const bool flushed = (FlushFileBuffers(hFile) != 0);
    CloseHandle(hFile);
    if (!flushed) {
        DeleteFileW(tempWPath.c_str());
        m_impl->errorString = QStringLiteral("Failed flushing temporary file.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    if (QFileInfo(m_impl->targetPath).isSymLink() || isReparsePointWindows(targetWPath)) {
        DeleteFileW(tempWPath.c_str());
        m_impl->errorString = QStringLiteral("Refusing to overwrite symbolic link.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    if (!MoveFileExW(tempWPath.c_str(), targetWPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tempWPath.c_str());
        m_impl->errorString = QStringLiteral("Failed committing file.");
        if (error) *error = m_impl->errorString;
        return false;
    }
    return true;
#endif
}

void AtomicRegularFileWriter::cancel()
{
    if (!m_impl || !m_impl->opened) return;
    m_impl->opened = false;
#ifndef Q_OS_WIN
    if (m_impl->fd >= 0) {
        ::close(m_impl->fd);
        m_impl->fd = -1;
    }
    if (m_impl->dirFd >= 0) {
        if (!m_impl->tempName.isEmpty()) {
            ::unlinkat(m_impl->dirFd, m_impl->tempName.constData(), 0);
        }
        ::close(m_impl->dirFd);
        m_impl->dirFd = -1;
    }
    m_impl->tempName.clear();
#else
    if (m_impl->hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_impl->hFile);
        m_impl->hFile = INVALID_HANDLE_VALUE;
    }
    if (!m_impl->tempWPath.empty()) {
        DeleteFileW(m_impl->tempWPath.c_str());
        m_impl->tempWPath.clear();
    }
#endif
}

bool AtomicRegularFileWriter::isOpen() const noexcept
{
    return m_impl && m_impl->opened;
}

const QString& AtomicRegularFileWriter::errorString() const noexcept
{
    return m_impl->errorString;
}

} // namespace PrivateFileIO
