/// @file kiflexer.cpp
/// @brief KIF形式固有の字句解析・トークン化の実装・BOD盤面解析

#include "kiflexer.h"

#include "bodcodec.h"
#include "parsecommon.h"

#include <QRegularExpression>
#include "shoginotation.h"

namespace {

const QRegularExpression& nextMoveNumberRe()
{
    static const auto& re = *[]() {
        static const QRegularExpression r(QStringLiteral("\\s+[0-9０-９]"));
        return &r;
    }();
    return re;
}

} // namespace

namespace KifLexer {

std::optional<int> startsWithMoveNumber(QStringView line)
{
    int digits = 0;
    while (digits < line.size()) {
        const ushort u = line.at(digits).unicode();
        const bool ascii = (u >= '0' && u <= '9');
        const bool zenk  = (u >= 0xFF10 && u <= 0xFF19);
        if (!ascii && !zenk) break;
        ++digits;
    }
    if (digits == 0 || digits >= line.size()) return std::nullopt;
    const QChar next = line.at(digits);
    if (!next.isSpace() && !ShogiNotation::isTurnMark(next)) return std::nullopt;
    return digits;
}

bool isMoveTableHeading(QStringView line)
{
    return line.contains(u"手数----");
}

namespace {

/// 消費時間（"( m:ss/H:MM:SS)"。分と時間は何桁でもよい）
const QRegularExpression& kifTimeRe()
{
    static const QRegularExpression re(
        QStringLiteral("\\(\\s*([0-9０-９]+)[:：]([0-9０-９]{2})(?:\\s*[／/]\\s*([0-9０-９]+)[:：]([0-9０-９]{2})[:：]([0-9０-９]{2}))?\\s*\\)"));
    return re;
}

/// 消費時間の欄を値にする（秒・分が60以上なら読めない表記として残す）
RecordTime timeOf(const QRegularExpressionMatch& m)
{
    const auto number = [&m](int index) { return static_cast<qint64>(ShogiNotation::numberFromDigits(m.captured(index))); };
    const bool hasTotal = m.lastCapturedIndex() >= 5 && !m.captured(3).isEmpty();
    const qint64 minutes = number(1), seconds = number(2);
    const qint64 hours = hasTotal ? number(3) : 0;
    const qint64 totalMinutes = hasTotal ? number(4) : 0;
    const qint64 totalSeconds = hasTotal ? number(5) : 0;
    if (seconds >= 60 || totalMinutes >= 60 || totalSeconds >= 60) {
        RecordTime unreadable;
        unreadable.importedText = m.captured(0);
        return unreadable;
    }
    return RecordTime::fromMilliseconds((minutes * 60 + seconds) * 1000,
                                        ((hours * 60 + totalMinutes) * 60 + totalSeconds) * 1000);
}

/// 行内のコメントの始まり（* か ＊。なければ -1）
qsizetype commentStart(const QString& text)
{
    const qsizetype ascii = text.indexOf(QChar(u'*'));
    const qsizetype wide = text.indexOf(QChar(u'＊'));
    if (ascii < 0) return wide;
    return wide < 0 ? ascii : qMin(ascii, wide);
}

} // namespace

const QRegularExpression& variationHeaderCaptureRe()
{
    static const auto& re = *[]() {
        static const QRegularExpression r(QStringLiteral("^\\s*変化[:：]\\s*([0-9０-９]+)\\s*手"));
        return &r;
    }();
    return re;
}

QList<NumberedMove> readNumberedMoves(const QString& source, qsizetype maxMoves, const CancelFlag& cancel)
{
    static const QRegularExpression s_branchMark(QStringLiteral("\\s*[+＋]$"));
    QList<NumberedMove> moves;
    // 行の残りは複製せずに位置で進め、コメントの始まりと消費時間の欄は行の先頭から1度ずつしか探さない
    // （手ごとに残り全体を複製して探し直すと、1行に多くの手を並べた行で二乗の時間になる。セキュリティ監査 S6）
    const QStringView all(source);
    const qsizetype commentAt = commentStart(source);
    // 正規表現は既定では照合のたびに文字列全体の UTF-16 を確かめるので、行を1度確かめて省く
    const QRegularExpression::MatchOptions options = all.isValidUtf16()
        ? QRegularExpression::DontCheckSubjectStringMatchOption : QRegularExpression::NoMatchOption;
    const auto find = [options](const QRegularExpression& re, QStringView subject, qsizetype offset = 0) {
        return re.matchView(subject, offset, QRegularExpression::NormalMatch, options);
    };
    QRegularExpressionMatch nextTime = find(kifTimeRe(), all);   // まだ使っていない最初の消費時間の欄
    QStringView line = all;
    qsizetype iterations = 0;
    while (!line.isEmpty()) {
        if (maxMoves >= 0 && moves.size() >= maxMoves) break;
        if ((++iterations & 0xFF) == 0 && isCanceled(cancel)) break;
        const std::optional<int> digits = startsWithMoveNumber(line);
        if (!digits) break;
        qsizetype i = *digits;
        while (i < line.size() && line.at(i).isSpace()) ++i;
        if (i >= line.size()) break;

        NumberedMove move;
        QStringView rest = line.mid(i).trimmed();
        const qsizetype restStart = rest.data() - all.data();
        // コメントは行末まで（コメントの中の数字を次の手と見ない）
        if (commentAt >= restStart && commentAt < restStart + rest.size()) {
            const qsizetype comment = commentAt - restStart;
            move.comment = rest.mid(comment + 1).trimmed().toString();
            rest = rest.left(comment).trimmed();
        }
        // 消費時間の欄（手の表記の中で最初のもの）。行の先頭から探した欄がこの手より前なら、ここから探し直す
        if (nextTime.hasMatch() && nextTime.capturedStart(0) < restStart) nextTime = find(kifTimeRe(), all, restStart);
        qsizetype timeStart = -1, timeEnd = -1;
        QRegularExpressionMatch time;
        if (nextTime.hasMatch() && nextTime.capturedEnd(0) <= restStart + rest.size()) {
            time = nextTime;
            timeStart = time.capturedStart(0) - restStart;
            timeEnd = time.capturedEnd(0) - restStart;
        } else if (nextTime.hasMatch() && nextTime.capturedStart(0) < restStart + rest.size()) {
            // 欄がコメントの始まりをまたぐ（まれ）。手の表記の中だけで探す
            time = find(kifTimeRe(), rest);
            timeStart = time.capturedStart(0);
            timeEnd = time.capturedEnd(0);
        }
        // 消費時間の欄、なければ次の手の手数で、この手の表記が終わる
        QStringView next;
        if (time.hasMatch()) {
            move.time = timeOf(time);
            next = rest.mid(timeEnd).trimmed();
            rest = rest.left(timeStart).trimmed();
        } else if (const QRegularExpressionMatch number = find(nextMoveNumberRe(), rest); number.hasMatch()) {
            next = rest.mid(number.capturedStart()).trimmed();
            rest = rest.left(number.capturedStart()).trimmed();
        }
        // 消費時間欄がない行では、分岐ありを示す行末の「+」が指し手に残るので取り除く
        move.text = rest.toString();
        move.text.remove(s_branchMark);
        if (!move.text.isEmpty()) moves.append(move);
        line = next;
    }
    return moves;
}

} // namespace KifLexer

// ============================================================
// KIF形式のBOD盤面解析（BodCodec へ委譲）
// ============================================================

namespace KifLexer {

std::optional<Turn> sideToMoveLine(QStringView line)
{
    return BodCodec::sideToMoveLine(line);
}

BodRead readBodPosition(const QStringList& lines, Position& out)
{
    switch (BodCodec::readPosition(lines, out)) {
    case BodCodec::ReadResult::NotFound: return BodRead::NotFound;
    case BodCodec::ReadResult::Read: return BodRead::Read;
    case BodCodec::ReadResult::Unreadable: return BodRead::Unreadable;
    }
    return BodRead::Unreadable;
}

} // namespace KifLexer
