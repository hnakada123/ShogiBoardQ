/// @file yaneuraoubinbookcodec.cpp
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の読み込み・保存コーデックの実装

#include "yaneuraoubinbookcodec.h"

#include "logcategories.h"
#include "packedsfen.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

/// 通常のファイルだけをサイズ上限つきで安全に開く（FIFO・デバイス・TOCTOU・巨大ファイルによる OOM を防ぐ）
bool openRegularFileBounded(const QString &filePath, qint64 maxBytes, QFile &file, qint64 &outSize,
                            QString *errorMessage)
{
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(filePath).constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    struct stat opened {};
    if (::fstat(fd, &opened) != 0 || !S_ISREG(opened.st_mode)) {
        ::close(fd);
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    if (opened.st_size < 0 || (maxBytes > 0 && opened.st_size > maxBytes)) {
        ::close(fd);
        if (errorMessage) {
            *errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                                .arg(maxBytes / (1024 * 1024))
                                .arg(filePath);
        }
        return false;
    }
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    outSize = static_cast<qint64>(opened.st_size);
    return true;
#else
    const QFileInfo info(filePath);
    if (!info.isFile()) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    const qint64 size = info.size();
    if (size < 0 || (maxBytes > 0 && size > maxBytes)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                                .arg(maxBytes / (1024 * 1024))
                                .arg(filePath);
        }
        return false;
    }
    file.setFileName(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        }
        return false;
    }
    outSize = size;
    return true;
#endif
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

} // namespace

bool YaneuraouBinBookCodec::hasYbbMagic(const QString &filePath)
{
    QFile file;
    qint64 size = 0;
    if (!openRegularFileBounded(filePath, 0, file, size, nullptr)) return false;
    if (size < static_cast<qint64>(sizeof(kYbbMagic))) return false;
    char magic[16]{};
    return readExact(file, magic, static_cast<qint64>(sizeof(magic)))
           && std::memcmp(magic, kYbbMagic, sizeof(kYbbMagic)) == 0;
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
    if (!openRegularFileBounded(filePath, kMaxBookBytes, file, fileSizeSigned, &result.errorMessage)) {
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
