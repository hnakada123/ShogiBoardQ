/// @file tsumecollectionwriter.cpp
/// @brief 詰将棋局面の一覧（局面集ファイル）の書き出しと追記の実装

#include "tsumecollectionwriter.h"

#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace TsumeCollectionWriter {

namespace {
/// 書く1項目を1行にする（エンジン名や途中保存の局面に改行があっても、読み直したときに行が増えない）
QString singleLine(QString text)
{
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return text;
}
} // namespace

QString line(const QString& sfen, const QStringList& pv, bool includePv)
{
    if (!includePv || pv.isEmpty()) return sfen;
    return sfen + QStringLiteral(" moves ") + pv.join(QLatin1Char(' '));
}

bool save(const QString& filePath, const QStringList& header, const QStringList& lines,
          QString* errorMessage)
{
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) {
        if (errorMessage) *errorMessage = QStringLiteral("Invalid output file path.");
        return false;
    }
    const QFileInfo fi(filePath);
    if (fi.isSymLink()) {
        if (errorMessage) *errorMessage = QStringLiteral("Output path is a symbolic link.");
        return false;
    }
#ifdef Q_OS_UNIX
    struct stat existingSt {};
    if (::lstat(QFile::encodeName(filePath).constData(), &existingSt) == 0 && !S_ISREG(existingSt.st_mode)) {
        if (errorMessage) *errorMessage = QStringLiteral("Output path is not a regular file.");
        return false;
    }
#endif
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMessage) *errorMessage = file.errorString();
        return false;
    }

    QTextStream out(&file);
    for (const QString& text : header) out << singleLine(text) << '\n';
    for (const QString& text : lines) {
        if (!text.isEmpty()) out << singleLine(text) << '\n';
    }
    out.flush();
    if (out.status() != QTextStream::Ok || !file.commit()) {
        if (errorMessage) *errorMessage = file.errorString();
        return false;
    }
    return true;
}

Appender::~Appender()
{
    close();
}

bool Appender::open(const QString& filePath, const QStringList& headerLines, QString* errorMessage)
{
    close();
    if (filePath.isEmpty() || filePath.contains(QChar(u'\0'))) {
        if (errorMessage) *errorMessage = QStringLiteral("Invalid output file path.");
        return false;
    }
#ifdef Q_OS_UNIX
    // シンボリックリンクをたどらず、O_NONBLOCK で FIFO ブロックも防ぎつつ通常ファイルだけを追記用に開く
    const int fd = ::open(QFile::encodeName(filePath).constData(),
                          O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644);
    if (fd < 0) {
        if (errorMessage) *errorMessage = qt_error_string(errno);
        return false;
    }
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        const int err = (st.st_mode != 0) ? EINVAL : errno;
        ::close(fd);
        if (errorMessage) {
            *errorMessage = !S_ISREG(st.st_mode)
                ? QStringLiteral("Output path is not a regular file.")
                : qt_error_string(err);
        }
        return false;
    }
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags >= 0 && (flags & O_NONBLOCK) != 0) {
        (void)::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
    }
    const bool existingNonEmpty = st.st_size > 0;
    if (!m_file.open(fd, QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text,
                     QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        if (errorMessage) *errorMessage = m_file.errorString();
        return false;
    }
#else
    const QFileInfo info(filePath);
    if (info.isSymLink()) {
        if (errorMessage) *errorMessage = QStringLiteral("Output path is a symbolic link.");
        return false;
    }
    const bool existingNonEmpty = info.exists() && info.size() > 0;
    m_file.setFileName(filePath);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        if (errorMessage) *errorMessage = m_file.errorString();
        return false;
    }
#endif
    m_headerWritten = existingNonEmpty;
    m_pendingHeader = existingNonEmpty ? QStringList{} : headerLines;
    return true;
}

bool Appender::append(const QString& sfen, const QStringList& pv, bool includePv, QString* errorMessage)
{
    if (!m_file.isOpen()) {
        if (errorMessage) *errorMessage = QStringLiteral("Output file is not open.");
        return false;
    }
    QTextStream out(&m_file);
    if (!m_headerWritten) {
        for (const QString& headerLine : std::as_const(m_pendingHeader)) {
            out << singleLine(headerLine) << '\n';
        }
        m_pendingHeader.clear();
        m_headerWritten = true;
    }
    const QString formatted = singleLine(line(sfen, pv, includePv));
    if (!formatted.isEmpty()) out << formatted << '\n';
    out.flush();
    if (out.status() != QTextStream::Ok || !m_file.flush()) {
        if (errorMessage) *errorMessage = m_file.errorString();
        return false;
    }
    return true;
}

void Appender::close()
{
    if (m_file.isOpen()) {
        m_file.flush();
        m_file.close();
    }
    m_headerWritten = false;
    m_pendingHeader.clear();
}

} // namespace TsumeCollectionWriter
