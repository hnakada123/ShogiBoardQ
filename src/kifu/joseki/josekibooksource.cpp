/// @file josekibooksource.cpp
/// @brief 定跡の読み取り専用／オンザフライ参照インターフェースと安全な通常ファイル読み込みの実装

#include "josekibooksource.h"

#include <QCoreApplication>
#include <QFileInfo>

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
// JosekiBookSource
// ============================================================

bool JosekiBookSource::hasMove(const QString &sfen, const QString &usiMove) const
{
    if (usiMove.isEmpty()) return false;
    return hasMoveIn(movesAt(sfen), usiMove);
}

QString JosekiBookSource::leadingMove(const QString &sfen) const
{
    return leadingMoveFrom(movesAt(sfen));
}

QString JosekiBookSource::leadingMoveFrom(const QList<JosekiMove> &moves)
{
    const JosekiMove *best = nullptr;
    for (const JosekiMove &move : moves) {
        if (!best || move.frequency > best->frequency
            || (move.frequency == best->frequency && move.value > best->value)) {
            best = &move;
        }
    }
    return best ? best->move : QString();
}

bool JosekiBookSource::hasMoveIn(const QList<JosekiMove> &moves, const QString &usiMove)
{
    for (const JosekiMove &move : moves) {
        if (move.move == usiMove) return true;
    }
    return false;
}

// ============================================================
// JosekiRegularFile
// ============================================================

namespace JosekiRegularFile {

bool openReadOnly(const QString &filePath, qint64 maxBytes, QFile &file, qint64 &outSize, QString *errorMessage)
{
    outSize = 0;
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
            *errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                                .arg(maxBytes / (1024 * 1024))
                                .arg(filePath);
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
            *errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                                .arg(maxBytes / (1024 * 1024))
                                .arg(filePath);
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

bool readExactAt(QFile &file, qint64 offset, char *dest, qint64 length)
{
    if (offset < 0 || length < 0) return false;
    if (length == 0) return true;
    if (!file.seek(offset)) return false;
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

std::optional<qint64> regularFileSize(const QString &filePath)
{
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
