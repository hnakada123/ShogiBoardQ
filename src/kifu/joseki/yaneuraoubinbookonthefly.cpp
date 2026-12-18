/// @file yaneuraoubinbookonthefly.cpp
/// @brief やねうら王バイナリ定跡（.ybb）のオンザフライ検証・二分探索ソースの実装

#include "yaneuraoubinbookonthefly.h"

#include "cachedontheflybooksource.h"
#include "josekibook.h"
#include "josekibookio.h"
#include "logcategories.h"
#include "packedsfen.h"
#include "yaneuraoubinbookformat.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace {

using namespace JosekiBinary;
using namespace YaneuraouYbbFormat;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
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

struct YbbCachedEntry {
    int ply = 1;
    QList<JosekiMove> moves;
};

class YbbOnTheFlyBookSource final
    : public CachedOnTheFlyBookSource<YaneuraouPacked::PackedSfen, YbbCachedEntry, PackedSfenHash>
{
public:
    YbbOnTheFlyBookSource(std::unique_ptr<QFile> file, const YbbHeader &header)
        : CachedOnTheFlyBookSource(std::move(file))
        , m_header(header)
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
    using CachedEntry = YbbCachedEntry;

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
        if (m_header.recordCount == 0u) return {};
        return lookupCached(target);
    }

    CachedEntry loadEntryLocked(QFile &file, const YaneuraouPacked::PackedSfen &target) const override
    {
        CachedEntry entry;
        std::uint64_t lo = 0;
        std::uint64_t hi = m_header.recordCount;
        std::array<unsigned char, kYbbIndexRecordSize> rec{};
        while (lo < hi) {
            const std::uint64_t mid = lo + (hi - lo) / 2u;
            const qint64 offset = static_cast<qint64>(kYbbHeaderSize + mid * kYbbIndexRecordSize);
            if (!JosekiRegularFile::readExactAt(file, offset,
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
                    std::min(rawMoveCount, static_cast<std::uint16_t>(JosekiBookLimits::kMaxMovesPerPosition));
                const std::uint64_t rawMovesBytes = static_cast<std::uint64_t>(rawMoveCount) * m_header.moveRecordSize();
                const std::uint64_t movesBytes = static_cast<std::uint64_t>(moveCount) * m_header.moveRecordSize();
                if (moveCount > 0u && movesOffset <= m_header.movesAreaSize
                    && rawMovesBytes <= m_header.movesAreaSize - movesOffset) {
                    QByteArray buf(static_cast<qsizetype>(movesBytes), Qt::Uninitialized);
                    const qint64 movesPos = static_cast<qint64>(m_header.movesBase + movesOffset);
                    if (JosekiRegularFile::readExactAt(file, movesPos, buf.data(), buf.size())) {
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
        return entry;
    }

    YbbHeader m_header;
};

} // namespace

namespace YaneuraouYbbOnTheFly {

JosekiLoadResult open(const QString &filePath, const CancelFlag &cancel)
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

} // namespace YaneuraouYbbOnTheFly
