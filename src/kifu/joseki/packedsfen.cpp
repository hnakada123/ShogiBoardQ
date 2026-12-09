/// @file packedsfen.cpp
/// @brief やねうら王 PackedSfen（32バイト局面圧縮）と Move16（2バイト指し手）の相互変換の実装

#include "packedsfen.h"

#include <QString>

#include <algorithm>
#include <array>
#include <cstring>

namespace YaneuraouPacked {
namespace {

constexpr int kSquareCount = 81;
constexpr int kNoKingSquare = 81;

/// やねうら王 PieceType 値（BISHOP=5, ROOK=6, GOLD=7 の順。ShogiBoardQ の PieceKind とは金・角・飛の順が異なる）
enum YanePieceType : std::uint8_t {
    YaneNoPiece = 0,
    YanePawn = 1,
    YaneLance = 2,
    YaneKnight = 3,
    YaneSilver = 4,
    YaneBishop = 5,
    YaneRook = 6,
    YaneGold = 7,
    YaneKing = 8,
};

struct HuffmanCode {
    int code;
    int bits;
};

/// 盤上マスのハフマン符号テーブル（添字は YanePieceType 0..7。やねうら王 sfen_packer.cpp と同一）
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

/// 駒種ごとの標準枚数上限（添字は YanePieceType 0..7）
constexpr std::array<int, 8> kPieceLimits = {0, 18, 4, 4, 4, 2, 2, 4};

/// 手駒・駒箱の出力順（Apery / cshogi / やねうら王 sfen_packer.cpp の to_apery_pieces 順: 歩香桂銀金角飛）
constexpr std::array<YanePieceType, 7> kHandOrder = {
    YanePawn, YaneLance, YaneKnight, YaneSilver, YaneGold, YaneBishop, YaneRook,
};

/// SFEN 持ち駒文字列の出力順（飛角金銀桂香歩）
constexpr std::array<YanePieceType, 7> kSfenHandOrder = {
    YaneRook, YaneBishop, YaneGold, YaneSilver, YaneKnight, YaneLance, YanePawn,
};

/// YanePieceType (1..8) → SFEN 大文字駒文字
constexpr char kYaneUpperLetters[] = " PLNSBRGK";

/// やねうら王 Square（0..80, 筋優先: SQ_11=0, SQ_12=1, ..., SQ_99=80）
constexpr int yaneSquare(int file, int rank)
{
    return (file - 1) * 9 + (rank - 1);
}

/// ShogiBoardQ の PieceKind（生駒 0..7）→ YanePieceType（1..8）
constexpr YanePieceType kindToYane(PieceKind kind)
{
    switch (kind) {
    case PieceKind::Pawn:
    case PieceKind::ProPawn: return YanePawn;
    case PieceKind::Lance:
    case PieceKind::ProLance: return YaneLance;
    case PieceKind::Knight:
    case PieceKind::ProKnight: return YaneKnight;
    case PieceKind::Silver:
    case PieceKind::ProSilver: return YaneSilver;
    case PieceKind::Gold: return YaneGold;
    case PieceKind::Bishop:
    case PieceKind::Horse: return YaneBishop;
    case PieceKind::Rook:
    case PieceKind::Dragon: return YaneRook;
    case PieceKind::King: return YaneKing;
    }
    return YaneNoPiece;
}

constexpr PieceKind yaneToKind(YanePieceType pt, bool promoted)
{
    switch (pt) {
    case YanePawn: return promoted ? PieceKind::ProPawn : PieceKind::Pawn;
    case YaneLance: return promoted ? PieceKind::ProLance : PieceKind::Lance;
    case YaneKnight: return promoted ? PieceKind::ProKnight : PieceKind::Knight;
    case YaneSilver: return promoted ? PieceKind::ProSilver : PieceKind::Silver;
    case YaneBishop: return promoted ? PieceKind::Horse : PieceKind::Bishop;
    case YaneRook: return promoted ? PieceKind::Dragon : PieceKind::Rook;
    case YaneGold: return PieceKind::Gold;
    case YaneKing: return PieceKind::King;
    case YaneNoPiece: break;
    }
    return PieceKind::Pawn;
}

constexpr YanePieceType dropLetterToYane(char ch)
{
    switch (ch) {
    case 'P': return YanePawn;
    case 'L': return YaneLance;
    case 'N': return YaneKnight;
    case 'S': return YaneSilver;
    case 'B': return YaneBishop;
    case 'R': return YaneRook;
    case 'G': return YaneGold;
    default: return YaneNoPiece;
    }
}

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

/// 盤・持ち駒・手番の生表現（board の添字はやねうら王 Square = (file-1)*9 + (rank-1)）
struct RawPosition {
    std::array<Piece, kSquareCount> board{};
    std::array<std::array<int, 8>, 2> hands{}; ///< [Turn][YanePieceType 1..7]
    Turn sideToMove = Turn::Black;

    RawPosition() { board.fill(Piece::None); }
};

void writeBoardPiece(BitStream &stream, Piece pc)
{
    if (pc == Piece::None) {
        stream.writeBits(kBoardHuffman[YaneNoPiece].code, kBoardHuffman[YaneNoPiece].bits);
        return;
    }
    const YanePieceType pt = kindToYane(pieceKind(pc));
    stream.writeBits(kBoardHuffman[pt].code, kBoardHuffman[pt].bits);
    if (pt != YaneGold) stream.writeBit(isPromoted(pc) ? 1 : 0);
    stream.writeBit(isWhitePiece(pc) ? 1 : 0);
}

void writeHandPiece(BitStream &stream, Turn side, YanePieceType pt)
{
    const HuffmanCode hc = kBoardHuffman[pt];
    stream.writeBits(hc.code >> 1, hc.bits - 1);
    if (pt != YaneGold) stream.writeBit(0);
    stream.writeBit(side == Turn::White ? 1 : 0);
}

void writePieceBoxPiece(BitStream &stream, YanePieceType pt)
{
    const HuffmanCode hc = kPieceBoxHuffman[pt];
    stream.writeBits(hc.code, hc.bits);
    if (pt != YaneGold) stream.writeBit(0);
}

Piece readBoardPiece(BitStream &stream)
{
    int code = 0;
    int bits = 0;
    YanePieceType found = YaneNoPiece;
    bool matched = false;
    while (bits < 6) {
        code |= stream.readBit() << bits;
        if (stream.error()) return Piece::None;
        ++bits;
        for (int pt = 0; pt < YaneKing; ++pt) {
            if (kBoardHuffman[static_cast<size_t>(pt)].code == code
                && kBoardHuffman[static_cast<size_t>(pt)].bits == bits) {
                found = static_cast<YanePieceType>(pt);
                matched = true;
                break;
            }
        }
        if (matched) break;
    }
    if (!matched) {
        stream.invalidate();
        return Piece::None;
    }
    if (found == YaneNoPiece) return Piece::None;

    const bool promoted = (found != YaneGold) && (stream.readBit() != 0);
    const Turn side = (stream.readBit() != 0) ? Turn::White : Turn::Black;
    if (stream.error()) return Piece::None;
    return makePiece(side, yaneToKind(found, promoted));
}

struct DecodedHandPiece {
    YanePieceType type = YaneNoPiece;
    Turn side = Turn::Black;
    bool inPieceBox = false;
};

DecodedHandPiece readHandPiece(BitStream &stream)
{
    int code = 0;
    int bits = 0;
    YanePieceType found = YaneNoPiece;
    bool matched = false;
    while (bits < 5) {
        code |= stream.readBit() << bits;
        if (stream.error()) return {};
        ++bits;
        for (int pt = YanePawn; pt < YaneKing; ++pt) {
            if ((kBoardHuffman[static_cast<size_t>(pt)].code >> 1) == code
                && (kBoardHuffman[static_cast<size_t>(pt)].bits - 1) == bits) {
                found = static_cast<YanePieceType>(pt);
                matched = true;
                break;
            }
        }
        if (matched) break;
    }
    if (!matched) {
        stream.invalidate();
        return {};
    }

    DecodedHandPiece result;
    result.type = found;
    if (found != YaneGold) result.inPieceBox = (stream.readBit() != 0);
    result.side = (stream.readBit() != 0) ? Turn::White : Turn::Black;
    return result;
}

std::optional<PackedSfen> packRaw(const RawPosition &raw, QString *error)
{
    std::array<int, 2> kingSq = {kNoKingSquare, kNoKingSquare};
    std::array<int, 8> boxCount = kPieceLimits;

    for (int sq = 0; sq < kSquareCount; ++sq) {
        const Piece pc = raw.board[static_cast<size_t>(sq)];
        if (pc == Piece::None) continue;
        const YanePieceType pt = kindToYane(pieceKind(pc));
        if (pt == YaneKing) {
            const size_t sideIdx = isWhitePiece(pc) ? 1u : 0u;
            if (kingSq[sideIdx] != kNoKingSquare) {
                if (error) *error = QStringLiteral("Multiple kings of the same side cannot be packed.");
                return std::nullopt;
            }
            kingSq[sideIdx] = sq;
        } else {
            if (--boxCount[pt] < 0) {
                if (error) *error = QStringLiteral("Piece count exceeds standard Shogi limits.");
                return std::nullopt;
            }
        }
    }

    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        for (const YanePieceType pt : kHandOrder) {
            const int count = raw.hands[sideIdx][pt];
            if (count < 0 || (boxCount[pt] -= count) < 0) {
                if (error) *error = QStringLiteral("Hand piece count exceeds standard Shogi limits.");
                return std::nullopt;
            }
        }
    }

    std::array<std::uint8_t, 33> expanded{};
    BitStream stream;
    stream.reset(expanded.data(), 258);

    // 1. 手番 (1 bit)
    stream.writeBit(raw.sideToMove == Turn::White ? 1 : 0);
    // 2. 先手玉・後手玉の位置 (各 7 bits。不在なら 81)
    stream.writeBits(kingSq[0], 7);
    stream.writeBits(kingSq[1], 7);
    // 3. 盤上（玉を除く 79〜81 マス）
    for (int sq = 0; sq < kSquareCount; ++sq) {
        const Piece pc = raw.board[static_cast<size_t>(sq)];
        if (pc != Piece::None && pieceKind(pc) == PieceKind::King) continue;
        writeBoardPiece(stream, pc);
    }
    // 4. 手駒（先手→後手、歩香桂銀金角飛の順）
    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const Turn side = (sideIdx == 0) ? Turn::Black : Turn::White;
        for (const YanePieceType pt : kHandOrder) {
            const int count = raw.hands[sideIdx][pt];
            for (int i = 0; i < count; ++i) writeHandPiece(stream, side, pt);
        }
    }
    // 5. 駒箱（余った駒を歩香桂銀金角飛の順で出力）
    for (const YanePieceType pt : kHandOrder) {
        const int count = boxCount[pt];
        for (int i = 0; i < count; ++i) writePieceBoxPiece(stream, pt);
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

bool unpackRaw(const PackedSfen &packed, RawPosition &raw, QString *error)
{
    const int k0 = readKingField(packed.data(), 1);
    const int k1 = readKingField(packed.data(), 8);
    if (k0 > kNoKingSquare + 1 || k1 > kNoKingSquare + 1 || (k0 < kNoKingSquare && k0 == k1)) {
        if (error) *error = QStringLiteral("Invalid king coordinates in packed SFEN.");
        return false;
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

    raw = RawPosition{};
    std::array<int, 8> pieceCounts{};

    // 1. 手番
    raw.sideToMove = (stream.readBit() != 0) ? Turn::White : Turn::Black;

    // 2. 先手玉・後手玉
    for (int sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const int sq = stream.readBits(7);
        if (sq < kSquareCount) {
            raw.board[static_cast<size_t>(sq)] = makePiece(sideIdx == 0 ? Turn::Black : Turn::White, PieceKind::King);
        }
    }

    // 3. 盤上の駒
    for (int sq = 0; sq < kSquareCount; ++sq) {
        if (raw.board[static_cast<size_t>(sq)] != Piece::None) continue;
        const Piece pc = readBoardPiece(stream);
        if (stream.error()) {
            if (error) *error = QStringLiteral("Truncated or invalid board stream in packed SFEN.");
            return false;
        }
        raw.board[static_cast<size_t>(sq)] = pc;
        if (pc != Piece::None) {
            const YanePieceType pt = kindToYane(pieceKind(pc));
            if (++pieceCounts[pt] > kPieceLimits[pt]) {
                if (error) *error = QStringLiteral("Piece count exceeds limit in packed SFEN.");
                return false;
            }
        }
    }

    // 4. 手駒および駒箱
    while (stream.cursor() < bitLimit) {
        const DecodedHandPiece hp = readHandPiece(stream);
        if (stream.error()) {
            if (error) *error = QStringLiteral("Truncated or invalid hand stream in packed SFEN.");
            return false;
        }
        if (hp.inPieceBox) continue;
        if (++pieceCounts[hp.type] > kPieceLimits[hp.type]) {
            if (error) *error = QStringLiteral("Hand piece count exceeds limit in packed SFEN.");
            return false;
        }
        ++raw.hands[hp.side == Turn::White ? 1u : 0u][hp.type];
    }

    if (stream.error() || stream.cursor() != bitLimit) {
        if (error) *error = QStringLiteral("Packed SFEN bit length mismatch.");
        return false;
    }
    return true;
}

bool parseSfenKeyToRaw(QByteArrayView key, RawPosition &raw, QString *error)
{
    // 空白区切りで 3 フィールド（盤・手番・持ち駒）を取り出す（余分な手数フィールドがあっても無視）
    qsizetype i = 0;
    const qsizetype n = key.size();
    const auto nextToken = [&]() -> QByteArrayView {
        while (i < n && key.at(i) == ' ') ++i;
        const qsizetype start = i;
        while (i < n && key.at(i) != ' ') ++i;
        return key.sliced(start, i - start);
    };
    const QByteArrayView boardToken = nextToken();
    const QByteArrayView turnToken = nextToken();
    const QByteArrayView handToken = nextToken();
    if (boardToken.isEmpty() || turnToken.isEmpty() || handToken.isEmpty()) {
        if (error) *error = QStringLiteral("Incomplete SFEN key.");
        return false;
    }

    raw = RawPosition{};
    if (turnToken == "b") raw.sideToMove = Turn::Black;
    else if (turnToken == "w") raw.sideToMove = Turn::White;
    else {
        if (error) *error = QStringLiteral("Invalid side to move in SFEN key.");
        return false;
    }

    // 盤面パース（1段目→9段目、各段は9筋→1筋）
    int rank = 1;
    int file = 9;
    bool promoted = false;
    for (qsizetype pos = 0; pos < boardToken.size(); ++pos) {
        const char ch = boardToken.at(pos);
        if (ch == '/') {
            if (promoted || file != 0 || rank >= 9) {
                if (error) *error = QStringLiteral("Invalid rank separator in SFEN board.");
                return false;
            }
            ++rank;
            file = 9;
            continue;
        }
        if (ch >= '1' && ch <= '9') {
            if (promoted) {
                if (error) *error = QStringLiteral("Promotion marker before empty count in SFEN board.");
                return false;
            }
            file -= (ch - '0');
            if (file < 0) {
                if (error) *error = QStringLiteral("Rank width overflow in SFEN board.");
                return false;
            }
            continue;
        }
        if (ch == '+') {
            if (promoted) {
                if (error) *error = QStringLiteral("Duplicate promotion marker in SFEN board.");
                return false;
            }
            promoted = true;
            continue;
        }
        if (file < 1) {
            if (error) *error = QStringLiteral("Too many pieces in SFEN rank.");
            return false;
        }
        Piece pc = charToPiece(QLatin1Char(ch));
        if (pc == Piece::None) {
            if (error) *error = QStringLiteral("Unknown piece character in SFEN board.");
            return false;
        }
        if (promoted) {
            if (!isPromotable(pc)) {
                if (error) *error = QStringLiteral("Non-promotable piece marked promoted in SFEN board.");
                return false;
            }
            pc = promote(pc);
            promoted = false;
        }
        raw.board[static_cast<size_t>(yaneSquare(file, rank))] = pc;
        --file;
    }
    if (promoted || rank != 9 || file != 0) {
        if (error) *error = QStringLiteral("Incomplete SFEN board.");
        return false;
    }

    // 持ち駒パース
    if (handToken != "-") {
        int count = 0;
        for (qsizetype pos = 0; pos < handToken.size(); ++pos) {
            const char ch = handToken.at(pos);
            if (ch >= '0' && ch <= '9') {
                count = count * 10 + (ch - '0');
                if (count > 99) {
                    if (error) *error = QStringLiteral("Hand piece count overflow in SFEN.");
                    return false;
                }
                continue;
            }
            const bool isWhite = (ch >= 'a' && ch <= 'z');
            const char upper = isWhite ? static_cast<char>(ch - 'a' + 'A') : ch;
            const YanePieceType pt = dropLetterToYane(upper);
            if (pt == YaneNoPiece) {
                if (error) *error = QStringLiteral("Invalid hand piece in SFEN.");
                return false;
            }
            const int nPieces = (count == 0) ? 1 : count;
            raw.hands[isWhite ? 1u : 0u][pt] += nPieces;
            count = 0;
        }
        if (count != 0) {
            if (error) *error = QStringLiteral("Trailing digits in SFEN hands.");
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<PackedSfen> pack(const Position &position, QString *error)
{
    RawPosition raw;
    raw.sideToMove = position.sideToMove();
    for (int file = 1; file <= 9; ++file) {
        for (int rank = 1; rank <= 9; ++rank) {
            raw.board[static_cast<size_t>(yaneSquare(file, rank))] = position.pieceAt(file, rank);
        }
    }
    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const Turn side = (sideIdx == 0) ? Turn::Black : Turn::White;
        for (const YanePieceType pt : kHandOrder) {
            raw.hands[sideIdx][pt] = position.handCount(makePiece(side, yaneToKind(pt, false)));
        }
    }
    return packRaw(raw, error);
}

std::optional<PackedSfen> packFromSfenKey(QByteArrayView sfenKey, QString *error)
{
    RawPosition raw;
    if (!parseSfenKeyToRaw(sfenKey, raw, error)) return std::nullopt;
    return packRaw(raw, error);
}

std::optional<Position> unpack(const PackedSfen &packed, int ply, QString *error)
{
    RawPosition raw;
    if (!unpackRaw(packed, raw, error)) return std::nullopt;

    Position pos;
    pos.setSideToMove(raw.sideToMove);
    pos.setMoveNumber(ply < 1 ? 1 : ply);
    for (int file = 1; file <= 9; ++file) {
        for (int rank = 1; rank <= 9; ++rank) {
            const Piece pc = raw.board[static_cast<size_t>(yaneSquare(file, rank))];
            if (pc != Piece::None) pos.setPieceAt(BoardSquare{file, rank}, pc);
        }
    }
    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const Turn side = (sideIdx == 0) ? Turn::Black : Turn::White;
        for (const YanePieceType pt : kHandOrder) {
            const int count = raw.hands[sideIdx][pt];
            if (count > 0) pos.setHandCount(makePiece(side, yaneToKind(pt, false)), count);
        }
    }
    return pos;
}

bool unpackToSfenKey(const PackedSfen &packed, QByteArray &outKey, QString *error)
{
    RawPosition raw;
    if (!unpackRaw(packed, raw, error)) return false;

    outKey.clear();
    outKey.reserve(104);

    // 盤面（1段目→9段目、各段は9筋→1筋）
    for (int rank = 1; rank <= 9; ++rank) {
        if (rank > 1) outKey += '/';
        int emptyRun = 0;
        for (int file = 9; file >= 1; --file) {
            const Piece pc = raw.board[static_cast<size_t>(yaneSquare(file, rank))];
            if (pc == Piece::None) {
                ++emptyRun;
                continue;
            }
            if (emptyRun > 0) {
                outKey += static_cast<char>('0' + emptyRun);
                emptyRun = 0;
            }
            if (isPromoted(pc)) outKey += '+';
            const YanePieceType pt = kindToYane(pieceKind(pc));
            char ch = kYaneUpperLetters[pt];
            if (isWhitePiece(pc)) ch = static_cast<char>(ch - 'A' + 'a');
            outKey += ch;
        }
        if (emptyRun > 0) outKey += static_cast<char>('0' + emptyRun);
    }

    // 手番
    outKey += (raw.sideToMove == Turn::White) ? " w " : " b ";

    // 持ち駒（先手→後手、飛角金銀桂香歩の正規化順）
    const qsizetype handStart = outKey.size();
    for (size_t sideIdx = 0; sideIdx < 2; ++sideIdx) {
        for (const YanePieceType pt : kSfenHandOrder) {
            const int count = raw.hands[sideIdx][pt];
            if (count <= 0) continue;
            if (count > 1) outKey += QByteArray::number(count);
            char ch = kYaneUpperLetters[pt];
            if (sideIdx == 1) ch = static_cast<char>(ch - 'A' + 'a');
            outKey += ch;
        }
    }
    if (outKey.size() == handStart) outKey += '-';
    return true;
}

std::optional<std::uint16_t> encodeMove16Bytes(QByteArrayView text)
{
    if (text == "none" || text == "None") return kMoveNone;
    if (text == "null" || text == "0000" || text == "pass") return kMoveNull;
    if (text == "resign") return kMoveResign;
    if (text == "win") return kMoveWin;

    const qsizetype n = text.size();
    if (n != 4 && n != 5) return std::nullopt;
    const bool promote = (n == 5);
    if (promote && text.at(4) != '+') return std::nullopt;

    const char toFile = text.at(2);
    const char toRank = text.at(3);
    if (toFile < '1' || toFile > '9' || toRank < 'a' || toRank > 'i') return std::nullopt;
    const int toSq = yaneSquare(toFile - '0', toRank - 'a' + 1);

    if (text.at(1) == '*') {
        if (promote) return std::nullopt;
        const YanePieceType pt = dropLetterToYane(text.at(0));
        if (pt == YaneNoPiece) return std::nullopt;
        return static_cast<std::uint16_t>(static_cast<unsigned>(toSq) | (static_cast<unsigned>(pt) << 7) | kMoveDropBit);
    }

    const char fromFile = text.at(0);
    const char fromRank = text.at(1);
    if (fromFile < '1' || fromFile > '9' || fromRank < 'a' || fromRank > 'i') return std::nullopt;
    const int fromSq = yaneSquare(fromFile - '0', fromRank - 'a' + 1);
    if (fromSq == toSq) return std::nullopt;

    return static_cast<std::uint16_t>(static_cast<unsigned>(toSq) | (static_cast<unsigned>(fromSq) << 7)
                                      | (promote ? kMovePromoteBit : 0u));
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
        if (isPromote || fromField < YanePawn || fromField > YaneGold) return false;
        out += kYaneUpperLetters[fromField];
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
