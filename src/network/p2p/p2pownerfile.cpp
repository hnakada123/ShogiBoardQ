/// @file p2pownerfile.cpp
/// @brief P2P対局の保存物の書き方の実装

#include "p2pownerfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <sodium.h>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace P2pOwnerFile {

#ifdef Q_OS_UNIX
namespace {

bool mkdirPrivateRecursive(const QString& dirPath)
{
    const QString cleaned = QDir::cleanPath(dirPath);
    if (cleaned.isEmpty()) return false;
    const QByteArray native = QFile::encodeName(cleaned);
    struct stat st {};
    if (::lstat(native.constData(), &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    const QString parent = QFileInfo(cleaned).path();
    if (parent != cleaned && !parent.isEmpty()) {
        if (!mkdirPrivateRecursive(parent)) return false;
    }
    if (::mkdir(native.constData(), 0700) == 0) return true;
    if (errno == EEXIST) {
        return ::lstat(native.constData(), &st) == 0 && S_ISDIR(st.st_mode);
    }
    return false;
}

} // namespace
#endif

bool ensureDirectory(const QString& path)
{
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(path);
    struct stat pre {};
    if (::lstat(native.constData(), &pre) == 0) {
        // 先に Symlink・種別・所有者を確認し、シンボリックリンク先へ chmod しない（M10）
        if (S_ISLNK(pre.st_mode) || !S_ISDIR(pre.st_mode) || pre.st_uid != ::getuid()) return false;
    } else if (!mkdirPrivateRecursive(path)) {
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
    if (QFileInfo(path).isSymLink()) return false;
    if (!QDir().mkpath(path)) return false;
    if (QFileInfo(path).isSymLink()) return false;
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
}

bool writeAtomically(const QString& path, const QByteArray& bytes)
{
    if (!ensureDirectory(QFileInfo(path).absolutePath())) return false;
    if (QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    // 書く中身（合言葉なしの鍵のファイルなら種そのもの）を、Qt の内部の書き込み用の領域に写さない
    if (!file.open(QIODevice::WriteOnly | QIODevice::Unbuffered)) return false;
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) || file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

std::optional<QByteArray> readRegularOwnerFile(const QString& path, qint64 maxBytes)
{
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return std::nullopt;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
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
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile()) return std::nullopt;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    return file.read(maxBytes + 1);
#endif
}

void scrubAndRemove(const QString& path)
{
#ifdef Q_OS_UNIX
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

} // namespace P2pOwnerFile
