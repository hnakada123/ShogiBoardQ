/// @file shogiguibookcodec.cpp
/// @brief ShogiGUI 定跡形式（.sbk / Protocol Buffers）の読み込み・保存コーデックの実装

#include "shogiguibookcodec.h"

#include "logcategories.h"
#include "sbkmove.h"
#include "usimove.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

constexpr qint64 kMaxBookBytes = 512LL * 1024 * 1024;
constexpr qint64 kReadChunkBytes = 4LL * 1024 * 1024;
constexpr qint64 kMaxBookPositions = 4'000'000;
constexpr qint64 kMaxBookMoves = 16'000'000;

constexpr std::uint32_t kWireVarint = 0u;
constexpr std::uint32_t kWireFixed64 = 1u;
constexpr std::uint32_t kWireLengthDelimited = 2u;
constexpr std::uint32_t kWireFixed32 = 5u;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

// ============================================================
// 安全な通常ファイル読み込み（上限・キャンセル対応）
// ============================================================

bool readRegularFileBounded(const QString &filePath, qint64 maxBytes, const CancelFlag &cancel,
                            QByteArray &out, bool &canceled, QString &errorMessage)
{
    out.clear();
    canceled = false;

    QFile file;
    qint64 fileSize = 0;
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(filePath).constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return false;
    }
    struct stat opened {};
    if (::fstat(fd, &opened) != 0 || !S_ISREG(opened.st_mode)) {
        ::close(fd);
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return false;
    }
    if (opened.st_size < 0 || opened.st_size > maxBytes) {
        ::close(fd);
        errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                           .arg(maxBytes / (1024 * 1024))
                           .arg(filePath);
        return false;
    }
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return false;
    }
    fileSize = static_cast<qint64>(opened.st_size);
#else
    const QFileInfo info(filePath);
    if (!info.isFile()) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return false;
    }
    fileSize = info.size();
    if (fileSize < 0 || fileSize > maxBytes) {
        errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                           .arg(maxBytes / (1024 * 1024))
                           .arg(filePath);
        return false;
    }
    file.setFileName(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return false;
    }
#endif

    out.reserve(static_cast<qsizetype>(fileSize));
    qint64 totalRead = 0;
    while (!file.atEnd()) {
        if (isCanceled(cancel)) {
            out.clear();
            canceled = true;
            return false;
        }
        const qint64 remainingAllowance = (maxBytes - totalRead) + 1;
        const qint64 toRead = std::min(kReadChunkBytes, remainingAllowance);
        const QByteArray chunk = file.read(toRead);
        if (chunk.isEmpty()) {
            if (file.error() != QFileDevice::NoError) {
                out.clear();
                errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "ShogiGUI定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
                return false;
            }
            break;
        }
        totalRead += chunk.size();
        if (totalRead > maxBytes) {
            out.clear();
            errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                               .arg(maxBytes / (1024 * 1024))
                               .arg(filePath);
            return false;
        }
        out.append(chunk);
    }
    return true;
}

// ============================================================
// 軽量 Protobuf ワイヤーリーダー / ライター
// ============================================================

struct ProtoReader {
    const std::uint8_t *data = nullptr;
    qsizetype size = 0;
    qsizetype pos = 0;

    bool atEnd() const { return pos >= size; }

    bool readVarint(std::uint64_t &out)
    {
        std::uint64_t value = 0;
        for (int i = 0; i < 10; ++i) {
            if (pos >= size) return false;
            const std::uint8_t byte = data[pos++];
            if (i == 9 && byte > 0x01u) return false;
            value |= static_cast<std::uint64_t>(byte & 0x7Fu) << (i * 7);
            if ((byte & 0x80u) == 0u) {
                out = value;
                return true;
            }
        }
        return false;
    }

    bool readTag(std::uint32_t &fieldNumber, std::uint32_t &wireType)
    {
        std::uint64_t raw = 0;
        if (!readVarint(raw)) return false;
        if (raw == 0u || raw > std::numeric_limits<std::uint32_t>::max()) return false;
        fieldNumber = static_cast<std::uint32_t>(raw >> 3);
        wireType = static_cast<std::uint32_t>(raw & 0x7u);
        return fieldNumber != 0u;
    }

    bool readInt32(std::int32_t &out)
    {
        std::uint64_t raw = 0;
        if (!readVarint(raw)) return false;
        out = static_cast<std::int32_t>(static_cast<std::uint32_t>(raw));
        return true;
    }

    bool readLengthDelimited(ProtoReader &sub)
    {
        std::uint64_t len = 0;
        if (!readVarint(len)) return false;
        const std::uint64_t remaining = static_cast<std::uint64_t>(size - pos);
        if (len > remaining) return false;
        sub.data = data + pos;
        sub.size = static_cast<qsizetype>(len);
        sub.pos = 0;
        pos += sub.size;
        return true;
    }

    bool skipField(std::uint32_t wireType)
    {
        switch (wireType) {
        case kWireVarint: {
            std::uint64_t dummy = 0;
            return readVarint(dummy);
        }
        case kWireFixed64:
            if (size - pos < 8) return false;
            pos += 8;
            return true;
        case kWireLengthDelimited: {
            ProtoReader sub;
            return readLengthDelimited(sub);
        }
        case kWireFixed32:
            if (size - pos < 4) return false;
            pos += 4;
            return true;
        default:
            return false;
        }
    }
};

void appendVarintU64(QByteArray &out, std::uint64_t value)
{
    while (value >= 0x80u) {
        out.append(static_cast<char>((value & 0x7Fu) | 0x80u));
        value >>= 7;
    }
    out.append(static_cast<char>(value));
}

void appendVarintI32(QByteArray &out, std::int32_t value)
{
    // Protobuf の int32 負数は 64bit 符号拡張の 2 の補数 varint（10 バイト）で表現する
    appendVarintU64(out, static_cast<std::uint64_t>(static_cast<std::int64_t>(value)));
}

void appendTag(QByteArray &out, std::uint32_t fieldNumber, std::uint32_t wireType)
{
    appendVarintU64(out, (static_cast<std::uint64_t>(fieldNumber) << 3) | wireType);
}

void appendInt32Field(QByteArray &out, std::uint32_t fieldNumber, std::int32_t value)
{
    appendTag(out, fieldNumber, kWireVarint);
    appendVarintI32(out, value);
}

void appendUInt64Field(QByteArray &out, std::uint32_t fieldNumber, std::uint64_t value)
{
    appendTag(out, fieldNumber, kWireVarint);
    appendVarintU64(out, value);
}

void appendLengthDelimitedField(QByteArray &out, std::uint32_t fieldNumber, const QByteArray &payload)
{
    appendTag(out, fieldNumber, kWireLengthDelimited);
    appendVarintU64(out, static_cast<std::uint64_t>(payload.size()));
    out.append(payload);
}

// ============================================================
// .sbk メッセージ中間構造（読み込み用）
// ============================================================

struct RawSbkMove {
    std::int32_t move = 0;
    std::int32_t weight = 0;
    std::int32_t nextStateId = 0; // Protobuf の既定値は 0（ShogiHome は 0 を省略する場合がある）
};

struct RawSbkState {
    QByteArray positionUtf8;
    std::vector<RawSbkMove> moves;
};

bool parseSbkMove(ProtoReader &reader, RawSbkMove &out)
{
    while (!reader.atEnd()) {
        std::uint32_t field = 0;
        std::uint32_t wire = 0;
        if (!reader.readTag(field, wire)) return false;
        switch (field) {
        case 1u: // Move
            if (wire != kWireVarint || !reader.readInt32(out.move)) return false;
            break;
        case 2u: // Evaluation (enum)
            if (wire != kWireVarint) return false;
            if (!reader.skipField(wire)) return false;
            break;
        case 3u: // Weight
            if (wire != kWireVarint || !reader.readInt32(out.weight)) return false;
            break;
        case 4u: // NextStateId
            if (wire != kWireVarint || !reader.readInt32(out.nextStateId)) return false;
            break;
        default:
            if (!reader.skipField(wire)) return false;
            break;
        }
    }
    return true;
}

bool parseSbkState(ProtoReader &reader, RawSbkState &out, qint64 &totalMoves, bool &limitExceeded)
{
    while (!reader.atEnd()) {
        std::uint32_t field = 0;
        std::uint32_t wire = 0;
        if (!reader.readTag(field, wire)) return false;
        switch (field) {
        case 1u: // Id
        case 2u: // BoardKey
        case 3u: // HandKey
        case 4u: // Games
        case 5u: // WonBlack
        case 6u: // WonWhite
            if (wire != kWireVarint || !reader.skipField(wire)) return false;
            break;
        case 7u: { // Position
            if (wire != kWireLengthDelimited) return false;
            ProtoReader sub;
            if (!reader.readLengthDelimited(sub)) return false;
            out.positionUtf8 = QByteArray(reinterpret_cast<const char *>(sub.data), sub.size);
            break;
        }
        case 8u: // Comment
        case 10u: // Evals
            if (wire != kWireLengthDelimited || !reader.skipField(wire)) return false;
            break;
        case 9u: { // Moves
            if (wire != kWireLengthDelimited) return false;
            ProtoReader sub;
            if (!reader.readLengthDelimited(sub)) return false;
            if (++totalMoves > kMaxBookMoves) {
                limitExceeded = true;
                return false;
            }
            RawSbkMove move;
            if (!parseSbkMove(sub, move)) return false;
            out.moves.push_back(move);
            break;
        }
        default:
            if (!reader.skipField(wire)) return false;
            break;
        }
    }
    return true;
}

std::optional<Position> parseSbkPositionSfen(const QByteArray &positionUtf8)
{
    QString sfen = QString::fromUtf8(positionUtf8).trimmed();
    if (sfen.isEmpty()) return std::nullopt;
    if (sfen.startsWith(QLatin1String("sfen "))) sfen = sfen.mid(5).trimmed();
    if (const std::optional<Position> parsed = Position::fromSfen(sfen)) return parsed;
    // 手数が省略された 3 フィールド SFEN にも対応する
    return Position::fromSfen(sfen + QStringLiteral(" 1"));
}

} // namespace

// ============================================================
// ShogiGuiBookCodec::load
// ============================================================

JosekiLoadResult ShogiGuiBookCodec::load(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QByteArray rawData;
    bool canceled = false;
    if (!readRegularFileBounded(filePath, kMaxBookBytes, cancel, rawData, canceled, result.errorMessage)) {
        result.canceled = canceled;
        return result;
    }

    if (rawData.isEmpty()) {
        result.success = true;
        return result;
    }

    ProtoReader root;
    root.data = reinterpret_cast<const std::uint8_t *>(rawData.constData());
    root.size = rawData.size();
    root.pos = 0;

    std::vector<RawSbkState> states;
    qint64 totalMoves = 0;
    bool hasKnownField = false;
    bool limitExceeded = false;

    while (!root.atEnd()) {
        if ((states.size() & 0x3FFu) == 0u && isCanceled(cancel)) {
            result.canceled = true;
            return result;
        }
        std::uint32_t field = 0;
        std::uint32_t wire = 0;
        if (!root.readTag(field, wire)) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "このファイルはShogiGUI定跡フォーマット(.sbk)ではありません。\nファイル: %1")).arg(filePath);
            return result;
        }
        switch (field) {
        case 1u: // Author
        case 2u: // Description
            if (wire != kWireLengthDelimited || !root.skipField(wire)) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "このファイルはShogiGUI定跡フォーマット(.sbk)ではありません。\nファイル: %1")).arg(filePath);
                return result;
            }
            hasKnownField = true;
            break;
        case 3u: { // BookStates
            if (wire != kWireLengthDelimited) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "このファイルはShogiGUI定跡フォーマット(.sbk)ではありません。\nファイル: %1")).arg(filePath);
                return result;
            }
            hasKnownField = true;
            if (static_cast<qint64>(states.size()) >= kMaxBookPositions) {
                result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
                return result;
            }
            ProtoReader stateReader;
            if (!root.readLengthDelimited(stateReader)) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "ShogiGUI定跡ファイルのデータが破損しています。\nファイル: %1")).arg(filePath);
                return result;
            }
            RawSbkState state;
            if (!parseSbkState(stateReader, state, totalMoves, limitExceeded)) {
                if (limitExceeded) {
                    result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
                } else {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "ShogiGUI定跡ファイルのデータが破損しています。\nファイル: %1")).arg(filePath);
                }
                return result;
            }
            states.push_back(std::move(state));
            break;
        }
        default:
            if (!root.skipField(wire)) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "このファイルはShogiGUI定跡フォーマット(.sbk)ではありません。\nファイル: %1")).arg(filePath);
                return result;
            }
            break;
        }
    }

    if (!hasKnownField) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはShogiGUI定跡フォーマット(.sbk)ではありません。\nファイル: %1")).arg(filePath);
        return result;
    }

    // パース後は生データを解放してメモリ使用量を抑える
    rawData.clear();
    rawData.squeeze();

    const size_t stateCount = states.size();
    if (stateCount == 0) {
        result.success = true;
        return result;
    }

    // 遷移先 ID の範囲チェック（-1 は遷移先なし、0..stateCount-1 が有効）
    for (const RawSbkState &state : states) {
        for (const RawSbkMove &move : state.moves) {
            if (move.nextStateId < -1
                || (move.nextStateId >= 0 && static_cast<size_t>(move.nextStateId) >= stateCount)) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "ShogiGUI定跡ファイルの遷移先局面IDが不正です。\nファイル: %1")).arg(filePath);
                return result;
            }
        }
    }

    // BookConv / ShogiHome と同様、先頭状態の Position が空なら平手初期局面とみなす
    if (states[0].positionUtf8.isEmpty()) {
        states[0].positionUtf8 = QByteArray(Position::kHirateSfen);
    }

    std::vector<std::uint8_t> visited(stateCount, 0u);
    struct QueueFrame {
        size_t stateIndex = 0;
        Position pos;
    };
    std::deque<QueueFrame> queue;
    result.book.m_positions.reserve(static_cast<qsizetype>(stateCount));
    QSet<quint32> seenMoveCodes;
    size_t visitedCount = 0;

    for (size_t rootIndex = 0; rootIndex < stateCount; ++rootIndex) {
        if (visited[rootIndex] != 0u || states[rootIndex].positionUtf8.isEmpty()) continue;

        const std::optional<Position> rootPos = parseSbkPositionSfen(states[rootIndex].positionUtf8);
        if (!rootPos) {
            result.book.clear();
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "ShogiGUI定跡ファイルの局面データが破損しています。\nファイル: %1")).arg(filePath);
            return result;
        }

        visited[rootIndex] = 1u;
        queue.push_back(QueueFrame{rootIndex, *rootPos});

        while (!queue.empty()) {
            if ((++visitedCount & 0x3FFu) == 0u && isCanceled(cancel)) {
                result.book.clear();
                result.canceled = true;
                return result;
            }

            QueueFrame frame = std::move(queue.front());
            queue.pop_front();
            const RawSbkState &state = states[frame.stateIndex];
            if (state.moves.empty()) continue;

            const QByteArray posKey = JosekiBook::keyOf(frame.pos);
            JosekiBook::MoveList moveList;
            moveList.reserve(static_cast<qsizetype>(state.moves.size()));
            seenMoveCodes.clear();

            // 既存の同一局面があれば重複指し手を避けて追記できるようにする
            const auto existingIt = result.book.m_positions.find(posKey);
            if (existingIt != result.book.m_positions.end()) {
                for (const JosekiBook::PackedMove &existing : std::as_const(existingIt->moves)) {
                    seenMoveCodes.insert(existing.move);
                }
            }

            for (const RawSbkMove &rawMove : state.moves) {
                const std::optional<UsiMove> usiMove = SbkMove::decode(rawMove.move, frame.pos.sideToMove());
                if (!usiMove) {
                    result.book.clear();
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "ShogiGUI定跡ファイルの指し手データが破損しています。\nファイル: %1")).arg(filePath);
                    return result;
                }

                const QByteArray usiBytes = usiMove->toString().toLatin1();
                const quint32 code = result.book.encodeMoveBytes(usiBytes);
                if (!seenMoveCodes.contains(code)) {
                    seenMoveCodes.insert(code);
                    JosekiBook::PackedMove packedMove;
                    packedMove.move = code;
                    packedMove.next = 0;
                    packedMove.value = 0;
                    packedMove.depth = 0;
                    packedMove.frequency = rawMove.weight;
                    packedMove.comment = 0;
                    moveList.append(packedMove);
                }

                if (rawMove.nextStateId >= 0) {
                    const size_t nextIdx = static_cast<size_t>(rawMove.nextStateId);
                    if (visited[nextIdx] == 0u) {
                        Position nextPos = frame.pos;
                        if (!nextPos.apply(*usiMove, Position::DropRule::Lenient)) {
                            result.book.clear();
                            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                                "ShogiGUI定跡ファイルの指し手データが破損しています。\nファイル: %1")).arg(filePath);
                            return result;
                        }
                        visited[nextIdx] = 1u;
                        queue.push_back(QueueFrame{nextIdx, std::move(nextPos)});
                    }
                }
            }

            if (!moveList.isEmpty()) {
                if (existingIt != result.book.m_positions.end()) {
                    existingIt->moves.append(moveList);
                } else {
                    JosekiBook::PositionEntries entries;
                    entries.ply = frame.pos.moveNumber();
                    entries.moves = std::move(moveList);
                    result.book.m_positions.insert(posKey, std::move(entries));
                }
            }
        }
    }

    result.success = true;
    qCInfo(lcKifu) << "Parsed" << result.book.positionCount() << "positions from SBK" << filePath;
    return result;
}

// ============================================================
// ShogiGuiBookCodec::save
// ============================================================

JosekiSaveResult ShogiGuiBookCodec::save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    JosekiSaveResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    struct EncodedEdge {
        std::int32_t rawMove = 0;
        std::int32_t weight = 0;
        QByteArray nextKey;
    };
    struct BookNode {
        QByteArray key;
        int ply = 1;
        std::vector<EncodedEdge> edges;
    };

    QList<QByteArray> keys = book.m_positions.keys();
    std::sort(keys.begin(), keys.end());

    std::vector<BookNode> nodes;
    nodes.reserve(static_cast<size_t>(keys.size()));
    QHash<QByteArray, size_t> keyToNodeIndex;
    keyToNodeIndex.reserve(keys.size());

    QByteArray moveText;
    moveText.reserve(16);
    QSet<quint32> seenMoveCodes;
    int processed = 0;

    for (const QByteArray &key : std::as_const(keys)) {
        if ((++processed & 0x3FF) == 0 && isCanceled(cancel)) {
            result.canceled = true;
            return result;
        }

        const JosekiBook::PositionEntries &entries = *book.m_positions.constFind(key);
        const int ply = std::max(1, entries.ply);
        const QString fullSfen = QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(ply);
        const std::optional<Position> posOpt = Position::fromSfen(fullSfen);
        if (!posOpt) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".sbk 形式に変換できない局面が含まれています。\n局面: %1")).arg(QString::fromUtf8(key));
            return result;
        }

        BookNode node;
        node.key = key;
        node.ply = ply;
        seenMoveCodes.clear();

        const auto appendMoves = [&](const JosekiBook::MoveList &moves) -> bool {
            for (const JosekiBook::PackedMove &packedMove : moves) {
                if (seenMoveCodes.contains(packedMove.move)) continue;
                seenMoveCodes.insert(packedMove.move);

                moveText.clear();
                book.appendMoveText(moveText, packedMove.move);
                const std::optional<UsiMove> usiMove = UsiMove::parse(QString::fromUtf8(moveText));
                if (!usiMove) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        ".sbk 形式で表せない指し手が含まれています: %1")).arg(QString::fromUtf8(moveText));
                    return false;
                }
                const std::optional<std::int32_t> rawMove = SbkMove::encode(*posOpt, *usiMove);
                if (!rawMove) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        ".sbk 形式で表せない指し手が含まれています: %1")).arg(QString::fromUtf8(moveText));
                    return false;
                }
                Position nextPos = *posOpt;
                if (!nextPos.apply(*usiMove, Position::DropRule::Lenient)) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        ".sbk 形式で表せない指し手が含まれています: %1")).arg(QString::fromUtf8(moveText));
                    return false;
                }

                EncodedEdge edge;
                edge.rawMove = *rawMove;
                edge.weight = packedMove.frequency;
                edge.nextKey = JosekiBook::keyOf(nextPos);
                node.edges.push_back(std::move(edge));
            }
            return true;
        };

        if (!appendMoves(entries.moves)) return result;
        for (const JosekiBook::PlyEntry &extra : entries.extra) {
            if (!appendMoves(extra.moves)) return result;
        }
        if (node.edges.empty()) continue;

        keyToNodeIndex.insert(node.key, nodes.size());
        nodes.push_back(std::move(node));
    }

    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    // リーフ局面（遷移先が book に存在しない局面）と入次数を収集する
    const size_t bookNodeCount = nodes.size();
    std::vector<std::uint8_t> hasIncoming(bookNodeCount, 0u);
    QSet<QByteArray> leafKeySet;

    for (const BookNode &node : nodes) {
        for (const EncodedEdge &edge : node.edges) {
            const auto targetIt = keyToNodeIndex.constFind(edge.nextKey);
            if (targetIt != keyToNodeIndex.constEnd()) {
                hasIncoming[*targetIt] = 1u;
            } else {
                leafKeySet.insert(edge.nextKey);
            }
        }
    }

    QList<QByteArray> leafKeys = leafKeySet.values();
    std::sort(leafKeys.begin(), leafKeys.end());

    // ルート局面の選定:
    // 1. 平手初期局面が存在すれば必ずルートかつ先頭 (Id = 0) にする
    // 2. 遷移元の無い局面をすべてルートにする
    // 3. 閉ループのみで孤立した連結成分があれば、未到達の最初の局面をルートに追加して到達可能性を保証する
    const QByteArray hirateKey = Position::hirate().positionKey().toUtf8();
    std::vector<std::uint8_t> isRoot(bookNodeCount, 0u);
    std::vector<std::uint8_t> reached(bookNodeCount, 0u);
    std::vector<size_t> dfsStack;

    const auto markReachableFrom = [&](size_t startIdx) {
        if (reached[startIdx] != 0u) return;
        reached[startIdx] = 1u;
        dfsStack.push_back(startIdx);
        while (!dfsStack.empty()) {
            const size_t curr = dfsStack.back();
            dfsStack.pop_back();
            for (const EncodedEdge &edge : nodes[curr].edges) {
                const auto targetIt = keyToNodeIndex.constFind(edge.nextKey);
                if (targetIt != keyToNodeIndex.constEnd() && reached[*targetIt] == 0u) {
                    reached[*targetIt] = 1u;
                    dfsStack.push_back(*targetIt);
                }
            }
        }
    };

    const auto hirateIt = keyToNodeIndex.constFind(hirateKey);
    const bool hasHirate = (hirateIt != keyToNodeIndex.constEnd());
    if (hasHirate) {
        isRoot[*hirateIt] = 1u;
        markReachableFrom(*hirateIt);
    }

    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (hasIncoming[i] == 0u) {
            isRoot[i] = 1u;
            markReachableFrom(i);
        }
    }

    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (reached[i] == 0u) {
            isRoot[i] = 1u;
            markReachableFrom(i);
        }
    }

    // 書き出し順を決定（ルート局面を先頭群、平手があれば Id = 0、次に非ルート、最後にリーフ）
    const size_t totalStates = bookNodeCount + static_cast<size_t>(leafKeys.size());
    if (totalStates > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
        result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
        return result;
    }

    std::vector<size_t> emitBookOrder;
    emitBookOrder.reserve(bookNodeCount);
    if (hasHirate) emitBookOrder.push_back(*hirateIt);
    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (isRoot[i] != 0u && (!hasHirate || i != *hirateIt)) emitBookOrder.push_back(i);
    }
    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (isRoot[i] == 0u) emitBookOrder.push_back(i);
    }

    QHash<QByteArray, std::int32_t> keyToStateId;
    keyToStateId.reserve(static_cast<qsizetype>(totalStates));
    std::int32_t nextId = 0;
    for (const size_t nodeIdx : emitBookOrder) {
        keyToStateId.insert(nodes[nodeIdx].key, nextId++);
    }
    for (const QByteArray &leafKey : std::as_const(leafKeys)) {
        keyToStateId.insert(leafKey, nextId++);
    }

    // QSaveFile でアトミックに書き出す
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }

    constexpr qsizetype kChunkSize = 1 << 20;
    QByteArray out;
    out.reserve(kChunkSize + 4096);
    QByteArray stateBuf;
    QByteArray moveBuf;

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

    // proto2 の required フィールド（Author = 1, Description = 2）を明示出力して厳密な proto2 互換性を保つ
    appendLengthDelimitedField(out, 1u, QByteArray());
    appendLengthDelimitedField(out, 2u, QByteArray());

    const auto appendState = [&](std::int32_t id, const QByteArray &positionSfen,
                                 const std::vector<EncodedEdge> *edges) -> bool {
        stateBuf.clear();
        // required フィールド (Id, BoardKey=0, HandKey=0, Games=0, WonBlack=0, WonWhite=0)
        appendInt32Field(stateBuf, 1u, id);
        appendUInt64Field(stateBuf, 2u, 0u);
        appendUInt64Field(stateBuf, 3u, 0u);
        appendInt32Field(stateBuf, 4u, 0);
        appendInt32Field(stateBuf, 5u, 0);
        appendInt32Field(stateBuf, 6u, 0);

        if (!positionSfen.isEmpty()) {
            appendLengthDelimitedField(stateBuf, 7u, positionSfen);
        }

        if (edges != nullptr) {
            for (const EncodedEdge &edge : *edges) {
                moveBuf.clear();
                appendInt32Field(moveBuf, 1u, edge.rawMove);
                appendInt32Field(moveBuf, 2u, 0); // SBookMoveEvaluation::None
                appendInt32Field(moveBuf, 3u, edge.weight);
                const std::int32_t targetId = keyToStateId.value(edge.nextKey, -1);
                appendInt32Field(moveBuf, 4u, targetId);
                appendLengthDelimitedField(stateBuf, 9u, moveBuf);
            }
        }

        appendLengthDelimitedField(out, 3u, stateBuf);
        if (out.size() >= kChunkSize) {
            return flushChunk();
        }
        return true;
    };

    std::int32_t stateId = 0;
    for (const size_t nodeIdx : emitBookOrder) {
        if ((stateId & 0x3FF) == 0 && isCanceled(cancel)) {
            file.cancelWriting();
            result.canceled = true;
            return result;
        }
        const BookNode &node = nodes[nodeIdx];
        QByteArray positionSfen;
        if (isRoot[nodeIdx] != 0u) {
            positionSfen = node.key + ' ' + QByteArray::number(node.ply);
        }
        if (!appendState(stateId++, positionSfen, &node.edges)) return result;
    }

    for (qsizetype i = 0; i < leafKeys.size(); ++i) {
        if ((stateId & 0x3FF) == 0 && isCanceled(cancel)) {
            file.cancelWriting();
            result.canceled = true;
            return result;
        }
        if (!appendState(stateId++, QByteArray(), nullptr)) return result;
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
    result.savedCount = static_cast<int>(bookNodeCount);
    return result;
}
