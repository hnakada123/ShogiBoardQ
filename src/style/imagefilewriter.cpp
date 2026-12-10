/// @file imagefilewriter.cpp
/// @brief QImage のファイル書き出し共通ヘルパの実装

#include "imagefilewriter.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QRandomGenerator>
#include <QSaveFile>

#ifndef Q_OS_WIN
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ImageFileWriter {

QSet<QString> supportedFormats()
{
    QSet<QString> formats;
    const auto list = QImageWriter::supportedImageFormats();
    for (const QByteArray& f : list) {
        formats.insert(QString::fromLatin1(f).toLower());
    }
    return formats;
}

QString normalizeFormat(const QString& formatOrSuffix, const QString& defaultFormat)
{
    QString fmt = formatOrSuffix.trimmed().toLower();
    if (fmt.isEmpty()) fmt = defaultFormat.trimmed().toLower();
    if (fmt == QLatin1String("jpg")) fmt = QStringLiteral("jpeg");
    return fmt;
}

bool isFormatAvailable(const QSet<QString>& formats, const QString& formatKey)
{
    const QString key = normalizeFormat(formatKey, QString());
    if (key.isEmpty()) return false;
    if (key == QLatin1String("jpeg")) {
        return formats.contains(QStringLiteral("jpeg")) || formats.contains(QStringLiteral("jpg"));
    }
    return formats.contains(key);
}

#ifndef Q_OS_WIN
namespace {

bool writeOwnerOnlyPosix(const QByteArray& encoded, const QString& filePath, QString* errorOut)
{
    const QByteArray targetNative = QFile::encodeName(filePath);
    struct stat existingSt {};
    if (::lstat(targetNative.constData(), &existingSt) == 0 && !S_ISREG(existingSt.st_mode)) {
        if (errorOut) *errorOut = QStringLiteral("Refusing to overwrite non-regular file.");
        return false;
    }
    QByteArray tmpNative;
    int fd = -1;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const QString tmpPath = QStringLiteral("%1.tmp.%2.%3")
                                    .arg(filePath)
                                    .arg(QCoreApplication::applicationPid())
                                    .arg(QRandomGenerator::global()->generate());
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST) break;
    }
    if (fd < 0) {
        if (errorOut) *errorOut = qt_error_string(errno);
        return false;
    }
    qsizetype written = 0;
    while (written < encoded.size()) {
        const ssize_t n = ::write(fd, encoded.constData() + written, static_cast<size_t>(encoded.size() - written));
        if (n < 0) {
            if (errno == EINTR) continue;
            const int err = errno;
            ::close(fd);
            ::unlink(tmpNative.constData());
            if (errorOut) *errorOut = qt_error_string(err);
            return false;
        }
        written += static_cast<qsizetype>(n);
    }
    if (::fsync(fd) != 0) {
        const int err = errno;
        ::close(fd);
        ::unlink(tmpNative.constData());
        if (errorOut) *errorOut = qt_error_string(err);
        return false;
    }
    if (::close(fd) != 0) {
        const int err = errno;
        ::unlink(tmpNative.constData());
        if (errorOut) *errorOut = qt_error_string(err);
        return false;
    }
    if (::lstat(targetNative.constData(), &existingSt) == 0 && !S_ISREG(existingSt.st_mode)) {
        ::unlink(tmpNative.constData());
        if (errorOut) *errorOut = QStringLiteral("Refusing to overwrite non-regular file.");
        return false;
    }
    if (::rename(tmpNative.constData(), targetNative.constData()) != 0) {
        const int err = errno;
        ::unlink(tmpNative.constData());
        if (errorOut) *errorOut = qt_error_string(err);
        return false;
    }
    return true;
}

} // namespace
#endif

bool write(const QImage& image, const QString& filePath, const QString& format, QString* errorOut, bool ownerOnly)
{
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) {
        if (errorOut) *errorOut = QStringLiteral("Invalid file path.");
        return false;
    }
    const QFileInfo fi(filePath);
    if (fi.isSymLink()) {
        if (errorOut) *errorOut = QStringLiteral("Refusing to overwrite symbolic link.");
        return false;
    }
    const QString fmt = normalizeFormat(format.isEmpty() ? fi.suffix() : format);
#ifndef Q_OS_WIN
    if (ownerOnly) {
        QByteArray encoded;
        QBuffer buffer(&encoded);
        if (!buffer.open(QIODevice::WriteOnly)) {
            if (errorOut) *errorOut = buffer.errorString();
            return false;
        }
        QImageWriter writer(&buffer, fmt.toLatin1());
        if (fmt == QLatin1String("jpeg") || fmt == QLatin1String("webp")) {
            writer.setQuality(95);
        }
        if (!writer.write(image)) {
            if (errorOut) *errorOut = writer.errorString();
            return false;
        }
        return writeOwnerOnlyPosix(encoded, filePath, errorOut);
    }
#endif
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    if (ownerOnly) {
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    QImageWriter writer(&file, fmt.toLatin1());
    if (fmt == QLatin1String("jpeg") || fmt == QLatin1String("webp")) {
        writer.setQuality(95);
    }
    if (!writer.write(image)) {
        if (errorOut) *errorOut = writer.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    return true;
}

} // namespace ImageFileWriter
