/// @file yaneuraoubookonthefly.cpp
/// @brief ソート済みやねうら王定跡（.db）のオンザフライ検証・二分探索ソースの実装

#include "yaneuraoubookonthefly.h"

#include "cachedontheflybooksource.h"
#include "josekibook.h"
#include "josekibookio.h"
#include "logcategories.h"
#include "yaneuraoubookparser.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace {

using YaneuraouDbParser::ParsedLine;
using YaneuraouDbParser::appendBoundedComment;
using YaneuraouDbParser::classifyLine;
using YaneuraouDbParser::normalizeInlineComment;
using YaneuraouDbParser::parseSfenHeaderLine;
using YaneuraouDbParser::trimmedBytes;
using YaneuraouDbParser::validateLoadFlags;

constexpr int kValidateHeadSfenCount = 2000;
constexpr int kValidateSamplePoints = 16;
constexpr int kMaxOnTheFlyBlockLines = 10'000;
constexpr qint64 kMaxFindSfenScanBytes = 16LL * 1024 * 1024;
constexpr int kMaxOnTheFlyDuplicateBlocks = 64;
constexpr int kMaxOnTheFlyGroups = 64;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

/// offset から改行または EOF までを 1 行読み込む（改行文字は outLine に含めない）
bool readLineAt(QFile &file, qint64 fileSize, qint64 offset, QByteArray &outLine, qint64 &outNextOffset)
{
    outLine.clear();
    outNextOffset = fileSize;
    if (offset < 0 || offset >= fileSize) return false;

    constexpr qint64 kInitialChunk = 512;
    qint64 pos = offset;
    while (pos < fileSize && outLine.size() < JosekiBookLimits::kMaxBookLineBytes) {
        const qint64 remaining = std::min(fileSize - pos, JosekiBookLimits::kMaxBookLineBytes - outLine.size());
        const qint64 toRead = std::min(outLine.isEmpty() ? kInitialChunk : qint64(4096), remaining);
        if (toRead <= 0) break;
        const qsizetype prevSize = outLine.size();
        outLine.resize(prevSize + static_cast<qsizetype>(toRead));
        if (!JosekiRegularFile::readExactAt(file, pos, outLine.data() + prevSize, toRead)) {
            outLine.clear();
            return false;
        }
        for (qsizetype i = prevSize; i < outLine.size(); ++i) {
            const char ch = outLine.at(i);
            if (ch == '\n' || ch == '\r') {
                const qint64 lineEnd = offset + static_cast<qint64>(i);
                outNextOffset = lineEnd + 1;
                if (ch == '\r' && outNextOffset < fileSize) {
                    char nextCh = 0;
                    if (i + 1 < outLine.size()) nextCh = outLine.at(i + 1);
                    else (void)JosekiRegularFile::readExactAt(file, outNextOffset, &nextCh, 1);
                    if (nextCh == '\n') ++outNextOffset;
                }
                outLine.truncate(i);
                return true;
            }
        }
        pos += toRead;
    }
    outNextOffset = pos;
    return true;
}

/// [loOffset, hiOffset) 内で最初に行頭が "sfen " で始まるバイト位置を返す（無ければ -1）
qint64 findFirstSfenLineIn(QFile &file, qint64 fileSize, qint64 loOffset, qint64 hiOffset,
                           const CancelFlag &cancel = {}, bool *outCanceled = nullptr)
{
    const qint64 limit = std::min(hiOffset, fileSize);
    if (loOffset < 0 || loOffset >= limit) return -1;

    constexpr qint64 kChunkBytes = 8192;
    constexpr qint64 kMarkerLen = 5; // "sfen "
    QByteArray buf(static_cast<qsizetype>(kChunkBytes), Qt::Uninitialized);

    qint64 readStart = (loOffset > 0) ? (loOffset - 1) : 0;
    const qint64 scanCeiling = (limit - loOffset > kMaxFindSfenScanBytes) ? (loOffset + kMaxFindSfenScanBytes) : limit;
    const bool checkFileHead = (loOffset == 0);
    bool firstChunk = true;
    int chunkCounter = 0;

    while (readStart < scanCeiling) {
        if ((++chunkCounter & 0x3F) == 0 && isCanceled(cancel)) {
            if (outCanceled) *outCanceled = true;
            return -1;
        }
        const qint64 maxEnd = std::min(fileSize, scanCeiling + kMarkerLen);
        const qint64 toRead = std::min(kChunkBytes, maxEnd - readStart);
        if (toRead < kMarkerLen) break;
        if (!JosekiRegularFile::readExactAt(file, readStart, buf.data(), toRead)) return -1;

        if (firstChunk && checkFileHead) {
            if (std::memcmp(buf.constData(), "sfen ", kMarkerLen) == 0 && 0 < scanCeiling) return 0;
            if (toRead >= 3 + kMarkerLen
                && static_cast<unsigned char>(buf.at(0)) == 0xEFu
                && static_cast<unsigned char>(buf.at(1)) == 0xBBu
                && static_cast<unsigned char>(buf.at(2)) == 0xBFu
                && std::memcmp(buf.constData() + 3, "sfen ", kMarkerLen) == 0
                && 3 < scanCeiling) {
                return 3;
            }
        }

        const qint64 checkEnd = std::min(toRead - kMarkerLen, scanCeiling - 1 - readStart);
        for (qint64 i = 1; i <= checkEnd; ++i) {
            const char prev = buf.at(i - 1);
            if ((prev == '\n' || prev == '\r')
                && std::memcmp(buf.constData() + i, "sfen ", kMarkerLen) == 0) {
                return readStart + i;
            }
        }

        firstChunk = false;
        if (readStart + toRead >= maxEnd || toRead <= kMarkerLen) break;
        readStart += (toRead - kMarkerLen);
    }
    return -1;
}

bool hasYaneuraouHeaderInHead(QFile &file, qint64 fileSize)
{
    qint64 cursor = 0;
    QByteArray line;
    for (int lineNo = 0; lineNo < 64 && cursor < fileSize; ++lineNo) {
        qint64 nextPos = fileSize;
        if (!readLineAt(file, fileSize, cursor, line, nextPos)) break;
        cursor = nextPos;
        QByteArrayView view(line);
        if (lineNo == 0 && view.startsWith("\xEF\xBB\xBF")) view = view.sliced(3);
        const QByteArrayView trimmed = trimmedBytes(view);
        if (trimmed.isEmpty()) continue;
        const ParsedLine parsed = classifyLine(trimmed);
        if (parsed.kind == ParsedLine::Kind::Header) return true;
        if (parsed.kind == ParsedLine::Kind::Comment) continue;
        break;
    }
    return false;
}

bool verifySortedDbOnTheFly(QFile &file, qint64 fileSize, const QString &filePath, const CancelFlag &cancel,
                            bool &hasAnySfen, bool &canceled, bool *outNotSorted, QString &errorMessage)
{
    hasAnySfen = false;
    if (!hasYaneuraouHeaderInHead(file, fileSize)) {
        errorMessage = validateLoadFlags(filePath, false, false, false, false);
        return false;
    }

    const auto failNotSorted = [&]() {
        if (outNotSorted) *outNotSorted = true;
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "巨大な定跡ファイルをオンザフライで開くには、局面（sfen行）が昇順に並んでいる必要があります。\n"
            "ファイル: %1")).arg(filePath);
        return false;
    };

    QByteArray prevKey;
    QByteArray currKey;
    int currPly = 1;
    QByteArray line;
    qint64 sfenCursor = 0;
    int checked = 0;

    while (checked < kValidateHeadSfenCount && sfenCursor < fileSize) {
        if ((checked & 0xFF) == 0 && isCanceled(cancel)) {
            canceled = true;
            return false;
        }
        const qint64 sfenPos = findFirstSfenLineIn(file, fileSize, sfenCursor, fileSize, cancel, &canceled);
        if (canceled) return false;
        if (sfenPos < 0) break;
        qint64 nextPos = fileSize;
        if (!readLineAt(file, fileSize, sfenPos, line, nextPos)) break;
        sfenCursor = nextPos;
        if (!parseSfenHeaderLine(line, currKey, currPly)) continue;

        hasAnySfen = true;
        if (!prevKey.isEmpty() && currKey < prevKey) return failNotSorted();
        prevKey = currKey;
        ++checked;
    }

    if (hasAnySfen && sfenCursor < fileSize) {
        QByteArray samplePrev = prevKey;
        const qint64 span = fileSize - sfenCursor;
        const qint64 denom = kValidateSamplePoints + 1;
        for (int s = 1; s <= kValidateSamplePoints; ++s) {
            if (isCanceled(cancel)) {
                canceled = true;
                return false;
            }
            const qint64 probeOffset = sfenCursor + (span / denom) * s + ((span % denom) * s) / denom;
            const qint64 sfenPos = findFirstSfenLineIn(file, fileSize, probeOffset, fileSize, cancel, &canceled);
            if (canceled) return false;
            if (sfenPos < 0) break;
            qint64 nextPos = fileSize;
            if (!readLineAt(file, fileSize, sfenPos, line, nextPos)) break;
            if (!parseSfenHeaderLine(line, currKey, currPly)) continue;
            if (currKey < samplePrev) return failNotSorted();
            samplePrev = currKey;
        }
    }
    return true;
}

struct DbPlyGroup {
    int ply = 1;
    QList<JosekiMove> moves;
};

struct DbCachedPosition {
    QList<DbPlyGroup> groups;
};

class YaneuraouDbOnTheFlyBookSource final : public CachedOnTheFlyBookSource<std::string, DbCachedPosition>
{
public:
    YaneuraouDbOnTheFlyBookSource(std::unique_ptr<QFile> file, qint64 fileSize, bool hasAnySfen)
        : CachedOnTheFlyBookSource(std::move(file))
        , m_fileSize(fileSize)
        , m_hasAnySfen(hasAnySfen)
    {
    }

    bool isEmpty() const override { return !m_hasAnySfen; }
    std::optional<int> positionCount() const override { return std::nullopt; }

    bool contains(const QString &sfen) const override
    {
        return !lookup(JosekiBook::positionKeyOf(sfen)).groups.isEmpty();
    }

    QString registeredSfen(const QString &sfen) const override
    {
        const QByteArray key = JosekiBook::positionKeyOf(sfen);
        const DbCachedPosition pos = lookup(key);
        if (pos.groups.isEmpty()) return QString();
        int resolvedPly = pos.groups.constFirst().ply;
        (void)resolveGroup(pos, JosekiBook::plyOf(sfen), &resolvedPly);
        return QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
    }

    QList<int> registeredPlies(const QString &sfen) const override
    {
        const DbCachedPosition pos = lookup(JosekiBook::positionKeyOf(sfen));
        QList<int> plies;
        plies.reserve(pos.groups.size());
        for (const DbPlyGroup &group : pos.groups) plies.append(group.ply);
        return plies;
    }

    QList<JosekiMove> movesAt(const QString &sfen) const override
    {
        const DbCachedPosition pos = lookup(JosekiBook::positionKeyOf(sfen));
        const DbPlyGroup *group = resolveGroup(pos, JosekiBook::plyOf(sfen));
        return group ? group->moves : QList<JosekiMove>{};
    }

    QList<JosekiMove> movesAt(const Position &position) const override
    {
        const DbCachedPosition pos = lookup(JosekiBook::positionKeyOf(position));
        const DbPlyGroup *group = resolveGroup(pos, position.moveNumber());
        return group ? group->moves : QList<JosekiMove>{};
    }

    JosekiPositionLookup lookupPosition(const QString &sfen) const override
    {
        JosekiPositionLookup result;
        const QByteArray key = JosekiBook::positionKeyOf(sfen);
        const DbCachedPosition pos = lookup(key);
        if (pos.groups.isEmpty()) return result;

        result.found = true;
        int resolvedPly = pos.groups.constFirst().ply;
        const DbPlyGroup *group = resolveGroup(pos, JosekiBook::plyOf(sfen), &resolvedPly);
        result.registeredSfen = QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
        result.registeredPlies.reserve(pos.groups.size());
        for (const DbPlyGroup &g : pos.groups) result.registeredPlies.append(g.ply);
        if (group) result.moves = group->moves;
        return result;
    }

private:
    static const DbPlyGroup *resolveGroup(const DbCachedPosition &pos, std::optional<int> ply, int *outPly = nullptr)
    {
        if (pos.groups.isEmpty()) return nullptr;
        if (ply) {
            for (const DbPlyGroup &group : pos.groups) {
                if (group.ply == *ply) {
                    if (outPly) *outPly = group.ply;
                    return &group;
                }
            }
        }
        if (outPly) *outPly = pos.groups.constFirst().ply;
        return &pos.groups.constFirst();
    }

    DbCachedPosition lookup(const QByteArray &targetKey) const
    {
        if (!m_hasAnySfen || targetKey.isEmpty()) return {};
        return lookupCached(std::string(targetKey.constData(), static_cast<size_t>(targetKey.size())));
    }

    qint64 readBlockAt(QFile &file, qint64 sfenOffset, QByteArray &outKey, int &outPly,
                       QList<JosekiMove> &outMoves) const
    {
        outKey.clear();
        outPly = 1;
        outMoves.clear();

        QByteArray line;
        qint64 nextPos = m_fileSize;
        if (!readLineAt(file, m_fileSize, sfenOffset, line, nextPos)) return m_fileSize;
        if (!parseSfenHeaderLine(line, outKey, outPly)) return nextPos;

        QSet<QString> seenMoves;
        bool attachComment = false;
        qint64 cursor = nextPos;
        int lineCount = 0;

        while (cursor < m_fileSize && lineCount < kMaxOnTheFlyBlockLines) {
            const qint64 lineStart = cursor;
            if (!readLineAt(file, m_fileSize, cursor, line, nextPos)) break;
            cursor = nextPos;
            ++lineCount;

            const QByteArrayView trimmed = trimmedBytes(line);
            if (trimmed.isEmpty()) continue;

            const ParsedLine parsed = classifyLine(trimmed);
            switch (parsed.kind) {
            case ParsedLine::Kind::Sfen:
                return lineStart;
            case ParsedLine::Kind::Header:
                break;
            case ParsedLine::Kind::Comment:
                if (attachComment && !outMoves.isEmpty()) {
                    appendBoundedComment(outMoves.last().comment, parsed.payload);
                }
                break;
            case ParsedLine::Kind::InvalidMove:
                attachComment = false;
                break;
            case ParsedLine::Kind::Move: {
                if (outMoves.size() >= JosekiBookLimits::kMaxMovesPerPositionOnTheFly) {
                    attachComment = false;
                    break;
                }
                const QString moveStr = QString::fromUtf8(parsed.move);
                attachComment = !seenMoves.contains(moveStr);
                if (!attachComment) break;
                seenMoves.insert(moveStr);

                JosekiMove move;
                move.move = moveStr;
                if (!parsed.safeNextMove.isEmpty()) move.nextMove = QString::fromUtf8(parsed.safeNextMove);
                move.value = parsed.value;
                move.depth = parsed.depth;
                move.frequency = parsed.frequency;
                if (!parsed.inlineComment.isEmpty()) move.comment = normalizeInlineComment(parsed.inlineComment);
                outMoves.append(std::move(move));
                break;
            }
            }
        }

        return cursor;
    }

    qint64 findFirstBlockOffset(QFile &file, const QByteArray &targetKey) const
    {
        qint64 lo = 0;
        qint64 hi = m_fileSize;
        qint64 bestPos = -1;
        QByteArray line;
        QByteArray midKey;
        int midPly = 1;

        while (lo < hi) {
            const qint64 mid = lo + (hi - lo) / 2;
            const qint64 sfenPos = findFirstSfenLineIn(file, m_fileSize, mid, hi);
            if (sfenPos < 0) {
                hi = mid;
                continue;
            }
            qint64 nextLinePos = m_fileSize;
            if (!readLineAt(file, m_fileSize, sfenPos, line, nextLinePos)
                || !parseSfenHeaderLine(line, midKey, midPly)) {
                hi = mid;
                continue;
            }
            if (midKey < targetKey) {
                lo = nextLinePos;
            } else {
                bestPos = sfenPos;
                hi = mid;
            }
        }
        return bestPos;
    }

    DbCachedPosition loadEntryLocked(QFile &file, const std::string &cacheKey) const override
    {
        const QByteArray targetKey(cacheKey.data(), static_cast<qsizetype>(cacheKey.size()));
        const qint64 bestPos = findFirstBlockOffset(file, targetKey);
        if (bestPos < 0) return {};

        DbCachedPosition found;
        qint64 cursor = bestPos;
        QByteArray blockKey;
        int blockPly = 1;
        QHash<int, qsizetype> groupByPly;
        QList<QSet<QString>> groupMoveSets;
        int blocksRead = 0;

        while (cursor < m_fileSize && blocksRead < kMaxOnTheFlyDuplicateBlocks) {
            QList<JosekiMove> blockMoves;
            const qint64 nextSfen = readBlockAt(file, cursor, blockKey, blockPly, blockMoves);
            if (blockKey != targetKey) break;
            ++blocksRead;
            if (!blockMoves.isEmpty()) {
                const auto it = groupByPly.constFind(blockPly);
                if (it == groupByPly.constEnd()) {
                    if (found.groups.size() < kMaxOnTheFlyGroups) {
                        QSet<QString> moveSet;
                        moveSet.reserve(blockMoves.size());
                        for (const JosekiMove &m : std::as_const(blockMoves)) moveSet.insert(m.move);
                        groupByPly.insert(blockPly, found.groups.size());
                        found.groups.append(DbPlyGroup{blockPly, std::move(blockMoves)});
                        groupMoveSets.append(std::move(moveSet));
                    }
                } else {
                    DbPlyGroup &existing = found.groups[*it];
                    QSet<QString> &existingSet = groupMoveSets[*it];
                    for (const JosekiMove &m : std::as_const(blockMoves)) {
                        if (existing.moves.size() >= JosekiBookLimits::kMaxMovesPerPositionOnTheFly) break;
                        if (existingSet.contains(m.move)) continue;
                        existingSet.insert(m.move);
                        existing.moves.append(m);
                    }
                }
            }
            if (nextSfen <= cursor) break;
            cursor = nextSfen;
        }
        return found;
    }

    qint64 m_fileSize = 0;
    bool m_hasAnySfen = false;
};

} // namespace

namespace YaneuraouDbOnTheFly {

JosekiLoadResult open(const QString &filePath, const CancelFlag &cancel, bool *outNotSorted)
{
    if (outNotSorted) *outNotSorted = false;
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    auto file = std::make_unique<QFile>();
    qint64 fileSize = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, 0, *file, fileSize, &result.errorMessage)) {
        return result;
    }

    bool hasAnySfen = false;
    if (!verifySortedDbOnTheFly(*file, fileSize, filePath, cancel, hasAnySfen, result.canceled,
                                outNotSorted, result.errorMessage)) {
        return result;
    }

    result.readOnlySource = std::make_shared<YaneuraouDbOnTheFlyBookSource>(std::move(file), fileSize, hasAnySfen);
    result.success = true;
    qCInfo(lcKifu) << "Opened YaneuraOu .db on-the-fly:" << filePath;
    return result;
}

} // namespace YaneuraouDbOnTheFly
