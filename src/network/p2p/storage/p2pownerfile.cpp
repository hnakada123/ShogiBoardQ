/// @file p2pownerfile.cpp
/// @brief P2P対局の保存物の書き方の実装

#include "p2pownerfile.h"

#include "privatefileio.h"

#include <QFile>
#include <QFileInfo>

#include <sodium.h>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#endif

namespace P2pOwnerFile {

bool ensureDirectory(const QString& path)
{
    return PrivateFileIO::ensureOwnerOnlyDirectory(path);
}

bool writeAtomically(const QString& path, const QByteArray& bytes)
{
    return PrivateFileIO::writeOwnerOnlyAtomic(path, bytes);
}

std::optional<QByteArray> readRegularOwnerFile(const QString& path, qint64 maxBytes)
{
    if (path.isEmpty() || maxBytes <= 0 || PrivateFileIO::isUncLikePath(path)) return std::nullopt;
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return std::nullopt;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()
        || (st.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        ::close(fd);
        return std::nullopt;
    }
    QByteArray out;
    const qint64 limit = maxBytes + 1;
    out.reserve(static_cast<qsizetype>(qMin<qint64>(st.st_size, limit)));
    char buf[1024];
    while (out.size() < limit) {
        const size_t want = static_cast<size_t>(qMin<qint64>(static_cast<qint64>(sizeof(buf)), limit - out.size()));
        const ssize_t n = ::read(fd, buf, want);
        if (n < 0) {
            if (errno == EINTR) continue;
            sodium_memzero(buf, sizeof(buf));
            if (!out.isEmpty()) sodium_memzero(out.data(), static_cast<size_t>(out.size()));
            out.clear();
            ::close(fd);
            return std::nullopt;
        }
        if (n == 0) break;
        out.append(buf, static_cast<qsizetype>(n));
    }
    sodium_memzero(buf, sizeof(buf));
    ::close(fd);
    return out;
#else
    if (!PrivateFileIO::isNonSymlinkRegularOrAbsent(path)) return std::nullopt;
#ifdef Q_OS_WIN
    const std::wstring wpath = path.toStdWString();
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES
        || (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) != 0) {
        return std::nullopt;
    }
#endif
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile()) return std::nullopt;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    QByteArray out = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        if (!out.isEmpty()) sodium_memzero(out.data(), static_cast<size_t>(out.size()));
        out.clear();
        return std::nullopt;
    }
    return out;
#endif
}

void scrubAndRemove(const QString& path)
{
    PrivateFileIO::scrubAndRemove(path);
}

} // namespace P2pOwnerFile
