/// @file yaneuraoubinbookformat.cpp
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の共通ヘッダ検証・指し手ブロック復号の実装

#include "yaneuraoubinbookformat.h"

#include "josekibookio.h"
#include "packedsfen.h"

#include <QCoreApplication>
#include <QFile>

#include <array>
#include <cstring>
#include <limits>

namespace YaneuraouYbbFormat {

namespace {

using namespace JosekiBinary;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

} // namespace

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
        errorMessage = JosekiBookLimits::entryLimitExceededMessage(filePath);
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

} // namespace YaneuraouYbbFormat
