/// @file yaneuraoubinbookcodec.cpp
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の読み込み・保存コーデックの実装

#include "yaneuraoubinbookcodec.h"

#include "josekibookio.h"
#include "logcategories.h"
#include "packedsfen.h"
#include "yaneuraoubinbookformat.h"
#include "yaneuraoubinbookonthefly.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QScopeGuard>
#include <QSet>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace {

using namespace JosekiBinary;
using namespace YaneuraouYbbFormat;

constexpr std::uint64_t kIndexChunkRecords = 4096;
constexpr std::uint64_t kCancelRawMoveInterval = 4096;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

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
        if (record.moveCount >= static_cast<std::uint16_t>(JosekiBookLimits::kMaxMovesPerPosition)) {
            errorMessage = QCoreApplication::translate(
                               "JosekiBook",
                               "1局面の指し手数が .ybb 形式の上限（%1手）を超えています。")
                               .arg(JosekiBookLimits::kMaxMovesPerPosition);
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

    if (moveCount > static_cast<std::uint16_t>(JosekiBookLimits::kMaxMovesPerPosition)
        || static_cast<std::uint64_t>(moveCount) > static_cast<std::uint64_t>(JosekiBookLimits::kMaxBookMoves) - rawMovesRead) {
        errorMessage = JosekiBookLimits::entryLimitExceededMessage(filePath);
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
            errorMessage = JosekiBookLimits::entryLimitExceededMessage(filePath);
            return false;
        }
        JosekiBook::StoredMove stored;
        stored.move = code;
        stored.value = static_cast<qint32>(dm.value);
        stored.depth = static_cast<qint32>(dm.depth);
        moveList.append(stored);
    }
    if (moveList.isEmpty()) return true;

    if (!builder.addPosition(sfenKey, rawPly == 0 ? 1 : static_cast<int>(rawPly), std::move(moveList),
                             JosekiBook::Builder::DuplicatePolicy::Reject)) {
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
    return YaneuraouYbbOnTheFly::open(filePath, cancel);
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
