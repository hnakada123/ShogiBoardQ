/// @file packedsfen.cpp
/// @brief やねうら王 PackedSfen（32バイト局面圧縮）と Move16（2バイト指し手）の相互変換の実装

#include "packedsfen.h"

#include "enginebookencoding.h"
#include "piecerules.h"
#include "usimove.h"

#include <QString>

#include <array>
#include <cstring>

namespace YaneuraouPacked {
namespace {

using namespace EngineBookEncoding;

constexpr int kNoKingSquare = 81;

struct HuffmanCode {
    int code;
    int bits;
};

/// 盤上マスのハフマン符号テーブル（添字は PieceType 0..7。やねうら王 sfen_packer.cpp と同一）
constexpr std::array<HuffmanCode, 8> kBoardHuffman = {{
    {0x00, 1}, // NoPiece
    {0x01, 2}, // Pawn
    {0x03, 4}, // Lance
    {0x0b, 4}, // Knight
    {0x07, 4}, // Silver
    {0x1f, 6}, // Bishop
    {0x3f, 6}, // Rook
    {0x0f, 5}, // Gold
}};

/// 駒箱（駒落ちで盤・持ち駒にない駒）のハフマン符号テーブル（cshogi / やねうら王 sfen_packer.cpp と同一）
constexpr std::array<HuffmanCode, 8> kPieceBoxHuffman = {{
    {0x00, 1}, // unused
    {0x02, 2}, // Pawn
    {0x09, 4}, // Lance
    {0x0d, 4}, // Knight
    {0x0b, 4}, // Silver
    {0x2f, 6}, // Bishop
    {0x3f, 6}, // Rook
    {0x1b, 5}, // Gold（後手成銀と同じ 5 bit 表現）
}};

struct HuffmanDecodeEntry {
    PieceType type = NoPiece;
    std::uint8_t bits = 0;
};

/// 盤上マスの O(1) ハフマン復号テーブル（LSB 優先 6bit 参照）
constexpr std::array<HuffmanDecodeEntry, 64> makeBoardDecodeTable()
{
    std::array<HuffmanDecodeEntry, 64> table{};
    for (int pattern = 0; pattern < 64; ++pattern) {
        for (int pt = 0; pt < King; ++pt) {
            const HuffmanCode hc = kBoardHuffman[static_cast<size_t>(pt)];
            const int mask = (1 << hc.bits) - 1;
            if ((pattern & mask) == hc.code) {
                table[static_cast<size_t>(pattern)] = {static_cast<PieceType>(pt), static_cast<std::uint8_t>(hc.bits)};
                break;
            }
        }
    }
    return table;
}

/// 持ち駒・駒箱の O(1) ハフマン復号テーブル（LSB 優先 5bit 参照）
constexpr std::array<HuffmanDecodeEntry, 32> makeHandDecodeTable()
{
    std::array<HuffmanDecodeEntry, 32> table{};
    for (int pattern = 0; pattern < 32; ++pattern) {
        for (int pt = Pawn; pt < King; ++pt) {
            const HuffmanCode hc = kBoardHuffman[static_cast<size_t>(pt)];
            const int code = hc.code >> 1;
            const int bits = hc.bits - 1;
            const int mask = (1 << bits) - 1;
            if ((pattern & mask) == code) {
                table[static_cast<size_t>(pattern)] = {static_cast<PieceType>(pt), static_cast<std::uint8_t>(bits)};
                break;
            }
        }
    }
    return table;
}

constexpr std::array<HuffmanDecodeEntry, 64> kBoardHuffmanDecode = makeBoardDecodeTable();
constexpr std::array<HuffmanDecodeEntry, 32> kHandHuffmanDecode = makeHandDecodeTable();

/// LSB 優先の固定長ビットストリーム（やねうら王 BitStream と同じビット順）
class BitStream
{
public:
    void reset(std::uint8_t *buffer, int limitBits)
    {
        m_data = buffer;
        m_limit = limitBits;
        m_cursor = 0;
        m_failed = false;
    }

    int cursor() const { return m_cursor; }
    bool error() const { return m_failed; }
    void invalidate() { m_failed = true; }

    void writeBit(int bit)
    {
        if (m_cursor >= m_limit) {
            m_failed = true;
            return;
        }
        if (bit != 0) m_data[m_cursor / 8] = static_cast<std::uint8_t>(m_data[m_cursor / 8] | (1u << (m_cursor & 7)));
        ++m_cursor;
    }

    int readBit()
    {
        if (m_cursor >= m_limit) {
            m_failed = true;
            return 0;
        }
        const int b = (m_data[m_cursor / 8] >> (m_cursor & 7)) & 1;
        ++m_cursor;
        return b;
    }

    void writeBits(int value, int count)
    {
        for (int i = 0; i < count; ++i) writeBit((value >> i) & 1);
    }

    int readBits(int count)
    {
        int result = 0;
        for (int i = 0; i < count; ++i) result |= readBit() << i;
        return result;
    }

    /// 現在位置から最大 count ビット先読みする（終端を超えた上位ビットは 0 埋め）
    int peekBits(int count) const
    {
        int result = 0;
        for (int i = 0; i < count && (m_cursor + i) < m_limit; ++i) {
            const int pos = m_cursor + i;
            result |= ((m_data[pos / 8] >> (pos & 7)) & 1) << i;
        }
        return result;
    }

    bool consumeBits(int count)
    {
        if (count <= 0 || m_cursor + count > m_limit) {
            m_failed = true;
            return false;
        }
        m_cursor += count;
        return true;
    }

private:
    std::uint8_t *m_data = nullptr;
    int m_limit = 0;
    int m_cursor = 0;
    bool m_failed = false;
};

int bitAt(const std::uint8_t *data, int index)
{
    return (data[index / 8] >> (index & 7)) & 1;
}

void setBitAt(std::uint8_t *data, int index, int value)
{
    const auto mask = static_cast<std::uint8_t>(1u << (index & 7));
    if (value != 0) data[index / 8] = static_cast<std::uint8_t>(data[index / 8] | mask);
    else data[index / 8] = static_cast<std::uint8_t>(data[index / 8] & ~mask);
}

int readKingField(const std::uint8_t *data, int offset)
{
    int value = 0;
    for (int i = 0; i < 7; ++i) value |= bitAt(data, offset + i) << i;
    return value;
}

void writeKingField(std::uint8_t *data, int offset, int value)
{
    for (int i = 0; i < 7; ++i) setBitAt(data, offset + i, (value >> i) & 1);
}

void writeBoardPiece(BitStream &stream, Piece pc)
{
    if (pc == Piece::None) {
        stream.writeBits(kBoardHuffman[NoPiece].code, kBoardHuffman[NoPiece].bits);
        return;
    }
    const PieceType pt = pieceKindToEngineType(pieceKind(pc));
    stream.writeBits(kBoardHuffman[pt].code, kBoardHuffman[pt].bits);
    if (pt != Gold) stream.writeBit(isPromoted(pc) ? 1 : 0);
    stream.writeBit(isWhitePiece(pc) ? 1 : 0);
}

void writeHandPiece(BitStream &stream, Turn side, PieceType pt)
{
    const HuffmanCode hc = kBoardHuffman[pt];
    stream.writeBits(hc.code >> 1, hc.bits - 1);
    if (pt != Gold) stream.writeBit(0);
    stream.writeBit(side == Turn::White ? 1 : 0);
}

void writePieceBoxPiece(BitStream &stream, PieceType pt)
{
    const HuffmanCode hc = kPieceBoxHuffman[pt];
    stream.writeBits(hc.code, hc.bits);
    if (pt != Gold) stream.writeBit(0);
}

Piece readBoardPiece(BitStream &stream)
{
    const HuffmanDecodeEntry entry = kBoardHuffmanDecode[static_cast<size_t>(stream.peekBits(6))];
    if (!stream.consumeBits(entry.bits)) return Piece::None;
    if (entry.type == NoPiece) return Piece::None;

    const bool promoted = (entry.type != Gold) && (stream.readBit() != 0);
    const Turn side = (stream.readBit() != 0) ? Turn::White : Turn::Black;
    if (stream.error()) return Piece::None;
    return makePiece(side, engineTypeToPieceKind(entry.type, promoted));
}

struct DecodedHandPiece {
    PieceType type = NoPiece;
    Turn side = Turn::Black;
    bool inPieceBox = false;
};

DecodedHandPiece readHandPiece(BitStream &stream)
{
    const HuffmanDecodeEntry entry = kHandHuffmanDecode[static_cast<size_t>(stream.peekBits(5))];
    if (!stream.consumeBits(entry.bits)) return {};

    DecodedHandPiece result;
    result.type = entry.type;
    if (entry.type != Gold) result.inPieceBox = (stream.readBit() != 0);
    result.side = (stream.readBit() != 0) ? Turn::White : Turn::Black;
    return result;
}

} // namespace

std::optional<PackedSfen> pack(const Position &position, QString *error)
{
    std::array<int, 2> kingSq = {kNoKingSquare, kNoKingSquare};
    std::array<int, 8> boxCount = kPieceLimits;

    for (int sq = 0; sq < kSquareCount; ++sq) {
        const Piece pc = position.pieceAt(fromFileMajorSquare(sq));
        if (pc == Piece::None) continue;
        const PieceType pt = pieceKindToEngineType(pieceKind(pc));
        if (pt == King) {
            const size_t sideIdx = isWhitePiece(pc) ? 1u : 0u;
            if (kingSq[sideIdx] != kNoKingSquare) {
                if (error) *error = QStringLiteral("Multiple kings of the same side cannot be packed.");
                return std::nullopt;
            }
            kingSq[sideIdx] = sq;
        } else if (--boxCount[pt] < 0) {
            if (error) *error = QStringLiteral("Piece count exceeds standard Shogi limits.");
            return std::nullopt;
        }
    }

    std::array<std::array<int, 8>, 2> hands{};
    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const Turn side = (sideIdx == 0) ? Turn::Black : Turn::White;
        for (const PieceType pt : kHandOrder) {
            const int count = position.handCount(makePiece(side, engineTypeToPieceKind(pt, false)));
            if (count < 0 || (boxCount[pt] -= count) < 0) {
                if (error) *error = QStringLiteral("Hand piece count exceeds standard Shogi limits.");
                return std::nullopt;
            }
            hands[sideIdx][pt] = count;
        }
    }

    std::array<std::uint8_t, 33> expanded{};
    BitStream stream;
    stream.reset(expanded.data(), 258);

    // 1. 手番 (1 bit)
    stream.writeBit(position.sideToMove() == Turn::White ? 1 : 0);
    // 2. 先手玉・後手玉の位置 (各 7 bits。不在なら 81)
    stream.writeBits(kingSq[0], 7);
    stream.writeBits(kingSq[1], 7);
    // 3. 盤上（玉を除く 79〜81 マス）
    for (int sq = 0; sq < kSquareCount; ++sq) {
        const Piece pc = position.pieceAt(fromFileMajorSquare(sq));
        if (pc != Piece::None && pieceKind(pc) == PieceKind::King) continue;
        writeBoardPiece(stream, pc);
    }
    // 4. 手駒（先手→後手、歩香桂銀金角飛の順）
    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const Turn side = (sideIdx == 0) ? Turn::Black : Turn::White;
        for (const PieceType pt : kHandOrder) {
            for (int i = 0; i < hands[sideIdx][pt]; ++i) writeHandPiece(stream, side, pt);
        }
    }
    // 5. 駒箱（余った駒を歩香桂銀金角飛の順で出力）
    for (const PieceType pt : kHandOrder) {
        for (int i = 0; i < boxCount[pt]; ++i) writePieceBoxPiece(stream, pt);
    }

    const int missing = (kingSq[0] == kNoKingSquare ? 1 : 0) + (kingSq[1] == kNoKingSquare ? 1 : 0);
    if (stream.error() || stream.cursor() != 256 + missing) {
        if (error) *error = QStringLiteral("Packed SFEN bit length mismatch.");
        return std::nullopt;
    }

    PackedSfen out{};
    std::memcpy(out.data(), expanded.data(), out.size());
    if (missing == 0) return out;

    // 片玉・無玉の 32 バイト圧縮規則（やねうら王 sfen_packer.cpp::finish_pack と同一）
    if (missing == 1) {
        writeKingField(out.data(), kingSq[0] == kNoKingSquare ? 1 : 8, kNoKingSquare + bitAt(expanded.data(), 0));
        setBitAt(out.data(), 0, bitAt(expanded.data(), 15));
    } else {
        writeKingField(out.data(), 1, kNoKingSquare + bitAt(expanded.data(), 15));
        writeKingField(out.data(), 8, kNoKingSquare + bitAt(expanded.data(), 16));
    }
    for (int i = 0; i < 241; ++i) setBitAt(out.data(), 15 + i, bitAt(expanded.data(), 15 + missing + i));
    return out;
}

std::optional<PackedSfen> packFromSfenKey(QByteArrayView sfenKey, QString *error)
{
    const std::optional<Position> pos = Position::fromSfenKeyBytes(sfenKey, error);
    if (!pos) return std::nullopt;
    return pack(*pos, error);
}

std::optional<Position> unpack(const PackedSfen &packed, int ply, QString *error)
{
    const int k0 = readKingField(packed.data(), 1);
    const int k1 = readKingField(packed.data(), 8);
    if (k0 > kNoKingSquare + 1 || k1 > kNoKingSquare + 1 || (k0 < kNoKingSquare && k0 == k1)) {
        if (error) *error = QStringLiteral("Invalid king coordinates in packed SFEN.");
        return std::nullopt;
    }

    const int missing = (k0 >= kNoKingSquare ? 1 : 0) + (k1 >= kNoKingSquare ? 1 : 0);
    const int bitLimit = 256 + missing;

    std::array<std::uint8_t, 33> expanded{};
    std::memcpy(expanded.data(), packed.data(), packed.size());
    if (missing == 1) {
        setBitAt(expanded.data(), 0, (k0 >= kNoKingSquare ? k0 : k1) - kNoKingSquare);
        setBitAt(expanded.data(), 15, bitAt(packed.data(), 0));
    } else if (missing == 2) {
        setBitAt(expanded.data(), 15, k0 - kNoKingSquare);
        setBitAt(expanded.data(), 16, k1 - kNoKingSquare);
    }
    if (missing > 0) {
        if (k0 >= kNoKingSquare) writeKingField(expanded.data(), 1, kNoKingSquare);
        if (k1 >= kNoKingSquare) writeKingField(expanded.data(), 8, kNoKingSquare);
        for (int i = 0; i < 241; ++i) setBitAt(expanded.data(), 15 + missing + i, bitAt(packed.data(), 15 + i));
    }

    BitStream stream;
    stream.reset(expanded.data(), bitLimit);

    Position pos;
    pos.setSideToMove((stream.readBit() != 0) ? Turn::White : Turn::Black);
    pos.setMoveNumber(ply < 1 ? 1 : ply);

    std::array<int, 8> pieceCounts{};

    // 先手玉・後手玉
    for (int sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const int sq = stream.readBits(7);
        if (sq < kSquareCount) {
            pos.setPieceAt(fromFileMajorSquare(sq), makePiece(sideIdx == 0 ? Turn::Black : Turn::White, PieceKind::King));
        }
    }

    // 盤上の駒
    for (int sq = 0; sq < kSquareCount; ++sq) {
        const BoardSquare square = fromFileMajorSquare(sq);
        if (pos.pieceAt(square) != Piece::None) continue;
        const Piece pc = readBoardPiece(stream);
        if (stream.error()) {
            if (error) *error = QStringLiteral("Truncated or invalid board stream in packed SFEN.");
            return std::nullopt;
        }
        if (pc != Piece::None) {
            if (PieceRules::isDeadSquare(pc, square.rank)) {
                if (error) *error = QStringLiteral("Piece placed on dead square in packed SFEN.");
                return std::nullopt;
            }
            const PieceType pt = pieceKindToEngineType(pieceKind(pc));
            if (++pieceCounts[pt] > kPieceLimits[pt]) {
                if (error) *error = QStringLiteral("Piece count exceeds limit in packed SFEN.");
                return std::nullopt;
            }
            pos.setPieceAt(square, pc);
        }
    }

    // 手駒および駒箱
    while (stream.cursor() < bitLimit) {
        const DecodedHandPiece hp = readHandPiece(stream);
        if (stream.error()) {
            if (error) *error = QStringLiteral("Truncated or invalid hand stream in packed SFEN.");
            return std::nullopt;
        }
        if (hp.inPieceBox) continue;
        if (++pieceCounts[hp.type] > kPieceLimits[hp.type]) {
            if (error) *error = QStringLiteral("Hand piece count exceeds limit in packed SFEN.");
            return std::nullopt;
        }
        pos.addToHand(makePiece(hp.side, engineTypeToPieceKind(hp.type, false)), 1);
    }

    if (stream.error() || stream.cursor() != bitLimit) {
        if (error) *error = QStringLiteral("Packed SFEN bit length mismatch.");
        return std::nullopt;
    }
    return pos;
}

bool unpackToSfenKey(const PackedSfen &packed, QByteArray &outKey, QString *error)
{
    const std::optional<Position> pos = unpack(packed, 1, error);
    if (!pos) return false;
    outKey.resize(0);
    outKey.reserve(104);
    pos->appendPositionKeyUtf8(outKey);
    return true;
}

std::optional<std::uint16_t> encodeMove16Bytes(QByteArrayView text)
{
    if (text == "none" || text == "None") return kMoveNone;
    if (text == "null" || text == "0000" || text == "pass") return kMoveNull;
    if (text == "resign") return kMoveResign;
    if (text == "win") return kMoveWin;

    const std::optional<UsiMove> move = UsiMove::parseBytes(text);
    if (!move || !move->isValid()) return std::nullopt;
    if (text.size() != (move->promote ? 5 : 4)) return std::nullopt;

    const unsigned toSq = static_cast<unsigned>(fileMajorSquare(move->to));
    if (move->isDrop()) {
        if (text.at(0) < 'A' || text.at(0) > 'Z') return std::nullopt;
        const PieceType pt = pieceKindToEngineType(pieceKind(move->drop));
        if (pt == NoPiece || pt == King) return std::nullopt;
        return static_cast<std::uint16_t>(toSq | (static_cast<unsigned>(pt) << 7) | kMoveDropBit);
    }

    const unsigned fromSq = static_cast<unsigned>(fileMajorSquare(move->from));
    return static_cast<std::uint16_t>(toSq | (fromSq << 7) | (move->promote ? kMovePromoteBit : 0u));
}

std::optional<std::uint16_t> encodeMove16(QStringView text)
{
    return encodeMove16Bytes(text.toUtf8());
}

bool appendDecodedMove16(std::uint16_t move16, QByteArray &out)
{
    if (move16 == kMoveNone) {
        out += "none";
        return true;
    }
    if (move16 == kMoveNull) {
        out += "null";
        return true;
    }
    if (move16 == kMoveResign) {
        out += "resign";
        return true;
    }
    if (move16 == kMoveWin) {
        out += "win";
        return true;
    }

    const unsigned toSq = move16 & 0x7fu;
    const unsigned fromField = (move16 >> 7) & 0x7fu;
    const bool isDrop = (move16 & kMoveDropBit) != 0;
    const bool isPromote = (move16 & kMovePromoteBit) != 0;

    if (toSq >= static_cast<unsigned>(kSquareCount)) return false;

    if (isDrop) {
        if (isPromote || fromField < Pawn || fromField > Gold) return false;
        out += kUpperLetters[fromField];
        out += '*';
    } else {
        if (fromField >= static_cast<unsigned>(kSquareCount) || fromField == toSq) return false;
        out += static_cast<char>('1' + fromField / 9);
        out += static_cast<char>('a' + fromField % 9);
    }
    out += static_cast<char>('1' + toSq / 9);
    out += static_cast<char>('a' + toSq % 9);
    if (isPromote) out += '+';
    return true;
}

std::optional<QString> decodeMove16(std::uint16_t move16)
{
    QByteArray text;
    text.reserve(6);
    if (!appendDecodedMove16(move16, text)) return std::nullopt;
    return QString::fromLatin1(text);
}

} // namespace YaneuraouPacked
