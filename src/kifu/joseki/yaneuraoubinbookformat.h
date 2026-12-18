#ifndef YANEURAOU_BIN_BOOK_FORMAT_H
#define YANEURAOU_BIN_BOOK_FORMAT_H

/// @file yaneuraoubinbookformat.h
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の共通フォーマット定義・ヘッダ検証・指し手ブロック復号

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <vector>

class QFile;

namespace YaneuraouYbbFormat {

inline constexpr char kYbbMagic[16] = "YANE-BINBOOK-V1";
inline constexpr std::uint64_t kYbbHeaderSize = 32;
inline constexpr std::uint64_t kYbbIndexRecordSize = 44;
inline constexpr std::uint64_t kYbbFlagMoveDepth = 1ULL;
inline constexpr std::uint64_t kYbbKnownFlags = kYbbFlagMoveDepth;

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
                              bool enforcePositionLimit, YbbHeader &outHeader, QString &errorMessage);

/// フル読込・オンザフライ共通の指し手ブロック復号（strict=true なら不正指し手で即 false）
bool decodeYbbMoveBlock(const char *bufData, std::uint16_t moveCount, bool hasDepth, bool strict,
                        std::vector<DecodedYbbMove> &outMoves);

bool decodeYbbMoveBlock(const QByteArray &buf, std::uint16_t moveCount, bool hasDepth, bool strict,
                        std::vector<DecodedYbbMove> &outMoves);

} // namespace YaneuraouYbbFormat

#endif // YANEURAOU_BIN_BOOK_FORMAT_H
