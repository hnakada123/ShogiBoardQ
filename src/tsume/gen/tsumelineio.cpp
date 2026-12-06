/// @file tsumelineio.cpp
/// @brief 詰将棋生成の入力ファイル読み込みと行分割ヘルパの実装

#include "tsumelineio.h"

#include "boundedfile.h"
#include "tsumegeneratorlimits.h"

#include <QCoreApplication>

namespace TsumeLineIo {

namespace {

/// 行の " moves " の後ろの手の数
qint64 countMoveWords(QStringView line)
{
    const qsizetype movesIdx = line.indexOf(QLatin1String(" moves "));
    if (movesIdx < 0) return 0;
    qint64 count = 0;
    bool inWord = false;
    for (const QChar ch : line.sliced(movesIdx + 7)) {
        const bool space = ch.isSpace();
        if (!space && !inWord) ++count;
        inWord = !space;
    }
    return count;
}

} // namespace

std::optional<ParsedLine> parseSfenMovesLine(QStringView rawLine)
{
    const QStringView trimmed = rawLine.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) return std::nullopt;
    ParsedLine out;
    const qsizetype movesIdx = trimmed.indexOf(QLatin1String(" moves "));
    if (movesIdx < 0) {
        out.sfen = trimmed.toString();
        return out;
    }
    out.hasMoves = true;
    out.sfen = trimmed.left(movesIdx).trimmed().toString();
    out.pv = trimmed.mid(movesIdx + 7).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (out.sfen.isEmpty()) return std::nullopt;
    return out;
}

std::optional<QStringList> readInputLines(const QString& path, QString* errorString)
{
    QByteArray bytes;
    const BoundedFile::Result res = BoundedFile::read(path, BoundedFile::kMaxCollectionBytes, bytes);
    if (res != BoundedFile::Result::Ok) {
        if (errorString) *errorString = BoundedFile::describe(res, path, BoundedFile::kMaxCollectionBytes);
        return std::nullopt;
    }
    const QString text = QString::fromUtf8(bytes);
    const QStringView view(text);
    QStringList lines;
    qint64 moveCount = 0;
    qsizetype pos = 0;
    while (pos <= view.size()) {
        const qsizetype nl = view.indexOf(QLatin1Char('\n'), pos);
        QStringView raw = (nl < 0) ? view.sliced(pos) : view.sliced(pos, nl - pos);
        QStringView trimmed = raw.trimmed();
        if (trimmed.startsWith(QChar(0xfeff))) trimmed = trimmed.sliced(1).trimmed();
        if (!trimmed.isEmpty() && !trimmed.startsWith(QLatin1Char('#'))) {
            // 行ごとに局面を調べ、手順から類似作のキーを作るので、行と手の数に上限を置く
            // （黙って読み捨てると、除外したはずの局面を生成してしまうので、読まずに失敗にする）
            if (lines.size() >= TsumeGeneratorLimits::kMaxInputLines) {
                if (errorString) {
                    *errorString = QCoreApplication::translate(
                        "TsumeRetrogradeGenerator", "局面の行が多すぎます（%1 行まで）。")
                        .arg(TsumeGeneratorLimits::kMaxInputLines);
                }
                return std::nullopt;
            }
            moveCount += countMoveWords(trimmed);
            if (moveCount > TsumeGeneratorLimits::kMaxInputMoves) {
                if (errorString) {
                    *errorString = QCoreApplication::translate(
                        "TsumeRetrogradeGenerator", "手順の手が多すぎます（合わせて %1 手まで）。")
                        .arg(TsumeGeneratorLimits::kMaxInputMoves);
                }
                return std::nullopt;
            }
            lines.append(trimmed.toString());
        }
        if (nl < 0) break;
        pos = nl + 1;
    }
    return lines;
}

} // namespace TsumeLineIo
