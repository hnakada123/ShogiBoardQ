/// @file josekibookio.cpp
/// @brief 定跡コーデック共通の安全ファイル I/O とチャンク原子保存の実装

#include "josekibookio.h"

#include <QCoreApplication>
#include <QFileInfo>

#include <algorithm>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

} // namespace

// ============================================================
// JosekiBookLimits
// ============================================================

namespace JosekiBookLimits {

QString fileSizeExceededMessage(qint64 maxBytes, const QString &filePath)
{
    const qint64 maxMb = maxBytes / (qint64(1024) * 1024);
    return QCoreApplication::translate(
               "JosekiBook",
               "定跡ファイルのサイズが上限（%1 MB）を超えています。\nファイル: %2")
        .arg(QString::number(maxMb), filePath);
}

QString lineSizeExceededMessage(qint64 maxLineBytes, const QString &filePath)
{
    const qint64 maxKb = maxLineBytes / qint64(1024);
    return QCoreApplication::translate(
               "JosekiBook",
               "定跡ファイルの1行の長さが上限（%1 KB）を超えています。\nファイル: %2")
        .arg(QString::number(maxKb), filePath);
}

QString entryLimitExceededMessage(const QString &filePath)
{
    return QCoreApplication::translate(
               "JosekiBook",
               "定跡ファイルの登録数が上限を超えています。\nファイル: %1")
        .arg(filePath);
}

} // namespace JosekiBookLimits

// ============================================================
// JosekiRegularFile
// ============================================================

namespace JosekiRegularFile {

bool openReadOnly(const QString &filePath, qint64 maxBytes, QFile &file, qint64 &outSize, QString *errorMessage)
{
    outSize = 0;
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(filePath).constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    struct stat opened {};
    if (::fstat(fd, &opened) != 0 || !S_ISREG(opened.st_mode)) {
        ::close(fd);
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    if (opened.st_size < 0 || (maxBytes > 0 && opened.st_size > maxBytes)) {
        ::close(fd);
        if (errorMessage) {
            *errorMessage = JosekiBookLimits::fileSizeExceededMessage(maxBytes, filePath);
        }
        return false;
    }
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    outSize = static_cast<qint64>(opened.st_size);
    return true;
#else
    const QFileInfo info(filePath);
    if (!info.isFile()) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    const qint64 size = info.size();
    if (size < 0 || (maxBytes > 0 && size > maxBytes)) {
        if (errorMessage) {
            *errorMessage = JosekiBookLimits::fileSizeExceededMessage(maxBytes, filePath);
        }
        return false;
    }
    file.setFileName(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    outSize = size;
    return true;
#endif
}

bool readExact(QFile &file, char *dest, qint64 length)
{
    if (length < 0) return false;
    if (length == 0) return true;
    qint64 remaining = length;
    char *cursor = dest;
    while (remaining > 0) {
        const qint64 got = file.read(cursor, remaining);
        if (got <= 0) return false;
        cursor += got;
        remaining -= got;
    }
    return true;
}

bool readExactAt(QFile &file, qint64 offset, char *dest, qint64 length)
{
    if (offset < 0 || length < 0) return false;
    if (length == 0) return true;
    if (!file.seek(offset)) return false;
    return readExact(file, dest, length);
}

bool readBounded(const QString &filePath, qint64 maxBytes, const CancelFlag &cancel, QByteArray &out,
                 bool &canceled, QString &errorMessage, const QString &readErrorMessage)
{
    out.clear();
    canceled = false;

    QFile file;
    qint64 fileSize = 0;
    if (!openReadOnly(filePath, maxBytes, file, fileSize, &errorMessage)) {
        return false;
    }

    out.reserve(static_cast<qsizetype>(fileSize));
    qint64 totalRead = 0;
    while (!file.atEnd()) {
        if (isCanceled(cancel)) {
            out.clear();
            canceled = true;
            return false;
        }
        const qint64 remainingAllowance = (maxBytes - totalRead) + 1;
        const qint64 toRead = std::min(JosekiBookLimits::kReadChunkBytes, remainingAllowance);
        const QByteArray chunk = file.read(toRead);
        if (chunk.isEmpty()) {
            if (file.error() != QFileDevice::NoError) {
                out.clear();
                errorMessage = readErrorMessage.isEmpty()
                    ? translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイル読み込み中にエラーが発生しました: %1")).arg(filePath)
                    : readErrorMessage;
                return false;
            }
            break;
        }
        totalRead += chunk.size();
        if (totalRead > maxBytes) {
            out.clear();
            errorMessage = JosekiBookLimits::fileSizeExceededMessage(maxBytes, filePath);
            return false;
        }
        out.append(chunk);
    }
    return true;
}

std::optional<qint64> regularFileSize(const QString &filePath)
{
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) return std::nullopt;
#ifdef Q_OS_UNIX
    struct stat st {};
    if (::stat(QFile::encodeName(filePath).constData(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        return std::nullopt;
    }
    return static_cast<qint64>(st.st_size);
#else
    const QFileInfo info(filePath);
    if (!info.isFile() || info.size() < 0) return std::nullopt;
    return info.size();
#endif
}

} // namespace JosekiRegularFile

// ============================================================
// ChunkedSaveFileWriter
// ============================================================

ChunkedSaveFileWriter::ChunkedSaveFileWriter(const QString &filePath, const CancelFlag &cancel)
    : m_filePath(filePath)
    , m_cancel(cancel)
    , m_file(filePath)
{
    m_buffer.reserve(JosekiBookLimits::kSaveChunkBytes + 4096);
}

bool ChunkedSaveFileWriter::open(QIODevice::OpenMode mode)
{
    if (::isCanceled(m_cancel)) {
        m_canceled = true;
        return false;
    }
    if (m_filePath.isEmpty() || m_filePath.contains(QChar(u'\0')) || QFileInfo(m_filePath).isSymLink()) {
        m_errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(m_filePath);
        return false;
    }
#ifdef Q_OS_UNIX
    struct stat existing {};
    if (::lstat(QFile::encodeName(m_filePath).constData(), &existing) == 0 && !S_ISREG(existing.st_mode)) {
        m_errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(m_filePath);
        return false;
    }
#endif
    if (!m_file.open(mode)) {
        m_errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(m_filePath);
        return false;
    }
    return true;
}

bool ChunkedSaveFileWriter::flushIfNeeded()
{
    if (m_buffer.size() < JosekiBookLimits::kSaveChunkBytes) return true;
    return flush();
}

bool ChunkedSaveFileWriter::flush()
{
    if (m_buffer.isEmpty()) return true;
    if (::isCanceled(m_cancel)) {
        cancel();
        return false;
    }
    const bool ok = (m_file.write(m_buffer) == m_buffer.size());
    // Qt6 では clear() が予約バッファを解放するため resize(0) で容量を保持する
    m_buffer.resize(0);
    if (!ok) {
        m_errorMessage =
            translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイル書き込み中にエラーが発生しました: %1")).arg(m_filePath);
        m_file.cancelWriting();
        return false;
    }
    return true;
}

bool ChunkedSaveFileWriter::commit()
{
    if (!flush()) return false;
    if (::isCanceled(m_cancel)) {
        cancel();
        return false;
    }
    if (!m_file.commit()) {
        m_errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(m_filePath);
        return false;
    }
    return true;
}

void ChunkedSaveFileWriter::cancel()
{
    m_file.cancelWriting();
    m_buffer.clear();
    m_canceled = true;
}
