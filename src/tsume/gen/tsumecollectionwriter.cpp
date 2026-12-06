/// @file tsumecollectionwriter.cpp
/// @brief 詰将棋局面の一覧（局面集ファイル）の書き出しと追記の実装

#include "tsumecollectionwriter.h"

#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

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
    const bool existingNonEmpty = QFileInfo::exists(filePath) && QFileInfo(filePath).size() > 0;
    m_file.setFileName(filePath);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        if (errorMessage) *errorMessage = m_file.errorString();
        return false;
    }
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
