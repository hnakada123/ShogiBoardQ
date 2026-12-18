/// @file imagefilewriter.cpp
/// @brief QImage のファイル書き出し共通ヘルパの実装

#include "imagefilewriter.h"
#include "privatefileio.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImageWriter>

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
    // 全 OS でシンボリックリンク非追従・通常ファイル検証付きの原子的書き出しへ統一する（M13 / L3）
    if (ownerOnly) {
        return PrivateFileIO::writeOwnerOnlyAtomicFile(filePath, encoded, errorOut);
    }
    return PrivateFileIO::writeRegularAtomicFile(filePath, encoded, errorOut);
}

} // namespace ImageFileWriter
