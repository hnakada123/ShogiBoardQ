/// @file yaneuraoubinbookcodec.cpp
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の読み込み・保存コーデックの実装

#include "yaneuraoubinbookcodec.h"

#include "boundedcache.h"
#include "logcategories.h"
#include "packedsfen.h"
#include "sfenutils.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr char kYbbMagic[16] = "YANE-BINBOOK-V1";
constexpr std::uint64_t kYbbHeaderSize = 32;
constexpr std::uint64_t kYbbIndexRecordSize = 44;
constexpr std::uint64_t kYbbFlagMoveDepth = 1ULL;
constexpr std::uint64_t kYbbKnownFlags = kYbbFlagMoveDepth;

constexpr qint64 kMaxBookBytes = 512LL * 1024 * 1024;
constexpr std::uint64_t kMaxBookPositions = 4'000'000;
constexpr std::uint64_t kMaxBookMoves = 16'000'000;
constexpr std::uint64_t kIndexChunkRecords = 4096;
constexpr std::size_t kOnTheFlyCacheCapacity = 1024;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

std::uint16_t readU16Le(const unsigned char *p)
{
    return static_cast<std::uint16_t>(static_cast<unsigned>(p[0]) | (static_cast<unsigned>(p[1]) << 8));
}

std::int16_t readI16Le(const unsigned char *p)
{
    return static_cast<std::int16_t>(readU16Le(p));
}

std::uint64_t readU64Le(const unsigned char *p)
{
    std::uint64_t value = 0;
    for (int i = 7; i >= 0; --i) {
        value = (value << 8) | static_cast<std::uint64_t>(p[i]);
    }
    return value;
}

void appendU16Le(QByteArray &out, std::uint16_t value)
{
    out.append(static_cast<char>(value & 0xFFu));
    out.append(static_cast<char>((value >> 8) & 0xFFu));
}

void appendI16Le(QByteArray &out, std::int16_t value)
{
    appendU16Le(out, static_cast<std::uint16_t>(value));
}

void appendU64Le(QByteArray &out, std::uint64_t value)
{
    for (int i = 0; i < 8; ++i) {
        out.append(static_cast<char>((value >> (i * 8)) & 0xFFu));
    }
}

bool readExact(QFile &file, char *dest, qint64 length)
{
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

class YbbOnTheFlyBookSource final : public JosekiBookSource
{
public:
    YbbOnTheFlyBookSource(std::unique_ptr<QFile> file, std::uint64_t recordCount,
                          std::uint64_t movesBase, std::uint64_t movesAreaSize, bool hasDepth)
        : m_file(std::move(file))
        , m_recordCount(recordCount)
        , m_movesBase(movesBase)
        , m_movesAreaSize(movesAreaSize)
        , m_hasDepth(hasDepth)
        , m_cache(kOnTheFlyCacheCapacity)
    {
    }

    bool isEmpty() const override { return m_recordCount == 0u; }

    std::optional<int> positionCount() const override
    {
        if (m_recordCount > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            return std::numeric_limits<int>::max();
        }
        return static_cast<int>(m_recordCount);
    }

    bool contains(const QString &sfen) const override
    {
        return !lookup(sfenKeyOf(sfen)).moves.isEmpty();
    }

    QString registeredSfen(const QString &sfen) const override
    {
        const QByteArray key = sfenKeyOf(sfen);
        const CachedEntry entry = lookup(key);
        if (entry.moves.isEmpty()) return QString();
        return QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(entry.ply);
    }

    QList<int> registeredPlies(const QString &sfen) const override
    {
        const CachedEntry entry = lookup(sfenKeyOf(sfen));
        if (entry.moves.isEmpty()) return {};
        return {entry.ply};
    }

    QList<JosekiMove> movesAt(const QString &sfen) const override
    {
        return lookup(sfenKeyOf(sfen)).moves;
    }

    QList<JosekiMove> movesAt(const Position &position) const override
    {
        return lookup(position.positionKey().toUtf8()).moves;
    }

private:
    struct CachedEntry {
        int ply = 1;
        QList<JosekiMove> moves;
    };

    static QByteArray sfenKeyOf(const QString &sfen)
    {
        return SfenUtils::normalizeSfenKey(sfen).toUtf8();
    }

    CachedEntry lookup(const QByteArray &key) const
    {
        if (m_recordCount == 0u || !m_file || key.isEmpty()) return {};

        const std::string cacheKey(key.constData(), static_cast<size_t>(key.size()));
        QMutexLocker locker(&m_mutex);
        if (const CachedEntry *cached = m_cache.find(cacheKey)) {
            return *cached;
        }

        CachedEntry entry;
        const std::optional<YaneuraouPacked::PackedSfen> target = YaneuraouPacked::packFromSfenKey(key);
        if (target) {
            std::uint64_t lo = 0;
            std::uint64_t hi = m_recordCount;
            std::array<unsigned char, kYbbIndexRecordSize> rec{};
            while (lo < hi) {
                const std::uint64_t mid = lo + (hi - lo) / 2u;
                const qint64 offset = static_cast<qint64>(kYbbHeaderSize + mid * kYbbIndexRecordSize);
                if (!JosekiRegularFile::readExactAt(*m_file, offset,
                                                    reinterpret_cast<char *>(rec.data()),
                                                    static_cast<qint64>(kYbbIndexRecordSize))) {
                    break;
                }
                const int cmp = std::memcmp(rec.data(), target->data(), target->size());
                if (cmp < 0) {
                    lo = mid + 1u;
                } else if (cmp > 0) {
                    hi = mid;
                } else {
                    const std::uint64_t movesOffset = readU64Le(rec.data() + 32);
                    const std::uint16_t rawPly = readU16Le(rec.data() + 40);
                    const std::uint16_t moveCount = readU16Le(rec.data() + 42);
                    const std::uint64_t moveRecSize = m_hasDepth ? 6u : 4u;
                    const std::uint64_t movesBytes = static_cast<std::uint64_t>(moveCount) * moveRecSize;
                    if (moveCount > 0u && movesOffset <= m_movesAreaSize
                        && movesBytes <= m_movesAreaSize - movesOffset) {
                        QByteArray buf(static_cast<qsizetype>(movesBytes), Qt::Uninitialized);
                        const qint64 movesPos = static_cast<qint64>(m_movesBase + movesOffset);
                        if (JosekiRegularFile::readExactAt(*m_file, movesPos, buf.data(), buf.size())) {
                            entry.ply = (rawPly == 0u) ? 1 : static_cast<int>(rawPly);
                            entry.moves.reserve(moveCount);
                            QSet<QString> seen;
                            QByteArray moveText;
                            moveText.reserve(8);
                            for (std::uint16_t m = 0; m < moveCount; ++m) {
                                const auto *mp = reinterpret_cast<const unsigned char *>(buf.constData())
                                                 + static_cast<qsizetype>(m * moveRecSize);
                                const std::uint16_t move16 = readU16Le(mp);
                                const std::int16_t eval = readI16Le(mp + 2);
                                const std::uint16_t depth = m_hasDepth ? readU16Le(mp + 4) : 0u;
                                moveText.clear();
                                if (!YaneuraouPacked::appendDecodedMove16(move16, moveText)) continue;
                                const QString usi = QString::fromLatin1(moveText);
                                if (seen.contains(usi)) continue;
                                seen.insert(usi);

                                JosekiMove jm;
                                jm.move = usi;
                                jm.value = static_cast<int>(eval);
                                jm.depth = static_cast<int>(depth);
                                entry.moves.append(std::move(jm));
                            }
                        }
                    }
                    break;
                }
            }
        }

        m_cache.put(cacheKey, entry);
        return entry;
    }

    mutable QMutex m_mutex;
    mutable std::unique_ptr<QFile> m_file;
    std::uint64_t m_recordCount = 0;
    std::uint64_t m_movesBase = 0;
    std::uint64_t m_movesAreaSize = 0;
    bool m_hasDepth = false;
    mutable BoundedCache<std::string, CachedEntry, CacheEvictionPolicy::Lru> m_cache;
};

} // namespace

bool YaneuraouBinBookCodec::hasYbbMagic(const QString &filePath)
{
    QFile file;
    qint64 size = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, 0, file, size, nullptr)) return false;
    if (size < static_cast<qint64>(sizeof(kYbbMagic))) return false;
    char magic[16]{};
    return readExact(file, magic, static_cast<qint64>(sizeof(magic)))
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
    const auto fileSize = static_cast<std::uint64_t>(fileSizeSigned);

    if (fileSize < kYbbHeaderSize) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王バイナリ定跡フォーマット(YANE-BINBOOK-V1)ではありません。\n"
            "ファイル: %1")).arg(filePath);
        return result;
    }

    std::array<unsigned char, kYbbHeaderSize> header{};
    if (!JosekiRegularFile::readExactAt(*file, 0, reinterpret_cast<char *>(header.data()),
                                        static_cast<qint64>(kYbbHeaderSize))
        || std::memcmp(header.data(), kYbbMagic, sizeof(kYbbMagic)) != 0) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王バイナリ定跡フォーマット(YANE-BINBOOK-V1)ではありません。\n"
            "ファイル: %1")).arg(filePath);
        return result;
    }

    const std::uint64_t recordCount = readU64Le(header.data() + 16);
    const std::uint64_t flags = readU64Le(header.data() + 24);
    if ((flags & ~kYbbKnownFlags) != 0u) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "未対応のフラグ（0x%1）を含むバイナリ定跡ファイルです。\nファイル: %2"))
                                  .arg(QString::number(flags, 16), filePath);
        return result;
    }
    if (recordCount > (std::numeric_limits<std::uint64_t>::max() - kYbbHeaderSize) / kYbbIndexRecordSize) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックス領域が破損しています。\nファイル: %1")).arg(filePath);
        return result;
    }

    const std::uint64_t movesBase = kYbbHeaderSize + recordCount * kYbbIndexRecordSize;
    if (fileSize < movesBase) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックス領域が破損しています。\nファイル: %1")).arg(filePath);
        return result;
    }

    // 先頭サンプルおよび等間隔サンプルでインデックス昇順を軽く検証する
    constexpr std::uint64_t kSampleCount = 16;
    if (recordCount > 1u) {
        std::array<unsigned char, kYbbIndexRecordSize> prevRec{};
        std::array<unsigned char, kYbbIndexRecordSize> curRec{};
        const std::uint64_t steps = std::min(recordCount - 1u, kSampleCount);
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
            const std::uint64_t idx = ((recordCount - 1u) * s) / steps;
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

    const bool hasDepth = (flags & kYbbFlagMoveDepth) != 0u;
    const std::uint64_t movesAreaSize = fileSize - movesBase;
    result.readOnlySource = std::make_shared<YbbOnTheFlyBookSource>(
        std::move(file), recordCount, movesBase, movesAreaSize, hasDepth);
    result.success = true;
    qCInfo(lcKifu) << "Opened YBB on-the-fly with" << recordCount << "positions:" << filePath;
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
    if (!JosekiRegularFile::openReadOnly(filePath, kMaxBookBytes, file, fileSizeSigned, &result.errorMessage)) {
        return result;
    }
    const auto fileSize = static_cast<std::uint64_t>(fileSizeSigned);

    // ヘッダー (32 bytes)
    if (fileSize < kYbbHeaderSize) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王バイナリ定跡フォーマット(YANE-BINBOOK-V1)ではありません。\n"
            "ファイル: %1")).arg(filePath);
        return result;
    }
    std::array<unsigned char, kYbbHeaderSize> header{};
    if (!readExact(file, reinterpret_cast<char *>(header.data()), static_cast<qint64>(kYbbHeaderSize))
        || std::memcmp(header.data(), kYbbMagic, sizeof(kYbbMagic)) != 0) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王バイナリ定跡フォーマット(YANE-BINBOOK-V1)ではありません。\n"
            "ファイル: %1")).arg(filePath);
        return result;
    }

    const std::uint64_t recordCount = readU64Le(header.data() + 16);
    const std::uint64_t flags = readU64Le(header.data() + 24);
    if ((flags & ~kYbbKnownFlags) != 0) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "未対応のフラグ（0x%1）を含むバイナリ定跡ファイルです。\nファイル: %2"))
                                  .arg(QString::number(flags, 16), filePath);
        return result;
    }
    if (recordCount > kMaxBookPositions) {
        result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
        return result;
    }
    if (recordCount > (std::numeric_limits<std::uint64_t>::max() - kYbbHeaderSize) / kYbbIndexRecordSize) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックス領域が破損しています。\nファイル: %1")).arg(filePath);
        return result;
    }

    const std::uint64_t movesBase = kYbbHeaderSize + recordCount * kYbbIndexRecordSize;
    if (fileSize < movesBase) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "バイナリ定跡ファイルのインデックス領域が破損しています。\nファイル: %1")).arg(filePath);
        return result;
    }
    const std::uint64_t movesAreaSize = fileSize - movesBase;
    const bool hasDepth = (flags & kYbbFlagMoveDepth) != 0;
    const std::uint64_t moveRecordSize = hasDepth ? 6u : 4u;

    result.book.m_positions.reserve(static_cast<qsizetype>(recordCount));

    YaneuraouPacked::PackedSfen previousPacked{};
    bool hasPrevious = false;
    std::uint64_t totalMoves = 0;

    QByteArray indexChunk;
    QByteArray movesBuffer;
    QByteArray sfenKey;
    QByteArray moveText;
    moveText.reserve(8);
    QSet<quint32> seenMoveCodes;

    std::uint64_t recordIndex = 0;
    while (recordIndex < recordCount) {
        if (isCanceled(cancel)) {
            result.book.clear();
            result.canceled = true;
            return result;
        }

        const std::uint64_t batchCount = std::min(kIndexChunkRecords, recordCount - recordIndex);
        const std::uint64_t chunkBytes = batchCount * kYbbIndexRecordSize;
        indexChunk.resize(static_cast<qsizetype>(chunkBytes));
        const qint64 indexPos = static_cast<qint64>(kYbbHeaderSize + recordIndex * kYbbIndexRecordSize);
        if (!file.seek(indexPos) || !readExact(file, indexChunk.data(), static_cast<qint64>(chunkBytes))) {
            result.book.clear();
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "バイナリ定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
            return result;
        }

        for (std::uint64_t i = 0; i < batchCount; ++i) {
            if (((recordIndex + i) & 0x3FFu) == 0 && isCanceled(cancel)) {
                result.book.clear();
                result.canceled = true;
                return result;
            }

            const auto *rec = reinterpret_cast<const unsigned char *>(indexChunk.constData())
                              + static_cast<qsizetype>(i * kYbbIndexRecordSize);
            YaneuraouPacked::PackedSfen packed{};
            std::memcpy(packed.data(), rec, packed.size());
            const std::uint64_t movesOffset = readU64Le(rec + 32);
            const std::uint16_t rawPly = readU16Le(rec + 40);
            const std::uint16_t moveCount = readU16Le(rec + 42);

            if (hasPrevious && std::memcmp(previousPacked.data(), packed.data(), packed.size()) >= 0) {
                result.book.clear();
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルのインデックスが昇順に並んでいません。\nファイル: %1")).arg(filePath);
                return result;
            }
            previousPacked = packed;
            hasPrevious = true;

            const std::uint64_t movesBytes = static_cast<std::uint64_t>(moveCount) * moveRecordSize;
            if (movesOffset > movesAreaSize || movesBytes > movesAreaSize - movesOffset) {
                result.book.clear();
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルの指し手データの位置が不正です。\nファイル: %1")).arg(filePath);
                return result;
            }

            if (!YaneuraouPacked::unpackToSfenKey(packed, sfenKey)) {
                result.book.clear();
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルの局面データが破損しています。\nファイル: %1")).arg(filePath);
                return result;
            }

            if (moveCount == 0) continue;

            movesBuffer.resize(static_cast<qsizetype>(movesBytes));
            const qint64 movesPos = static_cast<qint64>(movesBase + movesOffset);
            if (!file.seek(movesPos) || !readExact(file, movesBuffer.data(), static_cast<qint64>(movesBytes))) {
                result.book.clear();
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
                return result;
            }

            JosekiBook::MoveList moveList;
            moveList.reserve(moveCount);
            seenMoveCodes.clear();

            for (std::uint16_t m = 0; m < moveCount; ++m) {
                const auto *mp = reinterpret_cast<const unsigned char *>(movesBuffer.constData())
                                 + static_cast<qsizetype>(m * moveRecordSize);
                const std::uint16_t move16 = readU16Le(mp);
                const std::int16_t eval = readI16Le(mp + 2);
                const std::uint16_t depth = hasDepth ? readU16Le(mp + 4) : 0u;

                moveText.clear();
                if (!YaneuraouPacked::appendDecodedMove16(move16, moveText)) {
                    result.book.clear();
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "バイナリ定跡ファイルの指し手データが破損しています。\nファイル: %1")).arg(filePath);
                    return result;
                }

                const quint32 code = result.book.encodeMoveBytes(moveText);
                if (seenMoveCodes.contains(code)) continue;
                seenMoveCodes.insert(code);

                if (++totalMoves > kMaxBookMoves) {
                    result.book.clear();
                    result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
                    return result;
                }

                JosekiBook::PackedMove packedMove;
                packedMove.move = code;
                packedMove.next = 0;
                packedMove.value = static_cast<qint32>(eval);
                packedMove.depth = static_cast<qint32>(depth);
                packedMove.frequency = 0;
                packedMove.comment = 0;
                moveList.append(packedMove);
            }

            if (moveList.isEmpty()) continue;

            QByteArray keyCopy = sfenKey;
            keyCopy.squeeze();
            if (result.book.m_positions.contains(keyCopy)) {
                result.book.clear();
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "バイナリ定跡ファイルに重複する局面が含まれています。\nファイル: %1")).arg(filePath);
                return result;
            }
            JosekiBook::PositionEntries entries;
            entries.ply = (rawPly == 0) ? 1 : static_cast<int>(rawPly);
            entries.moves = std::move(moveList);
            result.book.m_positions.insert(std::move(keyCopy), std::move(entries));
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

    struct EncodedRecord {
        YaneuraouPacked::PackedSfen packed{};
        std::uint16_t ply = 1;
        std::uint16_t moveCount = 0;
        QByteArray movesBlob;
    };

    std::vector<EncodedRecord> records;
    records.reserve(static_cast<size_t>(book.m_positions.size()));

    QByteArray moveText;
    moveText.reserve(16);
    QSet<std::uint16_t> seenMove16;
    int processed = 0;

    for (auto it = book.m_positions.constBegin(); it != book.m_positions.constEnd(); ++it) {
        if ((++processed & 0x3FF) == 0 && isCanceled(cancel)) {
            result.canceled = true;
            return result;
        }

        const JosekiBook::PositionEntries &entries = it.value();
        QString packError;
        const std::optional<YaneuraouPacked::PackedSfen> packed =
            YaneuraouPacked::packFromSfenKey(it.key(), &packError);
        if (!packed) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".ybb 形式に変換できない局面が含まれています。\n局面: %1")).arg(QString::fromUtf8(it.key()));
            return result;
        }

        EncodedRecord record;
        record.packed = *packed;
        record.ply = static_cast<std::uint16_t>(qBound(1, entries.ply, 65535));
        seenMove16.clear();

        const auto appendMoves = [&](const JosekiBook::MoveList &moves) -> bool {
            for (const JosekiBook::PackedMove &packedMove : moves) {
                moveText.clear();
                book.appendMoveText(moveText, packedMove.move);
                const std::optional<std::uint16_t> move16 = YaneuraouPacked::encodeMove16Bytes(moveText);
                if (!move16) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        ".ybb 形式で表せない指し手が含まれています: %1")).arg(QString::fromUtf8(moveText));
                    return false;
                }
                if (seenMove16.contains(*move16)) continue;
                seenMove16.insert(*move16);

                if (packedMove.value < std::numeric_limits<std::int16_t>::min()
                    || packedMove.value > std::numeric_limits<std::int16_t>::max()) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        ".ybb 形式では評価値は -32768〜32767 の範囲である必要があります（値: %1）。"))
                                              .arg(packedMove.value);
                    return false;
                }
                if (packedMove.depth < 0 || packedMove.depth > std::numeric_limits<std::uint16_t>::max()) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        ".ybb 形式では探索深さは 0〜65535 の範囲である必要があります（値: %1）。"))
                                              .arg(packedMove.depth);
                    return false;
                }
                if (record.moveCount == std::numeric_limits<std::uint16_t>::max()) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "1局面の指し手数が .ybb 形式の上限（65535手）を超えています。"));
                    return false;
                }

                appendU16Le(record.movesBlob, *move16);
                appendI16Le(record.movesBlob, static_cast<std::int16_t>(packedMove.value));
                appendU16Le(record.movesBlob, static_cast<std::uint16_t>(packedMove.depth));
                ++record.moveCount;
            }
            return true;
        };

        if (!appendMoves(entries.moves)) return result;
        for (const JosekiBook::PlyEntry &extra : entries.extra) {
            if (!appendMoves(extra.moves)) return result;
        }
        if (record.moveCount == 0) continue;

        records.push_back(std::move(record));
    }

    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    std::sort(records.begin(), records.end(), [](const EncodedRecord &a, const EncodedRecord &b) {
        return std::memcmp(a.packed.data(), b.packed.data(), a.packed.size()) < 0;
    });
    for (size_t i = 1; i < records.size(); ++i) {
        if (std::memcmp(records[i - 1].packed.data(), records[i].packed.data(), records[i].packed.size()) == 0) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "重複する局面が含まれているため .ybb 形式で保存できませんでした。"));
            return result;
        }
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }

    constexpr qsizetype kChunkSize = 1 << 20;
    QByteArray out;
    out.reserve(kChunkSize + 4096);

    const auto flushChunk = [&]() -> bool {
        if (out.isEmpty()) return true;
        if (isCanceled(cancel)) {
            file.cancelWriting();
            result.canceled = true;
            return false;
        }
        const bool ok = (file.write(out) == out.size());
        out.clear();
        if (!ok) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "ファイル書き込み中にエラーが発生しました: %1")).arg(filePath);
            file.cancelWriting();
            return false;
        }
        return true;
    };

    // 1. Header (32 bytes)
    out.append(kYbbMagic, static_cast<qsizetype>(sizeof(kYbbMagic)));
    appendU64Le(out, records.size());
    appendU64Le(out, kYbbFlagMoveDepth);

    // 2. Index Section (44 bytes * record_count)
    std::uint64_t movesOffset = 0;
    for (const EncodedRecord &record : records) {
        out.append(reinterpret_cast<const char *>(record.packed.data()), static_cast<qsizetype>(record.packed.size()));
        appendU64Le(out, movesOffset);
        appendU16Le(out, record.ply);
        appendU16Le(out, record.moveCount);
        movesOffset += static_cast<std::uint64_t>(record.movesBlob.size());
        if (out.size() >= kChunkSize && !flushChunk()) return result;
    }

    // 3. Moves Section
    for (const EncodedRecord &record : records) {
        out.append(record.movesBlob);
        if (out.size() >= kChunkSize && !flushChunk()) return result;
    }

    if (!flushChunk()) return result;
    if (isCanceled(cancel)) {
        file.cancelWriting();
        result.canceled = true;
        return result;
    }

    if (!file.commit()) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }
    result.success = true;
    result.savedCount = static_cast<int>(records.size());
    return result;
}
