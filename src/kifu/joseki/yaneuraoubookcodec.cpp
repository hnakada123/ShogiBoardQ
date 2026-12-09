/// @file yaneuraoubookcodec.cpp
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）のバイト列読み込み・保存コーデックの実装

#include "yaneuraoubookcodec.h"

#include "aperybookcodec.h"
#include "boundedcache.h"
#include "kifutextdecoder.h"
#include "logcategories.h"
#include "sfenutils.h"
#include "shogiguibookcodec.h"
#include "usimove.h"
#include "usiposition.h"
#include "yaneuraoubinbookcodec.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace {

constexpr qint64 kMaxBookBytes = 512LL * 1024 * 1024;
constexpr qint64 kMaxBookLineBytes = 1024LL * 1024;
constexpr qint64 kMaxBookPositions = 4'000'000;
constexpr qint64 kMaxBookMoves = 16'000'000;
constexpr std::size_t kOnTheFlyCacheCapacity = 1024;
constexpr int kValidateHeadSfenCount = 2000;
constexpr int kValidateSamplePoints = 16;
constexpr int kMaxOnTheFlyBlockLines = 10'000;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

QByteArrayView trimmedBytes(QByteArrayView view)
{
    qsizetype begin = 0;
    qsizetype end = view.size();
    while (begin < end && isAsciiSpace(view.at(begin))) ++begin;
    while (end > begin && isAsciiSpace(view.at(end - 1))) --end;
    return view.sliced(begin, end - begin);
}

bool containsCaseInsensitive(QByteArrayView haystack, QByteArrayView needle)
{
    if (needle.isEmpty() || haystack.size() < needle.size()) return false;
    const auto upper = [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; };
    for (qsizetype i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (qsizetype j = 0; j < needle.size(); ++j) {
            if (upper(haystack.at(i + j)) != upper(needle.at(j))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

qint32 parseInt32OrZero(QByteArrayView token)
{
    qint32 value = 0;
    const char *first = token.data();
    const char *last = first + token.size();
    const auto res = std::from_chars(first, last, value);
    return (res.ec == std::errc() && res.ptr == last) ? value : 0;
}

/// 空白区切りで先頭 5 フィールドと残り（6 フィールド目以降）を切り出す
int splitMoveFields(QByteArrayView line, std::array<QByteArrayView, 5> &fields, QByteArrayView &rest)
{
    int count = 0;
    qsizetype i = 0;
    const qsizetype n = line.size();
    while (i < n && count < 5) {
        while (i < n && line.at(i) == ' ') ++i;
        if (i >= n) break;
        const qsizetype start = i;
        while (i < n && line.at(i) != ' ') ++i;
        fields[static_cast<size_t>(count++)] = line.sliced(start, i - start);
    }
    while (i < n && line.at(i) == ' ') ++i;
    rest = (i < n) ? line.sliced(i) : QByteArrayView{};
    return count;
}

QString normalizeInlineComment(QByteArrayView rest)
{
    QByteArray joined;
    joined.reserve(rest.size());
    qsizetype i = 0;
    while (i < rest.size()) {
        while (i < rest.size() && rest.at(i) == ' ') ++i;
        if (i >= rest.size()) break;
        const qsizetype start = i;
        while (i < rest.size() && rest.at(i) != ' ') ++i;
        if (!joined.isEmpty()) joined += ' ';
        joined.append(rest.data() + start, i - start);
    }
    return QString::fromUtf8(joined);
}

bool isValidUsiMoveBytes(QByteArrayView token)
{
    return UsiMove::parse(QString::fromUtf8(token)).has_value();
}

QString validateLoadFlags(const QString &filePath, bool hasValidHeader, bool hasSfenLine, bool hasMoveLine,
                          bool hasContentLine)
{
    if (!hasValidHeader) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王定跡フォーマット(YANEURAOU-DB2016)ではありません。\n"
            "ヘッダー行（#YANEURAOU-DB2016 等）が見つかりませんでした。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    if (!hasSfenLine && hasContentLine) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "定跡ファイルにSFEN行が見つかりませんでした。\n\n"
            "やねうら王定跡フォーマットでは「sfen 」で始まる局面行が必要です。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    if (hasSfenLine && !hasMoveLine) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "定跡ファイルに有効な指し手行が見つかりませんでした。\n\n"
            "やねうら王定跡フォーマットでは指し手行に少なくとも5つのフィールド\n"
            "（指し手 予想応手 評価値 深さ 出現頻度）が必要です。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    return {};
}

// ============================================================
// ソート済み .db オンザフライ二分探索ヘルパ
// ============================================================

std::optional<int> parseSfenPly(const QString &sfen)
{
    const QString field = UsiPosition::sfenOf(sfen).section(QLatin1Char(' '), 3, 3, QString::SectionSkipEmpty);
    bool ok = false;
    const int ply = field.toInt(&ok);
    if (!ok || ply < 1) return std::nullopt;
    return ply;
}

/// offset から改行または EOF までを 1 行読み込む（改行文字は outLine に含めない）
bool readLineAt(QFile &file, qint64 fileSize, qint64 offset, QByteArray &outLine, qint64 &outNextOffset)
{
    outLine.clear();
    outNextOffset = fileSize;
    if (offset < 0 || offset >= fileSize) return false;

    constexpr qint64 kInitialChunk = 512;
    qint64 pos = offset;
    while (pos < fileSize && outLine.size() < kMaxBookLineBytes) {
        const qint64 remaining = std::min(fileSize - pos, kMaxBookLineBytes - outLine.size());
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
                    if (i + 1 < outLine.size()) {
                        nextCh = outLine.at(i + 1);
                    } else {
                        (void)JosekiRegularFile::readExactAt(file, outNextOffset, &nextCh, 1);
                    }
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
qint64 findFirstSfenLineIn(QFile &file, qint64 fileSize, qint64 loOffset, qint64 hiOffset)
{
    const qint64 limit = std::min(hiOffset, fileSize);
    if (loOffset < 0 || loOffset >= limit) return -1;

    constexpr qint64 kChunkBytes = 8192;
    constexpr qint64 kMarkerLen = 5; // "sfen "
    QByteArray buf(static_cast<qsizetype>(kChunkBytes), Qt::Uninitialized);

    qint64 readStart = (loOffset > 0) ? (loOffset - 1) : 0;
    const bool checkFileHead = (loOffset == 0);
    bool firstChunk = true;

    while (readStart < limit) {
        const qint64 maxEnd = std::min(fileSize, limit + kMarkerLen);
        const qint64 toRead = std::min(kChunkBytes, maxEnd - readStart);
        if (toRead < kMarkerLen) break;
        if (!JosekiRegularFile::readExactAt(file, readStart, buf.data(), toRead)) return -1;

        if (firstChunk && checkFileHead) {
            if (std::memcmp(buf.constData(), "sfen ", kMarkerLen) == 0 && 0 < limit) {
                return 0;
            }
            if (toRead >= 3 + kMarkerLen
                && static_cast<unsigned char>(buf.at(0)) == 0xEFu
                && static_cast<unsigned char>(buf.at(1)) == 0xBBu
                && static_cast<unsigned char>(buf.at(2)) == 0xBFu
                && std::memcmp(buf.constData() + 3, "sfen ", kMarkerLen) == 0
                && 3 < limit) {
                return 3;
            }
        }

        const qint64 checkEnd = std::min(toRead - kMarkerLen, limit - 1 - readStart);
        for (qint64 i = 1; i <= checkEnd; ++i) {
            const char prev = buf.at(i - 1);
            if ((prev == '\n' || prev == '\r')
                && std::memcmp(buf.constData() + i, "sfen ", kMarkerLen) == 0) {
                return readStart + i;
            }
        }

        firstChunk = false;
        if (readStart + toRead >= maxEnd || toRead <= kMarkerLen) break;
        // 末尾の改行＋"sfen " が境界をまたがないよう 5 バイト重複して前進する
        readStart += (toRead - kMarkerLen);
    }
    return -1;
}

bool parseSfenHeaderLine(QByteArrayView line, QByteArray &outKey, int &outPly)
{
    const QByteArrayView trimmed = trimmedBytes(line);
    if (!trimmed.startsWith("sfen ")) return false;
    const QString sfen = QString::fromUtf8(trimmedBytes(trimmed.sliced(5)));
    outKey = SfenUtils::normalizeSfenKey(sfen).toUtf8();
    outPly = parseSfenPly(sfen).value_or(1);
    return !outKey.isEmpty();
}

class YaneuraouDbOnTheFlyBookSource final : public JosekiBookSource
{
public:
    YaneuraouDbOnTheFlyBookSource(std::unique_ptr<QFile> file, qint64 fileSize, bool hasAnySfen)
        : m_file(std::move(file))
        , m_fileSize(fileSize)
        , m_hasAnySfen(hasAnySfen)
        , m_cache(kOnTheFlyCacheCapacity)
    {
    }

    bool isEmpty() const override { return !m_hasAnySfen; }
    std::optional<int> positionCount() const override { return std::nullopt; }

    bool contains(const QString &sfen) const override
    {
        return !lookup(sfenKeyOf(sfen)).groups.isEmpty();
    }

    QString registeredSfen(const QString &sfen) const override
    {
        const QByteArray key = sfenKeyOf(sfen);
        const CachedPosition pos = lookup(key);
        if (pos.groups.isEmpty()) return QString();
        int resolvedPly = pos.groups.constFirst().ply;
        (void)resolveGroup(pos, parseSfenPly(sfen), &resolvedPly);
        return QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
    }

    QList<int> registeredPlies(const QString &sfen) const override
    {
        const CachedPosition pos = lookup(sfenKeyOf(sfen));
        QList<int> plies;
        plies.reserve(pos.groups.size());
        for (const PlyGroup &group : pos.groups) plies.append(group.ply);
        return plies;
    }

    QList<JosekiMove> movesAt(const QString &sfen) const override
    {
        const CachedPosition pos = lookup(sfenKeyOf(sfen));
        const PlyGroup *group = resolveGroup(pos, parseSfenPly(sfen));
        return group ? group->moves : QList<JosekiMove>{};
    }

    QList<JosekiMove> movesAt(const Position &position) const override
    {
        const CachedPosition pos = lookup(position.positionKey().toUtf8());
        const PlyGroup *group = resolveGroup(pos, position.moveNumber());
        return group ? group->moves : QList<JosekiMove>{};
    }

private:
    struct PlyGroup {
        int ply = 1;
        QList<JosekiMove> moves;
    };
    struct CachedPosition {
        QList<PlyGroup> groups;
    };

    static QByteArray sfenKeyOf(const QString &sfen)
    {
        return SfenUtils::normalizeSfenKey(sfen).toUtf8();
    }

    static const PlyGroup *resolveGroup(const CachedPosition &pos, std::optional<int> ply, int *outPly = nullptr)
    {
        if (pos.groups.isEmpty()) return nullptr;
        if (ply) {
            for (const PlyGroup &group : pos.groups) {
                if (group.ply == *ply) {
                    if (outPly) *outPly = group.ply;
                    return &group;
                }
            }
        }
        if (outPly) *outPly = pos.groups.constFirst().ply;
        return &pos.groups.constFirst();
    }

    /// sfenOffset の sfen ブロック 1 つを読み込み、次の sfen 行の位置（無ければ m_fileSize）を返す
    qint64 readBlockAt(qint64 sfenOffset, QByteArray &outKey, int &outPly, QList<JosekiMove> &outMoves) const
    {
        outKey.clear();
        outPly = 1;
        outMoves.clear();

        QByteArray line;
        qint64 nextPos = m_fileSize;
        if (!readLineAt(*m_file, m_fileSize, sfenOffset, line, nextPos)) return m_fileSize;
        if (!parseSfenHeaderLine(line, outKey, outPly)) return nextPos;

        QSet<QString> seenMoves;
        bool attachComment = false;
        qint64 cursor = nextPos;
        int lineCount = 0;

        while (cursor < m_fileSize && lineCount < kMaxOnTheFlyBlockLines) {
            const qint64 lineStart = cursor;
            if (!readLineAt(*m_file, m_fileSize, cursor, line, nextPos)) break;
            cursor = nextPos;
            ++lineCount;

            const QByteArrayView trimmed = trimmedBytes(line);
            if (trimmed.isEmpty()) continue;
            if (trimmed.startsWith("sfen ")) {
                return lineStart;
            }
            if (trimmed.at(0) == '#') {
                if (containsCaseInsensitive(trimmed, "YANEURAOU")) continue;
                if (attachComment && !outMoves.isEmpty()) {
                    const QString extra = QString::fromUtf8(trimmed.sliced(1));
                    if (!extra.isEmpty()) {
                        QString &comment = outMoves.last().comment;
                        if (comment.isEmpty()) comment = extra;
                        else comment += QLatin1Char(' ') + extra;
                    }
                }
                continue;
            }

            std::array<QByteArrayView, 5> fields;
            QByteArrayView rest;
            if (splitMoveFields(trimmed, fields, rest) < 5) continue;

            const QString moveStr = QString::fromUtf8(fields[0]);
            attachComment = !seenMoves.contains(moveStr);
            if (!attachComment) continue;
            seenMoves.insert(moveStr);

            JosekiMove move;
            move.move = moveStr;
            if (!fields[1].isEmpty() && fields[1] != "none") {
                move.nextMove = QString::fromUtf8(fields[1]);
            }
            move.value = parseInt32OrZero(fields[2]);
            move.depth = parseInt32OrZero(fields[3]);
            move.frequency = parseInt32OrZero(fields[4]);
            if (!rest.isEmpty()) move.comment = normalizeInlineComment(rest);
            outMoves.append(std::move(move));
        }

        return cursor;
    }

    CachedPosition lookup(const QByteArray &targetKey) const
    {
        if (!m_hasAnySfen || !m_file || targetKey.isEmpty()) return {};

        const std::string cacheKey(targetKey.constData(), static_cast<size_t>(targetKey.size()));
        QMutexLocker locker(&m_mutex);
        if (const CachedPosition *cached = m_cache.find(cacheKey)) {
            return *cached;
        }

        // lower_bound 二分探索（key >= targetKey となる最初の "sfen " 行の先頭オフセットを求める）
        qint64 lo = 0;
        qint64 hi = m_fileSize;
        qint64 bestPos = -1;
        QByteArray line;
        QByteArray midKey;
        int midPly = 1;

        while (lo < hi) {
            const qint64 mid = lo + (hi - lo) / 2;
            const qint64 sfenPos = findFirstSfenLineIn(*m_file, m_fileSize, mid, hi);
            if (sfenPos < 0) {
                hi = mid;
                continue;
            }
            qint64 nextLinePos = m_fileSize;
            if (!readLineAt(*m_file, m_fileSize, sfenPos, line, nextLinePos)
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

        CachedPosition found;
        if (bestPos >= 0) {
            qint64 cursor = bestPos;
            QByteArray blockKey;
            int blockPly = 1;
            QList<JosekiMove> blockMoves;
            QHash<int, qsizetype> groupByPly;

            while (cursor < m_fileSize) {
                const qint64 nextSfen = readBlockAt(cursor, blockKey, blockPly, blockMoves);
                if (blockKey != targetKey) break;
                if (!blockMoves.isEmpty()) {
                    const auto it = groupByPly.constFind(blockPly);
                    if (it == groupByPly.constEnd()) {
                        groupByPly.insert(blockPly, found.groups.size());
                        found.groups.append(PlyGroup{blockPly, std::move(blockMoves)});
                    } else {
                        PlyGroup &existing = found.groups[*it];
                        QSet<QString> existingSet;
                        for (const JosekiMove &m : std::as_const(existing.moves)) existingSet.insert(m.move);
                        for (const JosekiMove &m : std::as_const(blockMoves)) {
                            if (existingSet.contains(m.move)) continue;
                            existingSet.insert(m.move);
                            existing.moves.append(m);
                        }
                    }
                }
                if (nextSfen <= cursor) break;
                cursor = nextSfen;
            }
        }

        m_cache.put(cacheKey, found);
        return found;
    }

    mutable QMutex m_mutex;
    mutable std::unique_ptr<QFile> m_file;
    qint64 m_fileSize = 0;
    bool m_hasAnySfen = false;
    mutable BoundedCache<std::string, CachedPosition, CacheEvictionPolicy::Lru> m_cache;
};

} // namespace

// ============================================================
// YaneuraouBookCodec
// ============================================================

struct YaneuraouBookCodec::Loader {
    explicit Loader(JosekiBook &target) : book(target) {}

    JosekiBook &book;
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

    struct Registration {
        int ply = 1;
        JosekiBook::MoveList moves;
        QSet<quint32> codes;
    };
    struct RepeatedPosition {
        QList<Registration> registrations;
        QHash<int, qsizetype> byPly;
    };
    QHash<QByteArray, RepeatedPosition> repeated;

    void flush()
    {
        if (pending.isEmpty()) return;
        const auto it = book.m_positions.find(currentKey);
        if (it == book.m_positions.end()) {
            JosekiBook::PositionEntries entries;
            entries.ply = currentPly;
            entries.moves = std::move(pending);
            book.m_positions.insert(currentKey, std::move(entries));
        } else {
            RepeatedPosition &position = repeated[currentKey];
            if (position.registrations.isEmpty()) {
                const auto pushExisting = [&position](int ply, const JosekiBook::MoveList &moves) {
                    Registration reg;
                    reg.ply = ply;
                    reg.moves = moves;
                    for (const auto &m : moves) reg.codes.insert(m.move);
                    position.byPly.insert(ply, position.registrations.size());
                    position.registrations.append(std::move(reg));
                };
                pushExisting(it->ply, it->moves);
                for (const auto &extra : it->extra) pushExisting(extra.ply, extra.moves);
            }
            const auto same = position.byPly.constFind(currentPly);
            if (same == position.byPly.constEnd()) {
                position.byPly.insert(currentPly, position.registrations.size());
                position.registrations.append(Registration{currentPly, std::move(pending), std::move(pendingMoves)});
            } else {
                Registration &reg = position.registrations[*same];
                for (const JosekiBook::PackedMove &move : std::as_const(pending)) {
                    if (reg.codes.contains(move.move)) continue;
                    reg.moves.append(move);
                    reg.codes.insert(move.move);
                }
            }
        }
        pending.clear();
        pendingMoves.clear();
    }

    qint64 sfenCount = 0;
    qint64 moveCount = 0;
    bool limitExceeded = false;

    void processLine(QByteArrayView line, qint64 lineNumber)
    {
        if (limitExceeded) return;
        if (line.at(0) == '#') {
            if (containsCaseInsensitive(line, "YANEURAOU")) {
                hasValidHeader = true;
                return;
            }
            if (attachComment && !pending.isEmpty())
                book.appendCommentLine(pending.last().comment, QString::fromUtf8(line.sliced(1)));
            return;
        }

        hasContentLine = true;
        if (line.startsWith("sfen ")) {
            flush();
            if (++sfenCount > kMaxBookPositions) {
                limitExceeded = true;
                return;
            }
            const QString sfen = QString::fromUtf8(trimmedBytes(line.sliced(5)));
            currentKey = JosekiBook::keyOf(sfen);
            currentPly = JosekiBook::plyOf(sfen).value_or(1);
            hasCurrent = true;
            attachComment = false;
            hasSfenLine = true;
            return;
        }
        if (!hasCurrent) return;

        std::array<QByteArrayView, 5> fields;
        QByteArrayView rest;
        const int fieldCount = splitMoveFields(line, fields, rest);
        if (fieldCount < 5) {
            ++invalidLineCount;
            qCWarning(lcKifu) << "Invalid line format at line" << lineNumber << ": expected 5+ fields, got" << fieldCount;
            return;
        }
        if (!isValidUsiMoveBytes(fields[0])) {
            ++invalidLineCount;
            qCWarning(lcKifu) << "Invalid move format at line" << lineNumber << ":" << QString::fromUtf8(fields[0]);
        }
        hasMoveLine = true;
        const quint32 code = book.encodeMoveBytes(fields[0]);
        attachComment = !pendingMoves.contains(code);
        if (!attachComment) return;
        if (++moveCount > kMaxBookMoves) {
            limitExceeded = true;
            return;
        }
        pendingMoves.insert(code);

        JosekiBook::PackedMove move;
        move.move = code;
        move.next = book.encodeMoveBytes(fields[1]);
        move.value = parseInt32OrZero(fields[2]);
        move.depth = parseInt32OrZero(fields[3]);
        move.frequency = parseInt32OrZero(fields[4]);
        if (!rest.isEmpty()) move.comment = book.storeComment(normalizeInlineComment(rest));
        pending.append(move);
    }

    void finish()
    {
        flush();
        for (auto it = repeated.begin(); it != repeated.end(); ++it) {
            if (it->registrations.isEmpty()) continue;
            JosekiBook::PositionEntries entries;
            entries.ply = it->registrations.first().ply;
            entries.moves = std::move(it->registrations.first().moves);
            for (qsizetype i = 1; i < it->registrations.size(); ++i)
                entries.extra.append({it->registrations.at(i).ply, std::move(it->registrations[i].moves)});
            book.m_positions.insert(it.key(), std::move(entries));
        }
    }
};

JosekiLoadResult YaneuraouBookCodec::openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                                    bool *outNotSorted)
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

    // 1. 先頭付近のヘッダー行 (#YANEURAOU...) を確認
    bool hasValidHeader = false;
    qint64 cursor = 0;
    QByteArray line;
    for (int lineNo = 0; lineNo < 64 && cursor < fileSize; ++lineNo) {
        qint64 nextPos = fileSize;
        if (!readLineAt(*file, fileSize, cursor, line, nextPos)) break;
        cursor = nextPos;
        QByteArrayView view(line);
        if (lineNo == 0 && view.startsWith("\xEF\xBB\xBF")) view = view.sliced(3);
        const QByteArrayView trimmed = trimmedBytes(view);
        if (trimmed.isEmpty()) continue;
        if (trimmed.at(0) == '#') {
            if (containsCaseInsensitive(trimmed, "YANEURAOU")) {
                hasValidHeader = true;
                break;
            }
            continue;
        }
        break;
    }

    if (!hasValidHeader) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王定跡フォーマット(YANEURAOU-DB2016)ではありません。\n"
            "ヘッダー行（#YANEURAOU-DB2016 等）が見つかりませんでした。\n\n"
            "ファイル: %1")).arg(filePath);
        return result;
    }

    // 2. 先頭最大 kValidateHeadSfenCount 個の sfen 行が昇順か検証する
    bool hasAnySfen = false;
    QByteArray prevKey;
    QByteArray currKey;
    int currPly = 1;
    qint64 sfenCursor = 0;
    int checked = 0;

    while (checked < kValidateHeadSfenCount && sfenCursor < fileSize) {
        if ((checked & 0xFF) == 0 && isCanceled(cancel)) {
            result.canceled = true;
            return result;
        }
        const qint64 sfenPos = findFirstSfenLineIn(*file, fileSize, sfenCursor, fileSize);
        if (sfenPos < 0) break;
        qint64 nextPos = fileSize;
        if (!readLineAt(*file, fileSize, sfenPos, line, nextPos)) break;
        sfenCursor = nextPos;
        if (!parseSfenHeaderLine(line, currKey, currPly)) continue;

        hasAnySfen = true;
        if (!prevKey.isEmpty() && currKey < prevKey) {
            if (outNotSorted) *outNotSorted = true;
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "巨大な定跡ファイルをオンザフライで開くには、局面（sfen行）が昇順に並んでいる必要があります。\n"
                "ファイル: %1")).arg(filePath);
            return result;
        }
        prevKey = currKey;
        ++checked;
    }

    // 3. さらにファイル全体から等間隔サンプリングして後半のソート崩れも検出する
    if (hasAnySfen && sfenCursor < fileSize) {
        QByteArray samplePrev = prevKey;
        for (int s = 1; s <= kValidateSamplePoints; ++s) {
            if (isCanceled(cancel)) {
                result.canceled = true;
                return result;
            }
            const qint64 probeOffset = sfenCursor + ((fileSize - sfenCursor) * s) / (kValidateSamplePoints + 1);
            const qint64 sfenPos = findFirstSfenLineIn(*file, fileSize, probeOffset, fileSize);
            if (sfenPos < 0) break;
            qint64 nextPos = fileSize;
            if (!readLineAt(*file, fileSize, sfenPos, line, nextPos)) break;
            if (!parseSfenHeaderLine(line, currKey, currPly)) continue;
            if (currKey < samplePrev) {
                if (outNotSorted) *outNotSorted = true;
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "巨大な定跡ファイルをオンザフライで開くには、局面（sfen行）が昇順に並んでいる必要があります。\n"
                    "ファイル: %1")).arg(filePath);
                return result;
            }
            samplePrev = currKey;
        }
    }

    result.readOnlySource = std::make_shared<YaneuraouDbOnTheFlyBookSource>(std::move(file), fileSize, hasAnySfen);
    result.success = true;
    qCInfo(lcKifu) << "Opened YaneuraOu .db on-the-fly:" << filePath;
    return result;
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
    if (!JosekiRegularFile::openReadOnly(filePath, kMaxBookBytes, file, fileSize, &result.errorMessage)) {
        return result;
    }

    Loader loader(result.book);
    qint64 lineNumber = 0;
    qint64 totalBytesRead = 0;
    QByteArray rawLine;
    while (!file.atEnd()) {
        if ((lineNumber & 0xFFF) == 0 && isCanceled(cancel)) {
            result.book.clear();
            result.canceled = true;
            return result;
        }
        rawLine = file.readLine(kMaxBookLineBytes + 1);
        if (rawLine.isEmpty()) break;
        if (rawLine.size() > kMaxBookLineBytes && !rawLine.endsWith('\n')) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book line exceeds %1 KB: %2")
                .arg(kMaxBookLineBytes / 1024).arg(filePath);
            return result;
        }
        totalBytesRead += rawLine.size();
        if (totalBytesRead > kMaxBookBytes) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                .arg(kMaxBookBytes / (1024 * 1024)).arg(filePath);
            return result;
        }
        ++lineNumber;
        QByteArrayView view(rawLine);
        if (lineNumber == 1 && view.startsWith("\xEF\xBB\xBF")) view = view.sliced(3);
        const QByteArrayView line = trimmedBytes(view);
        if (!line.isEmpty()) loader.processLine(line, lineNumber);
        if (loader.limitExceeded) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
            return result;
        }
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
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }

    QList<QByteArray> keys = book.m_positions.keys();
    std::sort(keys.begin(), keys.end());
    constexpr qsizetype kChunkSize = 1 << 20;
    QByteArray out;
    out.reserve(kChunkSize + 4096);
    out += "#YANEURAOU-DB2016 1.00\n";
    bool written = true;
    int savedCount = 0;

    const auto appendGroup = [&](const QByteArray &key, int ply, const JosekiBook::MoveList &moves) {
        out += "sfen " + key + ' ' + QByteArray::number(ply) + '\n';
        ++savedCount;
        for (const JosekiBook::PackedMove &packed : moves) {
            book.appendMoveText(out, packed.move);
            out += ' ';
            book.appendMoveText(out, packed.next);
            out += ' ' + QByteArray::number(packed.value) + ' ' + QByteArray::number(packed.depth) + ' '
                + QByteArray::number(packed.frequency) + '\n';
            const QString comment =
                KifuTextDecoder::sanitizeSingleLine(book.m_comments.value(static_cast<qsizetype>(packed.comment)));
            if (!comment.isEmpty()) out += '#' + comment.toUtf8() + '\n';
        }
    };

    for (const QByteArray &key : std::as_const(keys)) {
        const JosekiBook::PositionEntries &entries = *book.m_positions.constFind(key);
        appendGroup(key, entries.ply, entries.moves);
        for (const JosekiBook::PlyEntry &extra : entries.extra) appendGroup(key, extra.ply, extra.moves);
        if (out.size() >= kChunkSize) {
            if (isCanceled(cancel)) {
                file.cancelWriting();
                result.canceled = true;
                return result;
            }
            written = file.write(out) == out.size();
            out.clear();
            if (!written) break;
        }
    }
    if (isCanceled(cancel)) {
        file.cancelWriting();
        result.canceled = true;
        return result;
    }
    if (written) written = file.write(out) == out.size();

    if (!written) {
        result.errorMessage =
            translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイル書き込み中にエラーが発生しました: %1")).arg(filePath);
        file.cancelWriting();
        return result;
    }
    if (!file.commit()) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }
    result.success = true;
    result.savedCount = savedCount;
    return result;
}

namespace JosekiBookFile {

JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel)
{
    if (isBinSuffix(filePath)) {
        return AperyBookCodec::openOnTheFly(filePath, cancel);
    }

    const std::optional<qint64> fileSize = JosekiRegularFile::regularFileSize(filePath);
    const qint64 threshold = onTheFlyThresholdBytes();
    const bool overThreshold = fileSize.has_value() && *fileSize > threshold;

    if (isYbbSuffix(filePath) || YaneuraouBinBookCodec::hasYbbMagic(filePath)) {
        if (overThreshold) {
            return YaneuraouBinBookCodec::openOnTheFly(filePath, cancel);
        }
        return YaneuraouBinBookCodec::load(filePath, cancel);
    }
    if (isSbkSuffix(filePath)) {
        return ShogiGuiBookCodec::load(filePath, cancel);
    }
    if (overThreshold) {
        bool notSorted = false;
        JosekiLoadResult onTheFly = YaneuraouBookCodec::openOnTheFly(filePath, cancel, &notSorted);
        if (onTheFly.success || onTheFly.canceled) return onTheFly;
        // 512MB 以下かつ非ソートの .db は全件メモリ読み込み（編集可能）へフォールバックする
        if (notSorted && *fileSize <= kMaxBookBytes) {
            return YaneuraouBookCodec::load(filePath, cancel);
        }
        return onTheFly;
    }
    return YaneuraouBookCodec::load(filePath, cancel);
}

JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel)
{
    if (isBinSuffix(filePath)) {
        JosekiLoadResult result;
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "Apery定跡ファイル（.bin）は読み取り専用形式のため、他の定跡へ足すことはできません。\nファイル: %1"))
                                  .arg(filePath);
        return result;
    }
    if (isYbbSuffix(filePath) || YaneuraouBinBookCodec::hasYbbMagic(filePath)) {
        return YaneuraouBinBookCodec::load(filePath, cancel);
    }
    if (isSbkSuffix(filePath)) {
        return ShogiGuiBookCodec::load(filePath, cancel);
    }
    return YaneuraouBookCodec::load(filePath, cancel);
}

JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    if (isBinSuffix(filePath)) {
        JosekiSaveResult result;
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "Apery定跡ファイル（.bin）形式での保存には対応していません（読み取り専用）。\nファイル: %1"))
                                  .arg(filePath);
        return result;
    }
    if (isYbbSuffix(filePath)) {
        return YaneuraouBinBookCodec::save(filePath, book, cancel);
    }
    if (isSbkSuffix(filePath)) {
        return ShogiGuiBookCodec::save(filePath, book, cancel);
    }
    return YaneuraouBookCodec::save(filePath, book, cancel);
}

} // namespace JosekiBookFile
