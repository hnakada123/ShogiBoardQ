/// @file imagefilewriter.cpp
/// @brief QImage のファイル書き出し共通ヘルパの実装

#include "imagefilewriter.h"

#include <QFileInfo>
#include <QImageWriter>
#include <QSaveFile>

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

bool write(const QImage& image, const QString& filePath, const QString& format, QString* errorOut)
{
    const QFileInfo fi(filePath);
    if (fi.isSymLink()) {
        if (errorOut) *errorOut = QStringLiteral("Refusing to overwrite symbolic link.");
        return false;
    }
    const QString fmt = normalizeFormat(format.isEmpty() ? fi.suffix() : format);
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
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
