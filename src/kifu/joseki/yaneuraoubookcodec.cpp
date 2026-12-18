/// @file yaneuraoubookcodec.cpp
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）の全件読み込み・保存・オンザフライ窓口の実装

#include "yaneuraoubookcodec.h"

#include "josekibookio.h"
#include "kifutextdecoder.h"
#include "logcategories.h"
#include "yaneuraoubookonthefly.h"
#include "yaneuraoubookparser.h"

#include <QByteArrayView>
#include <QFile>
#include <QSet>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <utility>

namespace {

using YaneuraouDbParser::ParsedLine;
using YaneuraouDbParser::classifyLine;
using YaneuraouDbParser::decodeUtf8Bounded;
using YaneuraouDbParser::normalizeInlineComment;
using YaneuraouDbParser::parseSfenHeaderBody;
using YaneuraouDbParser::trimmedBytes;
using YaneuraouDbParser::validateLoadFlags;

/// ファイルをチャンク読み込みしながらトリム済み非空行を逐次コールバックへ渡す
template <typename OnLine>
bool streamFileLines(QFile &file, const QString &filePath, const CancelFlag &cancel, OnLine &&onLine,
                     bool &outCanceled, QString &outError)
{
    qint64 lineNumber = 0;
    qint64 totalBytesRead = 0;
    QByteArray readBuf(static_cast<qsizetype>(JosekiBookLimits::kReadChunkBytes), Qt::Uninitialized);
    QByteArray carry;
    carry.reserve(1024);

    const auto dispatch = [&](QByteArrayView view) -> bool {
        ++lineNumber;
        if (lineNumber == 1 && view.startsWith("\xEF\xBB\xBF")) view = view.sliced(3);
        const QByteArrayView line = trimmedBytes(view);
        if (line.isEmpty()) return true;
        return onLine(line, lineNumber);
    };

    while (!file.atEnd()) {
        if (isCanceled(cancel)) {
            outCanceled = true;
            return false;
        }
        const qint64 n = file.read(readBuf.data(), readBuf.size());
        if (n <= 0) break;
        totalBytesRead += n;
        if (totalBytesRead > JosekiBookLimits::kMaxBookBytes) {
            outError = QStringLiteral("Joseki book exceeds %1 MB: %2")
                           .arg(JosekiBookLimits::kMaxBookBytes / (1024 * 1024))
                           .arg(filePath);
            return false;
        }
        qsizetype pos = 0;
        const char *data = readBuf.constData();
        while (pos < n) {
            if ((lineNumber & 0xFFF) == 0 && isCanceled(cancel)) {
                outCanceled = true;
                return false;
            }
            const auto *nl = static_cast<const char *>(std::memchr(data + pos, '\n', static_cast<std::size_t>(n - pos)));
            const qsizetype end = nl ? static_cast<qsizetype>(nl - data) : static_cast<qsizetype>(n);
            const qsizetype segLen = end - pos;
            if (carry.size() + segLen > JosekiBookLimits::kMaxBookLineBytes) {
                outError = QStringLiteral("Joseki book line exceeds %1 KB: %2")
                               .arg(JosekiBookLimits::kMaxBookLineBytes / 1024)
                               .arg(filePath);
                return false;
            }
            if (!nl) {
                carry.append(data + pos, segLen);
                break;
            }
            const bool ok = carry.isEmpty()
                ? dispatch(QByteArrayView(data + pos, segLen))
                : [&]() {
                      carry.append(data + pos, segLen);
                      const bool res = dispatch(carry);
                      carry.resize(0);
                      return res;
                  }();
            if (!ok) return false;
            pos = end + 1;
        }
    }
    return carry.isEmpty() || dispatch(carry);
}

} // namespace

// ============================================================
// YaneuraouBookCodec
// ============================================================

struct YaneuraouBookCodec::Loader {
    explicit Loader(JosekiBook &target) : builder(target) {}

    JosekiBook::Builder builder;
    QByteArray currentKey;
    int currentPly = 1;
    bool hasCurrent = false;
    JosekiBook::MoveList pending;
    QSet<quint32> pendingMoves;
    bool attachComment = false;
    bool hasValidHeader = false;
    bool hasSfenLine = false;
    bool hasMoveLine = false;
    bool hasContentLine = false;
    int invalidLineCount = 0;
    qint64 sfenCount = 0;
    qint64 moveCount = 0;
    bool limitExceeded = false;

    void flush()
    {
        if (pending.isEmpty()) return;
        builder.addPosition(currentKey, currentPly, std::move(pending),
                            JosekiBook::Builder::DuplicatePolicy::GroupByPly, std::move(pendingMoves));
        pending.clear();
        pendingMoves.clear();
    }

    void processLine(QByteArrayView line, qint64 lineNumber)
    {
        if (limitExceeded) return;
        const ParsedLine parsed = classifyLine(line);
        switch (parsed.kind) {
        case ParsedLine::Kind::Header:
            hasValidHeader = true;
            return;
        case ParsedLine::Kind::Comment:
            if (attachComment && !pending.isEmpty()) {
                builder.appendCommentLine(pending.last().comment,
                                          decodeUtf8Bounded(parsed.payload, JosekiBookLimits::kMaxCommentChars));
            }
            return;
        case ParsedLine::Kind::Sfen:
            hasContentLine = true;
            flush();
            if (++sfenCount > JosekiBookLimits::kMaxBookPositions) {
                limitExceeded = true;
                return;
            }
            if (!parseSfenHeaderBody(parsed.payload, currentKey, currentPly)) {
                hasCurrent = false;
                attachComment = false;
                ++invalidLineCount;
                return;
            }
            hasCurrent = true;
            attachComment = false;
            hasSfenLine = true;
            return;
        case ParsedLine::Kind::InvalidMove:
            hasContentLine = true;
            if (!hasCurrent) return;
            ++invalidLineCount;
            attachComment = false;
            if (parsed.fieldCount < 5) {
                qCWarning(lcKifu) << "Invalid line format at line" << lineNumber
                                  << ": expected 5+ fields, got" << parsed.fieldCount;
            } else {
                qCWarning(lcKifu) << "Invalid move format at line" << lineNumber;
            }
            return;
        case ParsedLine::Kind::Move: {
            hasContentLine = true;
            if (!hasCurrent) return;
            hasMoveLine = true;
            const quint32 code = builder.encodeMoveBytes(parsed.move);
            attachComment = !pendingMoves.contains(code);
            if (!attachComment) return;
            if (++moveCount > JosekiBookLimits::kMaxBookMoves) {
                limitExceeded = true;
                return;
            }
            pendingMoves.insert(code);

            JosekiBook::StoredMove move;
            move.move = code;
            move.next = builder.encodeMoveBytes(parsed.safeNextMove.isEmpty() ? QByteArrayView("none")
                                                                              : parsed.safeNextMove);
            move.value = parsed.value;
            move.depth = parsed.depth;
            move.frequency = parsed.frequency;
            if (!parsed.inlineComment.isEmpty()) {
                move.comment = builder.storeComment(normalizeInlineComment(parsed.inlineComment));
            }
            pending.append(move);
            return;
        }
        }
    }

    void finish()
    {
        flush();
        builder.finish();
    }
};

JosekiLoadResult YaneuraouBookCodec::openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                                    bool *outNotSorted)
{
    return YaneuraouDbOnTheFly::open(filePath, cancel, outNotSorted);
}

JosekiLoadResult YaneuraouBookCodec::load(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QFile file;
    qint64 fileSize = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, JosekiBookLimits::kMaxBookBytes, file, fileSize,
                                         &result.errorMessage)) {
        return result;
    }

    Loader loader(result.book);
    if (fileSize > 0) {
        loader.builder.reservePositions(static_cast<qsizetype>(
            std::min<qint64>(fileSize / 120 + 16, JosekiBookLimits::kMaxBookPositions)));
    }

    const bool ok = streamFileLines(
        file, filePath, cancel,
        [&](QByteArrayView line, qint64 lineNumber) -> bool {
            loader.processLine(line, lineNumber);
            if (loader.limitExceeded) {
                result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
                return false;
            }
            return true;
        },
        result.canceled, result.errorMessage);
    if (!ok) {
        result.book.clear();
        return result;
    }

    loader.finish();
    result.errorMessage = validateLoadFlags(filePath, loader.hasValidHeader, loader.hasSfenLine,
                                            loader.hasMoveLine, loader.hasContentLine);
    if (!result.errorMessage.isEmpty()) {
        result.book.clear();
        return result;
    }

    result.success = true;
    qCInfo(lcKifu) << "Parsed" << result.book.positionCount() << "positions from" << filePath;
    if (loader.invalidLineCount > 0) qCWarning(lcKifu) << loader.invalidLineCount << "lines had invalid format";
    return result;
}

JosekiSaveResult YaneuraouBookCodec::save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    JosekiSaveResult result;
    ChunkedSaveFileWriter writer(filePath, cancel);
    if (!writer.open(QIODevice::WriteOnly | QIODevice::Text)) {
        result.canceled = writer.isCanceled();
        result.errorMessage = writer.errorMessage();
        return result;
    }

    QByteArray &out = writer.buffer();
    out += "#YANEURAOU-DB2016 1.00\n";
    int savedCount = 0;

    const auto appendInt = [](QByteArray &buf, int v) {
        char tmp[16];
        const auto [ptr, ec] = std::to_chars(tmp, tmp + sizeof(tmp), v);
        if (ec == std::errc()) buf.append(tmp, static_cast<qsizetype>(ptr - tmp));
    };

    const auto appendGroup = [&](const QByteArray &key, int ply, const JosekiBook::MoveList &moves) {
        out.append("sfen ", 5);
        out.append(key);
        out.append(' ');
        appendInt(out, ply);
        out.append('\n');
        ++savedCount;
        for (const JosekiBook::StoredMove &packed : moves) {
            book.appendMoveText(out, packed.move);
            out.append(' ');
            book.appendMoveText(out, packed.next);
            out.append(' ');
            appendInt(out, packed.value);
            out.append(' ');
            appendInt(out, packed.depth);
            out.append(' ');
            appendInt(out, packed.frequency);
            out.append('\n');
            if (packed.comment != 0) {
                const QString comment = KifuTextDecoder::sanitizeSingleLine(book.commentAt(packed.comment));
                if (!comment.isEmpty()) {
                    out.append('#');
                    out.append(comment.toUtf8());
                    out.append('\n');
                }
            }
        }
    };

    bool writeOk = true;
    book.forEachPositionSorted([&](const QByteArray &key, const JosekiBook::PositionRecord &entries) -> bool {
        appendGroup(key, entries.ply, entries.moves);
        for (const JosekiBook::PlyEntry &extra : entries.extra) appendGroup(key, extra.ply, extra.moves);
        if (!writer.flushIfNeeded()) {
            writeOk = false;
            return false;
        }
        return true;
    });

    if (!writeOk || !writer.commit()) {
        result.canceled = writer.isCanceled();
        result.errorMessage = writer.errorMessage();
        return result;
    }

    result.success = true;
    result.savedCount = savedCount;
    return result;
}
