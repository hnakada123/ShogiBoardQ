/// @file yaneuraoubinbookcodec.cpp
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の読み込み・保存コーデックの実装

#include "yaneuraoubinbookcodec.h"

#include "boundedcache.h"
#include "josekibookio.h"
#include "logcategories.h"
#include "packedsfen.h"
#include "sfenutils.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QScopeGuard>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace {

using namespace JosekiBinary;

constexpr char kYbbMagic[16] = "YANE-BINBOOK-V1";
constexpr std::uint64_t kYbbHeaderSize = 32;
constexpr std::uint64_t kYbbIndexRecordSize = 44;
constexpr std::uint64_t kYbbFlagMoveDepth = 1ULL;
constexpr std::uint64_t kYbbKnownFlags = kYbbFlagMoveDepth;
constexpr std::uint64_t kIndexChunkRecords = 4096;
constexpr std::uint16_t kMaxYbbMovesPerPosition = 1024;
constexpr std::uint64_t kCancelRawMoveInterval = 4096;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

struct YbbHeader {
    std::uint64_t recordCount = 0;
    std::uint64_t movesBase = 0;
    std::uint64_t movesAreaSize = 0;
    bool hasDepth = false;

    std::uint64_t moveRecordSize() const { return hasDepth ? 6u : 4u; }
};

struct DecodedYbbMove {
    QByteArray moveText;
    std::int16_t value = 0;
    std::uint16_t depth = 0;
};

/// フル読込・オンザフライ共通の .ybb ヘッダ読み込み＋検証
bool readAndValidateYbbHeader(QFile &file, std::uint64_t fileSize, const QString &filePath,
                              bool enforcePositionLimit, YbbHeader &outHeader, QString &errorMessage)
{
    if (fileSize < kYbbHeaderSize) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王バイナリ定跡フォーマット(YANE-BINBOOK-V1)ではありません。\n"
            "ファイル: %1")).arg(filePath);
        return false;
    }

    std::array<unsigned char, kYbbHeaderSize> raw{};
    if (!JosekiRegularFile::readExactAt(file, 0, reinterpret_cast<char *>(raw.data()),
                                        static_cast<qint64>(kYbbHeaderSize))
        || std::memcmp(raw.data(), kYbbMagic, sizeof(kYbbMagic)) != 0) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王バイナリ定跡フォーマット(YANE-BINBOOK-V1)ではありません。\n"
            "ファイル: %1")).arg(filePath);
        return false;
    }

    const std::uint64_t recordCount = readU64Le(raw.data() + 16);
    const std::uint64_t flags = readU64Le(raw.data() + 24);
    if ((flags & ~kYbbKnownFlags) != 0u) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "未対応のフラグ（0x%1）を含むバイナリ定跡ファイルです。\nファイル: %2"))
                           .arg(QString::number(flags, 16), filePath);
        return false;
    }
    if (enforcePositionLimit && recordCount > static_cast<std::uint64_t>(JosekiBookLimits::kMaxBookPositions)) {
        errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
        return false;
    }
    if (recordCount > (std::numeric_limits<std::uint64_t>::max() - kYbbHeaderSize) / kYbbIndexRecordSize) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックス領域が破損しています。\nファイル: %1")).arg(filePath);
        return false;
    }

    const std::uint64_t movesBase = kYbbHeaderSize + recordCount * kYbbIndexRecordSize;
    if (fileSize < movesBase) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックス領域が破損しています。\nファイル: %1")).arg(filePath);
        return false;
    }

    outHeader.recordCount = recordCount;
    outHeader.movesBase = movesBase;
    outHeader.movesAreaSize = fileSize - movesBase;
    outHeader.hasDepth = (flags & kYbbFlagMoveDepth) != 0u;
    return true;
}

/// フル読込・オンザフライ共通の指し手ブロック復号（strict=true なら不正指し手で即 false）
bool decodeYbbMoveBlock(const char *bufData, std::uint16_t moveCount, bool hasDepth, bool strict,
                        std::vector<DecodedYbbMove> &outMoves)
{
    outMoves.clear();
    outMoves.reserve(moveCount);
    const std::uint64_t moveRecSize = hasDepth ? 6u : 4u;
    QByteArray moveText;
    moveText.reserve(8);

    for (std::uint16_t m = 0; m < moveCount; ++m) {
        const auto *mp = reinterpret_cast<const unsigned char *>(bufData)
                         + static_cast<qsizetype>(m * moveRecSize);
        const std::uint16_t move16 = readU16Le(mp);
        const std::int16_t eval = readI16Le(mp + 2);
        const std::uint16_t depth = hasDepth ? readU16Le(mp + 4) : 0u;

        moveText.resize(0);
        if (!YaneuraouPacked::appendDecodedMove16(move16, moveText)) {
            if (strict) return false;
            continue;
        }
        outMoves.push_back(DecodedYbbMove{moveText, eval, depth});
    }
    return true;
}

bool decodeYbbMoveBlock(const QByteArray &buf, std::uint16_t moveCount, bool hasDepth, bool strict,
                        std::vector<DecodedYbbMove> &outMoves)
{
    return decodeYbbMoveBlock(buf.constData(), moveCount, hasDepth, strict, outMoves);
}

struct PackedSfenHash {
    std::size_t operator()(const YaneuraouPacked::PackedSfen &p) const noexcept
    {
        std::uint64_t h = 14695981039346656037ULL;
        for (const std::uint8_t b : p) {
            h ^= b;
            h *= 1099511628211ULL;
        }
        return static_cast<std::size_t>(h);
    }
};

class YbbOnTheFlyBookSource final : public JosekiBookSource
{
public:
    YbbOnTheFlyBookSource(std::unique_ptr<QFile> file, const YbbHeader &header)
        : m_file(std::move(file))
        , m_header(header)
        , m_cache(JosekiBookLimits::kOnTheFlyCacheCapacity)
    {
    }

    bool isEmpty() const override { return m_header.recordCount == 0u; }

    std::optional<int> positionCount() const override
    {
        if (m_header.recordCount > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            return std::numeric_limits<int>::max();
        }
        return static_cast<int>(m_header.recordCount);
    }

    bool contains(const QString &sfen) const override
    {
        return !lookupSfen(sfen).moves.isEmpty();
    }

    QString registeredSfen(const QString &sfen) const override
    {
        const QByteArray key = JosekiBook::positionKeyOf(sfen);
        const CachedEntry entry = lookupKeyBytes(key);
        if (entry.moves.isEmpty()) return QString();
        return QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(entry.ply);
    }

    QList<int> registeredPlies(const QString &sfen) const override
    {
        const CachedEntry entry = lookupSfen(sfen);
        if (entry.moves.isEmpty()) return {};
        return {entry.ply};
    }

    QList<JosekiMove> movesAt(const QString &sfen) const override
    {
        return lookupSfen(sfen).moves;
    }

    QList<JosekiMove> movesAt(const Position &position) const override
    {
        const std::optional<YaneuraouPacked::PackedSfen> target = YaneuraouPacked::pack(position);
        if (!target) return {};
        return lookupPacked(*target).moves;
    }

    JosekiPositionLookup lookupPosition(const QString &sfen) const override
    {
        JosekiPositionLookup result;
        const QByteArray key = JosekiBook::positionKeyOf(sfen);
        const CachedEntry entry = lookupKeyBytes(key);
        if (entry.moves.isEmpty()) return result;
        result.found = true;
        result.registeredSfen = QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(entry.ply);
        result.registeredPlies = {entry.ply};
        result.moves = entry.moves;
        return result;
    }

private:
    struct CachedEntry {
        int ply = 1;
        QList<JosekiMove> moves;
    };

    CachedEntry lookupSfen(const QString &sfen) const
    {
        return lookupKeyBytes(JosekiBook::positionKeyOf(sfen));
    }

    CachedEntry lookupKeyBytes(const QByteArray &key) const
    {
        if (key.isEmpty()) return {};
        const std::optional<YaneuraouPacked::PackedSfen> target = YaneuraouPacked::packFromSfenKey(key);
        if (!target) return {};
        return lookupPacked(*target);
    }

    CachedEntry lookupPacked(const YaneuraouPacked::PackedSfen &target) const
    {
        if (m_header.recordCount == 0u || !m_file) return {};

        QMutexLocker locker(&m_mutex);
        if (const CachedEntry *cached = m_cache.find(target)) {
            return *cached;
        }

        CachedEntry entry;
        std::uint64_t lo = 0;
        std::uint64_t hi = m_header.recordCount;
        std::array<unsigned char, kYbbIndexRecordSize> rec{};
        while (lo < hi) {
            const std::uint64_t mid = lo + (hi - lo) / 2u;
            const qint64 offset = static_cast<qint64>(kYbbHeaderSize + mid * kYbbIndexRecordSize);
            if (!JosekiRegularFile::readExactAt(*m_file, offset,
                                                reinterpret_cast<char *>(rec.data()),
                                                static_cast<qint64>(kYbbIndexRecordSize))) {
                break;
            }
            const int cmp = std::memcmp(rec.data(), target.data(), target.size());
            if (cmp < 0) {
                lo = mid + 1u;
            } else if (cmp > 0) {
                hi = mid;
            } else {
                const std::uint64_t movesOffset = readU64Le(rec.data() + 32);
                const std::uint16_t rawPly = readU16Le(rec.data() + 40);
                const std::uint16_t rawMoveCount = readU16Le(rec.data() + 42);
                const std::uint16_t moveCount =
                    std::min(rawMoveCount, static_cast<std::uint16_t>(JosekiBookLimits::kMaxMovesPerPositionOnTheFly));
                const std::uint64_t rawMovesBytes = static_cast<std::uint64_t>(rawMoveCount) * m_header.moveRecordSize();
                const std::uint64_t movesBytes = static_cast<std::uint64_t>(moveCount) * m_header.moveRecordSize();
                if (moveCount > 0u && movesOffset <= m_header.movesAreaSize
                    && rawMovesBytes <= m_header.movesAreaSize - movesOffset) {
                    QByteArray buf(static_cast<qsizetype>(movesBytes), Qt::Uninitialized);
                    const qint64 movesPos = static_cast<qint64>(m_header.movesBase + movesOffset);
                    if (JosekiRegularFile::readExactAt(*m_file, movesPos, buf.data(), buf.size())) {
                        std::vector<DecodedYbbMove> decoded;
                        (void)decodeYbbMoveBlock(buf, moveCount, m_header.hasDepth, false, decoded);
                        entry.ply = (rawPly == 0u) ? 1 : static_cast<int>(rawPly);
                        entry.moves.reserve(static_cast<qsizetype>(decoded.size()));
                        QSet<QString> seen;
                        for (const DecodedYbbMove &dm : decoded) {
                            const QString usi = QString::fromLatin1(dm.moveText);
                            if (seen.contains(usi)) continue;
                            seen.insert(usi);
                            JosekiMove jm;
                            jm.move = usi;
                            jm.value = static_cast<int>(dm.value);
                            jm.depth = static_cast<int>(dm.depth);
                            entry.moves.append(std::move(jm));
                        }
                    }
                }
                break;
            }
        }

        m_cache.put(target, entry);
        return entry;
    }

    mutable QMutex m_mutex;
    mutable std::unique_ptr<QFile> m_file;
    YbbHeader m_header;
    mutable BoundedCache<YaneuraouPacked::PackedSfen, CachedEntry, CacheEvictionPolicy::Lru, PackedSfenHash> m_cache;
};

struct EncodedYbbRecord {
    YaneuraouPacked::PackedSfen packed{};
    std::uint16_t ply = 1;
    std::uint16_t moveCount = 0;
    QByteArray movesBlob;
};

bool encodeMovesForYbb(const JosekiBook &book, const JosekiBook::MoveList &moves, QByteArray &moveText,
                       QSet<std::uint16_t> &seenMove16, EncodedYbbRecord &record, QString &errorMessage)
{
    for (const JosekiBook::StoredMove &packedMove : moves) {
        moveText.clear();
        book.appendMoveText(moveText, packedMove.move);
        const std::optional<std::uint16_t> move16 = YaneuraouPacked::encodeMove16Bytes(moveText);
        if (!move16) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".ybb 形式で表せない指し手が含まれています: %1")).arg(QString::fromUtf8(moveText));
            return false;
        }
        if (seenMove16.contains(*move16)) continue;
        seenMove16.insert(*move16);

        if (packedMove.value < std::numeric_limits<std::int16_t>::min()
            || packedMove.value > std::numeric_limits<std::int16_t>::max()) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".ybb 形式では評価値は -32768〜32767 の範囲である必要があります（値: %1）。"))
                               .arg(packedMove.value);
            return false;
        }
        if (packedMove.depth < 0 || packedMove.depth > std::numeric_limits<std::uint16_t>::max()) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".ybb 形式では探索深さは 0〜65535 の範囲である必要があります（値: %1）。"))
                               .arg(packedMove.depth);
            return false;
        }
        if (record.moveCount == std::numeric_limits<std::uint16_t>::max()) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "1局面の指し手数が .ybb 形式の上限（65535手）を超えています。"));
            return false;
        }

        appendU16Le(record.movesBlob, *move16);
        appendI16Le(record.movesBlob, static_cast<std::int16_t>(packedMove.value));
        appendU16Le(record.movesBlob, static_cast<std::uint16_t>(packedMove.depth));
        ++record.moveCount;
    }
    return true;
}

bool collectYbbRecords(const JosekiBook &book, const CancelFlag &cancel,
                       std::vector<EncodedYbbRecord> &records, bool &canceled, QString &errorMessage)
{
    records.reserve(static_cast<size_t>(book.positionCount()));
    QByteArray moveText;
    moveText.reserve(16);
    QSet<std::uint16_t> seenMove16;
    int processed = 0;
    bool ok = true;

    book.forEachPosition([&](const QByteArray &key, const JosekiBook::PositionRecord &entries) -> bool {
        if ((++processed & 0x3FF) == 0 && isCanceled(cancel)) {
            canceled = true;
            ok = false;
            return false;
        }

        QString packError;
        const std::optional<YaneuraouPacked::PackedSfen> packed = YaneuraouPacked::packFromSfenKey(key, &packError);
        if (!packed) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".ybb 形式に変換できない局面が含まれています。\n局面: %1")).arg(QString::fromUtf8(key));
            ok = false;
            return false;
        }

        EncodedYbbRecord record;
        record.packed = *packed;
        record.ply = static_cast<std::uint16_t>(qBound(1, entries.ply, 65535));
        seenMove16.clear();

        if (!encodeMovesForYbb(book, entries.moves, moveText, seenMove16, record, errorMessage)) {
            ok = false;
            return false;
        }
        for (const JosekiBook::PlyEntry &extra : entries.extra) {
            if (!encodeMovesForYbb(book, extra.moves, moveText, seenMove16, record, errorMessage)) {
                ok = false;
                return false;
            }
        }
        if (record.moveCount > 0) records.push_back(std::move(record));
        return true;
    });
    if (!ok) return false;
    if (isCanceled(cancel)) {
        canceled = true;
        return false;
    }

    std::sort(records.begin(), records.end(), [](const EncodedYbbRecord &a, const EncodedYbbRecord &b) {
        return std::memcmp(a.packed.data(), b.packed.data(), a.packed.size()) < 0;
    });
    for (size_t i = 1; i < records.size(); ++i) {
        if (std::memcmp(records[i - 1].packed.data(), records[i].packed.data(), records[i].packed.size()) == 0) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "重複する局面が含まれているため .ybb 形式で保存できませんでした。"));
            return false;
        }
    }
    return true;
}

bool loadYbbRecord(QFile &file, const uchar *mappedBase, const YbbHeader &header, const QString &filePath,
                   const unsigned char *rec,
                   bool &hasPrevious, YaneuraouPacked::PackedSfen &previousPacked, std::uint64_t &totalMoves,
                   std::uint64_t &rawMovesRead, QByteArray &movesBuffer, QByteArray &sfenKey,
                   std::vector<DecodedYbbMove> &decoded, QSet<quint32> &seenMoveCodes,
                   JosekiBook::Builder &builder, QString &errorMessage)
{
    YaneuraouPacked::PackedSfen packed{};
    std::memcpy(packed.data(), rec, packed.size());
    const std::uint64_t movesOffset = readU64Le(rec + 32);
    const std::uint16_t rawPly = readU16Le(rec + 40);
    const std::uint16_t moveCount = readU16Le(rec + 42);

    if (hasPrevious && std::memcmp(previousPacked.data(), packed.data(), packed.size()) >= 0) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックスが昇順に並んでいません。\nファイル: %1")).arg(filePath);
        return false;
    }
    previousPacked = packed;
    hasPrevious = true;

    if (moveCount > kMaxYbbMovesPerPosition
        || static_cast<std::uint64_t>(moveCount) > static_cast<std::uint64_t>(JosekiBookLimits::kMaxBookMoves) - rawMovesRead) {
        errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
        return false;
    }
    rawMovesRead += moveCount;

    const std::uint64_t movesBytes = static_cast<std::uint64_t>(moveCount) * header.moveRecordSize();
    if (movesOffset > header.movesAreaSize || movesBytes > header.movesAreaSize - movesOffset) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルの指し手データの位置が不正です。\nファイル: %1")).arg(filePath);
        return false;
    }
    if (!YaneuraouPacked::unpackToSfenKey(packed, sfenKey)) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルの局面データが破損しています。\nファイル: %1")).arg(filePath);
        return false;
    }
    if (moveCount == 0) return true;

    const qint64 movesPos = static_cast<qint64>(header.movesBase + movesOffset);
    const char *movesData = nullptr;
    if (mappedBase) {
        movesData = reinterpret_cast<const char *>(mappedBase + movesPos);
    } else {
        movesBuffer.resize(static_cast<qsizetype>(movesBytes));
        if (!JosekiRegularFile::readExactAt(file, movesPos, movesBuffer.data(), static_cast<qint64>(movesBytes))) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "バイナリ定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
            return false;
        }
        movesData = movesBuffer.constData();
    }
    if (!decodeYbbMoveBlock(movesData, moveCount, header.hasDepth, true, decoded)) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルの指し手データが破損しています。\nファイル: %1")).arg(filePath);
        return false;
    }

    JosekiBook::MoveList moveList;
    moveList.reserve(static_cast<qsizetype>(decoded.size()));
    seenMoveCodes.clear();

    for (const DecodedYbbMove &dm : decoded) {
        const quint32 code = builder.encodeMoveBytes(dm.moveText);
        if (seenMoveCodes.contains(code)) continue;
        seenMoveCodes.insert(code);
        if (++totalMoves > static_cast<std::uint64_t>(JosekiBookLimits::kMaxBookMoves)) {
            errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
            return false;
        }
        JosekiBook::StoredMove stored;
        stored.move = code;
        stored.value = static_cast<qint32>(dm.value);
        stored.depth = static_cast<qint32>(dm.depth);
        moveList.append(stored);
    }
    if (moveList.isEmpty()) return true;

    if (!builder.insertUniquePosition(sfenKey, rawPly == 0 ? 1 : static_cast<int>(rawPly), std::move(moveList))) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルに重複する局面が含まれています。\nファイル: %1")).arg(filePath);
        return false;
    }
    return true;
}

} // namespace

// ============================================================
// YaneuraouBinBookCodec
// ============================================================

bool YaneuraouBinBookCodec::hasYbbMagic(const QString &filePath)
{
    QFile file;
    qint64 size = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, 0, file, size, nullptr)) return false;
    if (size < static_cast<qint64>(sizeof(kYbbMagic))) return false;
    char magic[16]{};
    return JosekiRegularFile::readExact(file, magic, static_cast<qint64>(sizeof(magic)))
           && std::memcmp(magic, kYbbMagic, sizeof(kYbbMagic)) == 0;
}

JosekiLoadResult YaneuraouBinBookCodec::openOnTheFly(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    auto file = std::make_unique<QFile>();
    qint64 fileSizeSigned = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, 0, *file, fileSizeSigned, &result.errorMessage)) {
        return result;
    }

    YbbHeader header;
    if (!readAndValidateYbbHeader(*file, static_cast<std::uint64_t>(fileSizeSigned), filePath,
                                  false, header, result.errorMessage)) {
        return result;
    }

    constexpr std::uint64_t kSampleCount = 16;
    if (header.recordCount > 1u) {
        std::array<unsigned char, kYbbIndexRecordSize> prevRec{};
        std::array<unsigned char, kYbbIndexRecordSize> curRec{};
        const std::uint64_t steps = std::min(header.recordCount - 1u, kSampleCount);
        if (!JosekiRegularFile::readExactAt(*file, static_cast<qint64>(kYbbHeaderSize),
                                            reinterpret_cast<char *>(prevRec.data()),
                                            static_cast<qint64>(kYbbIndexRecordSize))) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "バイナリ定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
            return result;
        }
        for (std::uint64_t s = 1; s <= steps; ++s) {
            if (isCanceled(cancel)) {
                result.canceled = true;
                return result;
            }
            const std::uint64_t idx = ((header.recordCount - 1u) * s) / steps;
            const qint64 offset = static_cast<qint64>(kYbbHeaderSize + idx * kYbbIndexRecordSize);
            if (!JosekiRegularFile::readExactAt(*file, offset, reinterpret_cast<char *>(curRec.data()),
                                                static_cast<qint64>(kYbbIndexRecordSize))) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
                return result;
            }
            if (std::memcmp(prevRec.data(), curRec.data(), 32) >= 0) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルのインデックスが昇順に並んでいません。\nファイル: %1")).arg(filePath);
                return result;
            }
            prevRec = curRec;
        }
    }

    result.readOnlySource = std::make_shared<YbbOnTheFlyBookSource>(std::move(file), header);
    result.success = true;
    qCInfo(lcKifu) << "Opened YBB on-the-fly with" << header.recordCount << "positions:" << filePath;
    return result;
}

JosekiLoadResult YaneuraouBinBookCodec::load(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QFile file;
    qint64 fileSizeSigned = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, JosekiBookLimits::kMaxBookBytes, file, fileSizeSigned,
                                         &result.errorMessage)) {
        return result;
    }

    YbbHeader header;
    if (!readAndValidateYbbHeader(file, static_cast<std::uint64_t>(fileSizeSigned), filePath,
                                  true, header, result.errorMessage)) {
        return result;
    }

    JosekiBook::Builder builder(result.book);
    builder.reservePositions(static_cast<qsizetype>(header.recordCount));

    YaneuraouPacked::PackedSfen previousPacked{};
    bool hasPrevious = false;
    std::uint64_t totalMoves = 0;
    std::uint64_t rawMovesRead = 0;
    std::uint64_t nextCancelCheck = kCancelRawMoveInterval;
    QByteArray indexChunk;
    QByteArray movesBuffer;
    QByteArray sfenKey;
    std::vector<DecodedYbbMove> decoded;
    QSet<quint32> seenMoveCodes;

    // 可能ならファイル全体を mmap して毎局面の seek + read syscall を省く
    uchar *mappedBase = fileSizeSigned > 0 ? file.map(0, fileSizeSigned) : nullptr;
    const auto unmapGuard = qScopeGuard([&]() {
        if (mappedBase) file.unmap(mappedBase);
    });

    std::uint64_t recordIndex = 0;
    while (recordIndex < header.recordCount) {
        if (isCanceled(cancel)) {
            result.book.clear();
            result.canceled = true;
            return result;
        }

        const std::uint64_t batchCount = std::min(kIndexChunkRecords, header.recordCount - recordIndex);
        const std::uint64_t chunkBytes = batchCount * kYbbIndexRecordSize;
        const qint64 indexPos = static_cast<qint64>(kYbbHeaderSize + recordIndex * kYbbIndexRecordSize);
        const unsigned char *chunkPtr = nullptr;
        if (mappedBase) {
            chunkPtr = mappedBase + indexPos;
        } else {
            indexChunk.resize(static_cast<qsizetype>(chunkBytes));
            if (!JosekiRegularFile::readExactAt(file, indexPos, indexChunk.data(), static_cast<qint64>(chunkBytes))) {
                result.book.clear();
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
                return result;
            }
            chunkPtr = reinterpret_cast<const unsigned char *>(indexChunk.constData());
        }

        for (std::uint64_t i = 0; i < batchCount; ++i) {
            if ((((recordIndex + i) & 0x3FFu) == 0 || rawMovesRead >= nextCancelCheck) && isCanceled(cancel)) {
                result.book.clear();
                result.canceled = true;
                return result;
            }
            if (rawMovesRead >= nextCancelCheck) {
                nextCancelCheck = rawMovesRead + kCancelRawMoveInterval;
            }
            const auto *rec = chunkPtr + static_cast<qsizetype>(i * kYbbIndexRecordSize);
            if (!loadYbbRecord(file, mappedBase, header, filePath, rec, hasPrevious, previousPacked, totalMoves,
                               rawMovesRead, movesBuffer, sfenKey, decoded, seenMoveCodes, builder,
                               result.errorMessage)) {
                result.book.clear();
                return result;
            }
        }
        recordIndex += batchCount;
    }

    result.success = true;
    qCInfo(lcKifu) << "Parsed" << result.book.positionCount() << "positions from YBB" << filePath;
    return result;
}

JosekiSaveResult YaneuraouBinBookCodec::save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    JosekiSaveResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    std::vector<EncodedYbbRecord> records;
    if (!collectYbbRecords(book, cancel, records, result.canceled, result.errorMessage)) {
        return result;
    }

    ChunkedSaveFileWriter writer(filePath, cancel);
    if (!writer.open(QIODevice::WriteOnly)) {
        result.canceled = writer.isCanceled();
        result.errorMessage = writer.errorMessage();
        return result;
    }

    QByteArray &out = writer.buffer();
    // 1. Header (32 bytes)
    out.append(kYbbMagic, static_cast<qsizetype>(sizeof(kYbbMagic)));
    appendU64Le(out, records.size());
    appendU64Le(out, kYbbFlagMoveDepth);

    // 2. Index Section (44 bytes * record_count)
    std::uint64_t movesOffset = 0;
    for (const EncodedYbbRecord &record : records) {
        out.append(reinterpret_cast<const char *>(record.packed.data()), static_cast<qsizetype>(record.packed.size()));
        appendU64Le(out, movesOffset);
        appendU16Le(out, record.ply);
        appendU16Le(out, record.moveCount);
        movesOffset += static_cast<std::uint64_t>(record.movesBlob.size());
        if (!writer.flushIfNeeded()) {
            result.canceled = writer.isCanceled();
            result.errorMessage = writer.errorMessage();
            return result;
        }
    }

    // 3. Moves Section
    for (const EncodedYbbRecord &record : records) {
        out.append(record.movesBlob);
        if (!writer.flushIfNeeded()) {
            result.canceled = writer.isCanceled();
            result.errorMessage = writer.errorMessage();
            return result;
        }
    }

    if (!writer.commit()) {
        result.canceled = writer.isCanceled();
        result.errorMessage = writer.errorMessage();
        return result;
    }

    result.success = true;
    result.savedCount = static_cast<int>(records.size());
    return result;
}
