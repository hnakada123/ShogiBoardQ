/// @file shogiguibookcodec.cpp
/// @brief ShogiGUI 定跡形式（.sbk / Protocol Buffers）の読み込み・保存コーデックの実装

#include "shogiguibookcodec.h"

#include "josekibookio.h"
#include "logcategories.h"
#include "sbkmove.h"
#include "usimove.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t kWireVarint = 0u;
constexpr std::uint32_t kWireFixed64 = 1u;
constexpr std::uint32_t kWireLengthDelimited = 2u;
constexpr std::uint32_t kWireFixed32 = 5u;
constexpr qsizetype kMaxSbkPositionSfenBytes = 512;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

// ============================================================
// ProtobufWire: 軽量 Protobuf ワイヤーリーダー / ライター
// ============================================================

namespace ProtobufWire {

struct Reader {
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

    bool readLengthDelimited(Reader &sub)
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
            Reader sub;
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

} // namespace ProtobufWire

// ============================================================
// SbkGraphCodec: .sbk メッセージ解析・グラフ復元・グラフ構築
// ============================================================

namespace SbkGraphCodec {

struct RawMove {
    std::int32_t move = 0;
    std::int32_t weight = 0;
    std::int32_t nextStateId = 0;
};

struct RawState {
    QByteArray positionUtf8;
    std::vector<RawMove> moves;
};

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

struct SaveGraph {
    std::vector<BookNode> nodes;
    QList<QByteArray> leafKeys;
    std::vector<std::uint8_t> isRoot;
    std::vector<size_t> emitBookOrder;
    QHash<QByteArray, std::int32_t> keyToStateId;
};

bool parseMove(ProtobufWire::Reader &reader, RawMove &out)
{
    while (!reader.atEnd()) {
        std::uint32_t field = 0;
        std::uint32_t wire = 0;
        if (!reader.readTag(field, wire)) return false;
        switch (field) {
        case 1u: // Move
            if (wire != kWireVarint || !reader.readInt32(out.move)) return false;
            break;
        case 2u: // Evaluation
            if (wire != kWireVarint || !reader.skipField(wire)) return false;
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

bool parseState(ProtobufWire::Reader &reader, RawState &out, qint64 &totalMoves, bool &limitExceeded)
{
    while (!reader.atEnd()) {
        std::uint32_t field = 0;
        std::uint32_t wire = 0;
        if (!reader.readTag(field, wire)) return false;
        switch (field) {
        case 1u: case 2u: case 3u: case 4u: case 5u: case 6u:
            if (wire != kWireVarint || !reader.skipField(wire)) return false;
            break;
        case 7u: {
            if (wire != kWireLengthDelimited) return false;
            ProtobufWire::Reader sub;
            if (!reader.readLengthDelimited(sub)) return false;
            if (sub.size > kMaxSbkPositionSfenBytes) return false;
            out.positionUtf8 = QByteArray(reinterpret_cast<const char *>(sub.data), sub.size);
            break;
        }
        case 8u: case 10u:
            if (wire != kWireLengthDelimited || !reader.skipField(wire)) return false;
            break;
        case 9u: {
            if (wire != kWireLengthDelimited) return false;
            ProtobufWire::Reader sub;
            if (!reader.readLengthDelimited(sub)) return false;
            if (++totalMoves > JosekiBookLimits::kMaxBookMoves) {
                limitExceeded = true;
                return false;
            }
            RawMove move;
            if (!parseMove(sub, move)) return false;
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

bool parseRootStates(const QByteArray &rawData, const QString &filePath, const CancelFlag &cancel,
                     std::vector<RawState> &states, bool &canceled, QString &errorMessage)
{
    ProtobufWire::Reader root;
    root.data = reinterpret_cast<const std::uint8_t *>(rawData.constData());
    root.size = rawData.size();

    qint64 totalMoves = 0;
    bool hasKnownField = false;
    bool limitExceeded = false;

    const auto failFormat = [&]() {
        errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはShogiGUI定跡フォーマット(.sbk)ではありません。\nファイル: %1")).arg(filePath);
        return false;
    };

    std::uint64_t fieldCounter = 0;
    while (!root.atEnd()) {
        if ((++fieldCounter & 0x3FFu) == 0u && isCanceled(cancel)) {
            canceled = true;
            return false;
        }
        std::uint32_t field = 0;
        std::uint32_t wire = 0;
        if (!root.readTag(field, wire)) return failFormat();
        switch (field) {
        case 1u:
        case 2u:
            if (wire != kWireLengthDelimited || !root.skipField(wire)) return failFormat();
            hasKnownField = true;
            break;
        case 3u: {
            if (wire != kWireLengthDelimited) return failFormat();
            hasKnownField = true;
            if (static_cast<qint64>(states.size()) >= JosekiBookLimits::kMaxBookPositions) {
                errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
                return false;
            }
            ProtobufWire::Reader stateReader;
            if (!root.readLengthDelimited(stateReader)) {
                errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "ShogiGUI定跡ファイルのデータが破損しています。\nファイル: %1")).arg(filePath);
                return false;
            }
            RawState state;
            if (!parseState(stateReader, state, totalMoves, limitExceeded)) {
                errorMessage = limitExceeded
                    ? QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath)
                    : translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "ShogiGUI定跡ファイルのデータが破損しています。\nファイル: %1")).arg(filePath);
                return false;
            }
            states.push_back(std::move(state));
            break;
        }
        default:
            if (!root.skipField(wire)) return failFormat();
            break;
        }
    }

    return hasKnownField ? true : failFormat();
}

std::optional<Position> parsePositionSfen(const QByteArray &positionUtf8)
{
    QString sfen = QString::fromUtf8(positionUtf8).trimmed();
    if (sfen.isEmpty()) return std::nullopt;
    if (sfen.startsWith(QLatin1String("sfen "))) sfen = sfen.mid(5).trimmed();
    if (const std::optional<Position> parsed = Position::fromSfen(sfen)) return parsed;
    return Position::fromSfen(sfen + QStringLiteral(" 1"));
}

bool buildBookFromStates(std::vector<RawState> &states, const QString &filePath, const CancelFlag &cancel,
                         JosekiBook &book, bool &canceled, QString &errorMessage)
{
    const size_t stateCount = states.size();
    for (const RawState &state : states) {
        for (const RawMove &move : state.moves) {
            if (move.nextStateId < -1
                || (move.nextStateId >= 0 && static_cast<size_t>(move.nextStateId) >= stateCount)) {
                errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "ShogiGUI定跡ファイルの遷移先局面IDが不正です。\nファイル: %1")).arg(filePath);
                return false;
            }
        }
    }

    if (states[0].positionUtf8.isEmpty()) states[0].positionUtf8 = QByteArray(Position::kHirateSfen);

    JosekiBook::Builder builder(book);
    builder.reservePositions(static_cast<qsizetype>(stateCount));
    std::vector<std::uint8_t> visited(stateCount, 0u);
    struct QueueFrame {
        size_t stateIndex = 0;
        Position pos;
    };
    std::deque<QueueFrame> queue;
    size_t visitedCount = 0;

    for (size_t rootIndex = 0; rootIndex < stateCount; ++rootIndex) {
        if (visited[rootIndex] != 0u || states[rootIndex].positionUtf8.isEmpty()) continue;
        const std::optional<Position> rootPos = parsePositionSfen(states[rootIndex].positionUtf8);
        if (!rootPos) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "ShogiGUI定跡ファイルの局面データが破損しています。\nファイル: %1")).arg(filePath);
            return false;
        }
        visited[rootIndex] = 1u;
        queue.push_back(QueueFrame{rootIndex, *rootPos});

        while (!queue.empty()) {
            if ((++visitedCount & 0x3FFu) == 0u && isCanceled(cancel)) {
                canceled = true;
                return false;
            }
            QueueFrame frame = std::move(queue.front());
            queue.pop_front();
            const RawState &state = states[frame.stateIndex];
            if (state.moves.empty()) continue;

            const QByteArray posKey = JosekiBook::positionKeyOf(frame.pos);
            JosekiBook::MoveList moveList;
            moveList.reserve(static_cast<qsizetype>(state.moves.size()));
            QSet<quint32> seen;

            for (const RawMove &rawMove : state.moves) {
                const std::optional<UsiMove> usiMove = SbkMove::decode(rawMove.move, frame.pos.sideToMove());
                if (!usiMove) {
                    errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "ShogiGUI定跡ファイルの指し手データが破損しています。\nファイル: %1")).arg(filePath);
                    return false;
                }
                const quint32 code = builder.encodeMoveBytes(usiMove->toString().toLatin1());
                if (!seen.contains(code)) {
                    seen.insert(code);
                    JosekiBook::StoredMove stored;
                    stored.move = code;
                    stored.frequency = rawMove.weight;
                    moveList.append(stored);
                }
                if (rawMove.nextStateId >= 0) {
                    const size_t nextIdx = static_cast<size_t>(rawMove.nextStateId);
                    if (visited[nextIdx] == 0u) {
                        Position nextPos = frame.pos;
                        if (!nextPos.apply(*usiMove, Position::DropRule::Lenient)) {
                            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                                "ShogiGUI定跡ファイルの指し手データが破損しています。\nファイル: %1")).arg(filePath);
                            return false;
                        }
                        visited[nextIdx] = 1u;
                        queue.push_back(QueueFrame{nextIdx, std::move(nextPos)});
                    }
                }
            }
            builder.addPosition(posKey, frame.pos.moveNumber(), std::move(moveList),
                                JosekiBook::Builder::DuplicatePolicy::MergePrimary);
        }
    }
    return true;
}

bool encodeNodeMoves(const JosekiBook &book, const Position &pos, const JosekiBook::MoveList &moves,
                     QByteArray &moveText, QSet<quint32> &seenMoveCodes, BookNode &node, QString &errorMessage)
{
    for (const JosekiBook::StoredMove &packedMove : moves) {
        if (seenMoveCodes.contains(packedMove.move)) continue;
        seenMoveCodes.insert(packedMove.move);

        moveText.clear();
        book.appendMoveText(moveText, packedMove.move);
        const std::optional<UsiMove> usiMove = UsiMove::parseBytes(moveText);
        const std::optional<std::int32_t> rawMove = usiMove ? SbkMove::encode(pos, *usiMove) : std::nullopt;
        Position nextPos = pos;
        if (!usiMove || !rawMove || !nextPos.apply(*usiMove, Position::DropRule::Lenient)) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".sbk 形式で表せない指し手が含まれています: %1")).arg(QString::fromUtf8(moveText));
            return false;
        }
        node.edges.push_back(EncodedEdge{*rawMove, packedMove.frequency, JosekiBook::positionKeyOf(nextPos)});
    }
    return true;
}

bool buildSaveGraph(const JosekiBook &book, const QString &filePath, const CancelFlag &cancel,
                    SaveGraph &graph, bool &canceled, QString &errorMessage)
{
    graph.nodes.reserve(static_cast<size_t>(book.positionCount()));
    QHash<QByteArray, size_t> keyToNodeIndex;
    keyToNodeIndex.reserve(book.positionCount());
    QByteArray moveText;
    moveText.reserve(16);
    QSet<quint32> seenMoveCodes;
    int processed = 0;
    bool ok = true;

    book.forEachPositionSorted([&](const QByteArray &key, const JosekiBook::PositionRecord &entries) -> bool {
        if ((++processed & 0x3FF) == 0 && isCanceled(cancel)) {
            canceled = true;
            ok = false;
            return false;
        }
        const int ply = std::max(1, entries.ply);
        const std::optional<Position> posOpt = Position::fromSfenKeyBytes(key);
        if (!posOpt) {
            errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                ".sbk 形式に変換できない局面が含まれています。\n局面: %1")).arg(QString::fromUtf8(key));
            ok = false;
            return false;
        }
        Position pos = *posOpt;
        pos.setMoveNumber(ply);

        BookNode node;
        node.key = key;
        node.ply = ply;
        seenMoveCodes.clear();
        if (!encodeNodeMoves(book, pos, entries.moves, moveText, seenMoveCodes, node, errorMessage)) {
            ok = false;
            return false;
        }
        for (const JosekiBook::PlyEntry &extra : entries.extra) {
            if (!encodeNodeMoves(book, pos, extra.moves, moveText, seenMoveCodes, node, errorMessage)) {
                ok = false;
                return false;
            }
        }
        if (!node.edges.empty()) {
            keyToNodeIndex.insert(node.key, graph.nodes.size());
            graph.nodes.push_back(std::move(node));
        }
        return true;
    });
    if (!ok) return false;
    if (isCanceled(cancel)) {
        canceled = true;
        return false;
    }

    const size_t bookNodeCount = graph.nodes.size();
    std::vector<std::uint8_t> hasIncoming(bookNodeCount, 0u);
    QSet<QByteArray> leafKeySet;
    for (const BookNode &node : graph.nodes) {
        for (const EncodedEdge &edge : node.edges) {
            const auto targetIt = keyToNodeIndex.constFind(edge.nextKey);
            if (targetIt != keyToNodeIndex.constEnd()) hasIncoming[*targetIt] = 1u;
            else leafKeySet.insert(edge.nextKey);
        }
    }
    graph.leafKeys = leafKeySet.values();
    std::sort(graph.leafKeys.begin(), graph.leafKeys.end());

    graph.isRoot.assign(bookNodeCount, 0u);
    std::vector<std::uint8_t> reached(bookNodeCount, 0u);
    std::vector<size_t> dfsStack;
    const auto markReachableFrom = [&](size_t startIdx) {
        if (reached[startIdx] != 0u) return;
        reached[startIdx] = 1u;
        dfsStack.push_back(startIdx);
        while (!dfsStack.empty()) {
            const size_t curr = dfsStack.back();
            dfsStack.pop_back();
            for (const EncodedEdge &edge : graph.nodes[curr].edges) {
                const auto targetIt = keyToNodeIndex.constFind(edge.nextKey);
                if (targetIt != keyToNodeIndex.constEnd() && reached[*targetIt] == 0u) {
                    reached[*targetIt] = 1u;
                    dfsStack.push_back(*targetIt);
                }
            }
        }
    };

    const QByteArray hirateKey = JosekiBook::positionKeyOf(Position::hirate());
    const auto hirateIt = keyToNodeIndex.constFind(hirateKey);
    const bool hasHirate = (hirateIt != keyToNodeIndex.constEnd());
    if (hasHirate) {
        graph.isRoot[*hirateIt] = 1u;
        markReachableFrom(*hirateIt);
    }
    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (hasIncoming[i] == 0u) {
            graph.isRoot[i] = 1u;
            markReachableFrom(i);
        }
    }
    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (reached[i] == 0u) {
            graph.isRoot[i] = 1u;
            markReachableFrom(i);
        }
    }

    const size_t totalStates = bookNodeCount + static_cast<size_t>(graph.leafKeys.size());
    if (totalStates > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
        errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
        return false;
    }

    graph.emitBookOrder.reserve(bookNodeCount);
    if (hasHirate) graph.emitBookOrder.push_back(*hirateIt);
    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (graph.isRoot[i] != 0u && (!hasHirate || i != *hirateIt)) graph.emitBookOrder.push_back(i);
    }
    for (size_t i = 0; i < bookNodeCount; ++i) {
        if (graph.isRoot[i] == 0u) graph.emitBookOrder.push_back(i);
    }

    graph.keyToStateId.reserve(static_cast<qsizetype>(totalStates));
    std::int32_t nextId = 0;
    for (const size_t nodeIdx : graph.emitBookOrder) graph.keyToStateId.insert(graph.nodes[nodeIdx].key, nextId++);
    for (const QByteArray &leafKey : std::as_const(graph.leafKeys)) graph.keyToStateId.insert(leafKey, nextId++);
    return true;
}

void appendSerializedState(QByteArray &out, QByteArray &stateBuf, QByteArray &moveBuf,
                           const QHash<QByteArray, std::int32_t> &keyToStateId, std::int32_t id,
                           const QByteArray &positionSfen, const std::vector<EncodedEdge> *edges)
{
    using namespace ProtobufWire;
    stateBuf.clear();
    appendInt32Field(stateBuf, 1u, id);
    appendUInt64Field(stateBuf, 2u, 0u);
    appendUInt64Field(stateBuf, 3u, 0u);
    appendInt32Field(stateBuf, 4u, 0);
    appendInt32Field(stateBuf, 5u, 0);
    appendInt32Field(stateBuf, 6u, 0);
    if (!positionSfen.isEmpty()) appendLengthDelimitedField(stateBuf, 7u, positionSfen);
    if (edges != nullptr) {
        for (const EncodedEdge &edge : *edges) {
            moveBuf.clear();
            appendInt32Field(moveBuf, 1u, edge.rawMove);
            appendInt32Field(moveBuf, 2u, 0);
            appendInt32Field(moveBuf, 3u, edge.weight);
            appendInt32Field(moveBuf, 4u, keyToStateId.value(edge.nextKey, -1));
            appendLengthDelimitedField(stateBuf, 9u, moveBuf);
        }
    }
    appendLengthDelimitedField(out, 3u, stateBuf);
}

} // namespace SbkGraphCodec

} // namespace

// ============================================================
// ShogiGuiBookCodec
// ============================================================

JosekiLoadResult ShogiGuiBookCodec::load(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QByteArray rawData;
    const QString readErr = translated(QT_TRANSLATE_NOOP("JosekiBook",
        "ShogiGUI定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
    if (!JosekiRegularFile::readBounded(filePath, JosekiBookLimits::kMaxBookBytes, cancel,
                                        rawData, result.canceled, result.errorMessage, readErr)) {
        return result;
    }
    if (rawData.isEmpty()) {
        result.success = true;
        return result;
    }

    std::vector<SbkGraphCodec::RawState> states;
    if (!SbkGraphCodec::parseRootStates(rawData, filePath, cancel, states, result.canceled, result.errorMessage)) {
        return result;
    }
    rawData.clear();
    rawData.squeeze();

    if (states.empty()) {
        result.success = true;
        return result;
    }
    if (!SbkGraphCodec::buildBookFromStates(states, filePath, cancel, result.book,
                                            result.canceled, result.errorMessage)) {
        result.book.clear();
        return result;
    }

    result.success = true;
    qCInfo(lcKifu) << "Parsed" << result.book.positionCount() << "positions from SBK" << filePath;
    return result;
}

JosekiSaveResult ShogiGuiBookCodec::save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    JosekiSaveResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    SbkGraphCodec::SaveGraph graph;
    if (!SbkGraphCodec::buildSaveGraph(book, filePath, cancel, graph, result.canceled, result.errorMessage)) {
        return result;
    }

    ChunkedSaveFileWriter writer(filePath, cancel);
    if (!writer.open(QIODevice::WriteOnly)) {
        result.canceled = writer.isCanceled();
        result.errorMessage = writer.errorMessage();
        return result;
    }

    QByteArray &out = writer.buffer();
    QByteArray stateBuf;
    QByteArray moveBuf;

    // proto2 の required フィールド（Author = 1, Description = 2）を明示出力
    ProtobufWire::appendLengthDelimitedField(out, 1u, QByteArray());
    ProtobufWire::appendLengthDelimitedField(out, 2u, QByteArray());

    std::int32_t stateId = 0;
    for (const size_t nodeIdx : graph.emitBookOrder) {
        if ((stateId & 0x3FF) == 0 && isCanceled(cancel)) {
            writer.cancel();
            result.canceled = true;
            return result;
        }
        const SbkGraphCodec::BookNode &node = graph.nodes[nodeIdx];
        QByteArray positionSfen;
        if (graph.isRoot[nodeIdx] != 0u) positionSfen = node.key + ' ' + QByteArray::number(node.ply);
        SbkGraphCodec::appendSerializedState(out, stateBuf, moveBuf, graph.keyToStateId, stateId++,
                                             positionSfen, &node.edges);
        if (!writer.flushIfNeeded()) {
            result.canceled = writer.isCanceled();
            result.errorMessage = writer.errorMessage();
            return result;
        }
    }

    for (qsizetype i = 0; i < graph.leafKeys.size(); ++i) {
        if ((stateId & 0x3FF) == 0 && isCanceled(cancel)) {
            writer.cancel();
            result.canceled = true;
            return result;
        }
        SbkGraphCodec::appendSerializedState(out, stateBuf, moveBuf, graph.keyToStateId, stateId++,
                                             QByteArray(), nullptr);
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
    result.savedCount = static_cast<int>(graph.nodes.size());
    return result;
}
