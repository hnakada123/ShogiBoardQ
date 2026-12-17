/// @file yaneuraoubookcodec.cpp
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）のバイト列読み込み・保存コーデックの実装

#include "yaneuraoubookcodec.h"

#include "boundedcache.h"
#include "josekibookio.h"
#include "kifutextdecoder.h"
#include "logcategories.h"
#include "sfenutils.h"
#include "usimove.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace {

constexpr int kValidateHeadSfenCount = 2000;
constexpr int kValidateSamplePoints = 16;
constexpr int kMaxOnTheFlyBlockLines = 10'000;
constexpr qsizetype kMaxSfenHeaderBytes = 512;
constexpr qint64 kMaxFindSfenScanBytes = 16LL * 1024 * 1024;
constexpr int kMaxOnTheFlyDuplicateBlocks = 64;
constexpr int kMaxOnTheFlyGroups = 64;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

// ============================================================
// フル読込・オンザフライ共通の .db 行パーサ
// ============================================================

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
    const qsizetype maxUtf8Bytes = JosekiBookLimits::kMaxCommentChars * 4;
    joined.reserve(qMin(rest.size(), maxUtf8Bytes));
    qsizetype i = 0;
    while (i < rest.size() && joined.size() < maxUtf8Bytes) {
        while (i < rest.size() && rest.at(i) == ' ') ++i;
        if (i >= rest.size()) break;
        const qsizetype start = i;
        while (i < rest.size() && rest.at(i) != ' ') ++i;
        const qsizetype tokLen = i - start;
        const qsizetype need = tokLen + (joined.isEmpty() ? 0 : 1);
        if (joined.size() + need > maxUtf8Bytes) {
            if (!joined.isEmpty() && joined.size() < maxUtf8Bytes) joined += ' ';
            const qsizetype avail = maxUtf8Bytes - joined.size();
            if (avail > 0) joined.append(rest.data() + start, avail);
            break;
        }
        if (!joined.isEmpty()) joined += ' ';
        joined.append(rest.data() + start, tokLen);
    }
    QString text = QString::fromUtf8(joined);
    if (text.size() > JosekiBookLimits::kMaxCommentChars) text.truncate(JosekiBookLimits::kMaxCommentChars);
    return text;
}

struct ParsedDbMoveLine {
    QByteArrayView move;
    QByteArrayView nextMove;
    qint32 value = 0;
    qint32 depth = 0;
    qint32 frequency = 0;
    QByteArrayView inlineComment;
    int fieldCount = 0;
};

constexpr qsizetype kMaxBookMoveTokenBytes = 16;

/// .db の nextMove トークンとして安全な長さ・印字可能 ASCII か検証する（L-4。マージ互換のため短い ASCII 語を許可）
bool isSafeBookNextMoveToken(QByteArrayView token)
{
    if (token.isEmpty() || token.size() > kMaxBookMoveTokenBytes) return false;
    for (const char ch : token) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 0x21 || u > 0x7E) return false;
    }
    return true;
}

/// .db の move トークンとして受理可能な USI 指し手・小文字駒打ち・既知特殊トークンか検証する（L-4）
bool isValidBookMoveToken(QByteArrayView token)
{
    if (!isSafeBookNextMoveToken(token)) return false;
    if (UsiMove::parseBytes(token).has_value()) return true;
    // 小文字の駒打ち表記（例: p*5e）
    if (token.size() == 4 && token.at(1) == '*'
        && (token.at(0) == 'p' || token.at(0) == 'l' || token.at(0) == 'n'
            || token.at(0) == 's' || token.at(0) == 'g' || token.at(0) == 'b' || token.at(0) == 'r')
        && token.at(2) >= '1' && token.at(2) <= '9'
        && token.at(3) >= 'a' && token.at(3) <= 'i') {
        return true;
    }
    return token == "none" || token == "(none)" || token == "resign" || token == "win"
        || token == "pass" || token == "0000"
        || token == "rep_draw" || token == "rep_win" || token == "rep_lose"
        || token == "rep_sup" || token == "rep_inf";
}

ParsedDbMoveLine parseDbMoveLine(QByteArrayView line)
{
    ParsedDbMoveLine parsed;
    std::array<QByteArrayView, 5> fields;
    parsed.fieldCount = splitMoveFields(line, fields, parsed.inlineComment);
    if (parsed.fieldCount >= 5) {
        parsed.move = fields[0];
        parsed.nextMove = fields[1];
        parsed.value = parseInt32OrZero(fields[2]);
        parsed.depth = parseInt32OrZero(fields[3]);
        parsed.frequency = parseInt32OrZero(fields[4]);
    }
    return parsed;
}

bool parseSfenHeaderBody(QByteArrayView body, QByteArray &outKey, int &outPly)
{
    outKey.clear();
    outPly = 1;
    const QByteArrayView trimmed = trimmedBytes(body);
    if (trimmed.isEmpty() || trimmed.size() > kMaxSfenHeaderBytes) return false;
    // "sfen startpos moves ..." のような手順展開（DoS 要因）は受け付けず、
    // "startpos" または 盤・手番・持ち駒[・手数]（3〜4フィールド）のみを受理する
    if (trimmed == "startpos") {
        outKey = JosekiBook::positionKeyOf(Position::hirate());
        return !outKey.isEmpty();
    }
    std::array<QByteArrayView, 5> fields{};
    QByteArrayView rest;
    const int count = splitMoveFields(trimmed, fields, rest);
    if (count < 3 || count > 4 || !rest.isEmpty()) return false;
    if (fields[0] == "startpos" || fields[0] == "moves" || fields[1] == "moves" || fields[2] == "moves") {
        return false;
    }
    if (count == 4 && fields[3] == "moves") return false;
    const QString sfen = QString::fromUtf8(trimmed);
    outKey = JosekiBook::positionKeyOf(sfen);
    outPly = JosekiBook::plyOf(sfen).value_or(1);
    return !outKey.isEmpty();
}

bool parseSfenHeaderLine(QByteArrayView line, QByteArray &outKey, int &outPly)
{
    const QByteArrayView trimmed = trimmedBytes(line);
    if (!trimmed.startsWith("sfen ")) return false;
    return parseSfenHeaderBody(trimmed.sliced(5), outKey, outPly);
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

bool verifySortedDbOnTheFly(QFile &file, qint64 fileSize, const QString &filePath, const CancelFlag &cancel,
                            bool &hasAnySfen, bool &canceled, bool *outNotSorted, QString &errorMessage)
{
    hasAnySfen = false;
    bool hasValidHeader = false;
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

class YaneuraouDbOnTheFlyBookSource final : public JosekiBookSource
{
public:
    YaneuraouDbOnTheFlyBookSource(std::unique_ptr<QFile> file, qint64 fileSize, bool hasAnySfen)
        : m_file(std::move(file))
        , m_fileSize(fileSize)
        , m_hasAnySfen(hasAnySfen)
        , m_cache(JosekiBookLimits::kOnTheFlyCacheCapacity)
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
        const CachedPosition pos = lookup(key);
        if (pos.groups.isEmpty()) return QString();
        int resolvedPly = pos.groups.constFirst().ply;
        (void)resolveGroup(pos, JosekiBook::plyOf(sfen), &resolvedPly);
        return QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
    }

    QList<int> registeredPlies(const QString &sfen) const override
    {
        const CachedPosition pos = lookup(JosekiBook::positionKeyOf(sfen));
        QList<int> plies;
        plies.reserve(pos.groups.size());
        for (const PlyGroup &group : pos.groups) plies.append(group.ply);
        return plies;
    }

    QList<JosekiMove> movesAt(const QString &sfen) const override
    {
        const CachedPosition pos = lookup(JosekiBook::positionKeyOf(sfen));
        const PlyGroup *group = resolveGroup(pos, JosekiBook::plyOf(sfen));
        return group ? group->moves : QList<JosekiMove>{};
    }

    QList<JosekiMove> movesAt(const Position &position) const override
    {
        const CachedPosition pos = lookup(JosekiBook::positionKeyOf(position));
        const PlyGroup *group = resolveGroup(pos, position.moveNumber());
        return group ? group->moves : QList<JosekiMove>{};
    }

    JosekiPositionLookup lookupPosition(const QString &sfen) const override
    {
        JosekiPositionLookup result;
        const QByteArray key = JosekiBook::positionKeyOf(sfen);
        const CachedPosition pos = lookup(key);
        if (pos.groups.isEmpty()) return result;

        result.found = true;
        int resolvedPly = pos.groups.constFirst().ply;
        const PlyGroup *group = resolveGroup(pos, JosekiBook::plyOf(sfen), &resolvedPly);
        result.registeredSfen = QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
        result.registeredPlies.reserve(pos.groups.size());
        for (const PlyGroup &g : pos.groups) result.registeredPlies.append(g.ply);
        if (group) result.moves = group->moves;
        return result;
    }

private:
    struct PlyGroup {
        int ply = 1;
        QList<JosekiMove> moves;
    };
    struct CachedPosition {
        QList<PlyGroup> groups;
    };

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
            if (trimmed.startsWith("sfen ")) return lineStart;
            if (trimmed.at(0) == '#') {
                if (containsCaseInsensitive(trimmed, "YANEURAOU")) continue;
                if (attachComment && !outMoves.isEmpty()) {
                    QString &comment = outMoves.last().comment;
                    if (comment.size() < JosekiBookLimits::kMaxCommentChars) {
                        const qsizetype remain = JosekiBookLimits::kMaxCommentChars - comment.size();
                        const QByteArrayView slice = trimmed.sliced(1);
                        const QByteArrayView boundedBytes =
                            slice.size() > remain * 4 ? slice.sliced(0, remain * 4) : slice;
                        const QString extra = QString::fromUtf8(boundedBytes);
                        if (!extra.isEmpty()) {
                            if (comment.isEmpty()) comment = extra.left(remain);
                            else if (remain > 1) comment += QLatin1Char(' ') + extra.left(remain - 1);
                        }
                    }
                }
                continue;
            }

            if (outMoves.size() >= JosekiBookLimits::kMaxMovesPerPositionOnTheFly) {
                attachComment = false;
                continue;
            }

            const ParsedDbMoveLine parsed = parseDbMoveLine(trimmed);
            if (parsed.fieldCount < 5 || !isValidBookMoveToken(parsed.move)) {
                attachComment = false;
                continue;
            }

            const QString moveStr = QString::fromUtf8(parsed.move);
            attachComment = !seenMoves.contains(moveStr);
            if (!attachComment) continue;
            seenMoves.insert(moveStr);

            JosekiMove move;
            move.move = moveStr;
            if (!parsed.nextMove.isEmpty() && parsed.nextMove != "none" && isSafeBookNextMoveToken(parsed.nextMove)) {
                move.nextMove = QString::fromUtf8(parsed.nextMove);
            }
            move.value = parsed.value;
            move.depth = parsed.depth;
            move.frequency = parsed.frequency;
            if (!parsed.inlineComment.isEmpty()) move.comment = normalizeInlineComment(parsed.inlineComment);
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
            QList<QSet<QString>> groupMoveSets;
            int blocksRead = 0;

            while (cursor < m_fileSize && blocksRead < kMaxOnTheFlyDuplicateBlocks) {
                const qint64 nextSfen = readBlockAt(cursor, blockKey, blockPly, blockMoves);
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
                            found.groups.append(PlyGroup{blockPly, std::move(blockMoves)});
                            groupMoveSets.append(std::move(moveSet));
                        }
                    } else {
                        PlyGroup &existing = found.groups[*it];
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
        builder.addGroupedMoves(currentKey, currentPly, std::move(pending), std::move(pendingMoves));
        pending.clear();
        pendingMoves.clear();
    }

    void processLine(QByteArrayView line, qint64 lineNumber)
    {
        if (limitExceeded) return;
        if (line.at(0) == '#') {
            if (containsCaseInsensitive(line, "YANEURAOU")) {
                hasValidHeader = true;
                return;
            }
            if (attachComment && !pending.isEmpty()) {
                builder.appendCommentLine(pending.last().comment, QString::fromUtf8(line.sliced(1)));
            }
            return;
        }

        hasContentLine = true;
        if (line.startsWith("sfen ")) {
            flush();
            if (++sfenCount > JosekiBookLimits::kMaxBookPositions) {
                limitExceeded = true;
                return;
            }
            if (!parseSfenHeaderBody(line.sliced(5), currentKey, currentPly)) {
                hasCurrent = false;
                attachComment = false;
                ++invalidLineCount;
                return;
            }
            hasCurrent = true;
            attachComment = false;
            hasSfenLine = true;
            return;
        }
        if (!hasCurrent) return;

        const ParsedDbMoveLine parsed = parseDbMoveLine(line);
        if (parsed.fieldCount < 5) {
            ++invalidLineCount;
            attachComment = false;
            qCWarning(lcKifu) << "Invalid line format at line" << lineNumber
                              << ": expected 5+ fields, got" << parsed.fieldCount;
            return;
        }
        if (!isValidBookMoveToken(parsed.move)) {
            ++invalidLineCount;
            attachComment = false;
            qCWarning(lcKifu) << "Invalid move format at line" << lineNumber;
            return;
        }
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
        const QByteArrayView safeNext = (!parsed.nextMove.isEmpty() && parsed.nextMove != "none"
                                         && isSafeBookNextMoveToken(parsed.nextMove))
            ? parsed.nextMove
            : QByteArrayView("none");
        move.next = builder.encodeMoveBytes(safeNext);
        move.value = parsed.value;
        move.depth = parsed.depth;
        move.frequency = parsed.frequency;
        if (!parsed.inlineComment.isEmpty()) {
            move.comment = builder.storeComment(normalizeInlineComment(parsed.inlineComment));
        }
        pending.append(move);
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
    qint64 lineNumber = 0;
    qint64 totalBytesRead = 0;
    QByteArray readBuf(static_cast<qsizetype>(JosekiBookLimits::kReadChunkBytes), Qt::Uninitialized);
    QByteArray carry;
    carry.reserve(1024);
    const auto lineTooLong = [&]() {
        result.book.clear();
        result.errorMessage = QStringLiteral("Joseki book line exceeds %1 KB: %2")
                                  .arg(JosekiBookLimits::kMaxBookLineBytes / 1024).arg(filePath);
    };
    const auto processRawLine = [&](QByteArrayView view) -> bool {
        ++lineNumber;
        if (lineNumber == 1 && view.startsWith("\xEF\xBB\xBF")) view = view.sliced(3);
        const QByteArrayView line = trimmedBytes(view);
        if (!line.isEmpty()) loader.processLine(line, lineNumber);
        if (loader.limitExceeded) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
            return false;
        }
        return true;
    };
    while (!file.atEnd()) {
        if (isCanceled(cancel)) { result.book.clear(); result.canceled = true; return result; }
        const qint64 n = file.read(readBuf.data(), readBuf.size());
        if (n <= 0) break;
        totalBytesRead += n;
        if (totalBytesRead > JosekiBookLimits::kMaxBookBytes) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                                      .arg(JosekiBookLimits::kMaxBookBytes / (1024 * 1024)).arg(filePath);
            return result;
        }
        qsizetype pos = 0;
        const char *data = readBuf.constData();
        while (pos < n) {
            if ((lineNumber & 0xFFF) == 0 && isCanceled(cancel)) {
                result.book.clear(); result.canceled = true; return result;
            }
            const auto *nl = static_cast<const char *>(std::memchr(data + pos, '\n', static_cast<std::size_t>(n - pos)));
            const qsizetype end = nl ? static_cast<qsizetype>(nl - data) : static_cast<qsizetype>(n);
            const qsizetype segLen = end - pos;
            if (carry.size() + segLen > JosekiBookLimits::kMaxBookLineBytes) { lineTooLong(); return result; }
            if (!nl) { carry.append(data + pos, segLen); break; }
            if (carry.isEmpty()) {
                if (!processRawLine(QByteArrayView(data + pos, segLen))) return result;
            } else {
                carry.append(data + pos, segLen);
                if (!processRawLine(carry)) return result;
                carry.resize(0);
            }
            pos = end + 1;
        }
    }
    if (!carry.isEmpty() && !processRawLine(carry)) return result;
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
