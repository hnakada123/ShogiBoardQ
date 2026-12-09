/// @file aperybookcodec.cpp
/// @brief Apery 定跡形式（.bin）の Zobrist ハッシュ・16bit 指し手変換およびオンザフライ読み込みの実装

#include "aperybookcodec.h"

#include "boundedcache.h"
#include "logcategories.h"
#include "sfenutils.h"
#include "usimove.h"
#include "usiposition.h"

#include <QCoreApplication>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>

#include <algorithm>
#include <array>
#include <memory>
#include <random>

namespace {

constexpr qint64 kAperyEntrySize = 16;
constexpr qint64 kValidateHeadEntries = 4096;
constexpr int kValidateSamplePoints = 16;
constexpr int kMaxMovesPerKey = 1024;
constexpr std::size_t kCacheCapacity = 1024;

/// Apery 本家と同じ Piece 番号（0=Empty, 1..14=先手駒, 17..30=後手駒）
/// ※ ShogiBoardQ の PieceKind とは金・角・飛の順が異なる（Apery: B=5, R=6, G=7）
constexpr int kAperyPieceCount = 31;
constexpr int kAperySquareCount = 81;
constexpr int kAperyHandPieceCount = 7;
constexpr int kAperyHandMaxCount = 19; // 0..18

constexpr char kAperyDropLetters[7] = {'P', 'L', 'N', 'S', 'B', 'R', 'G'};

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

std::uint16_t readU16Le(const unsigned char *p)
{
    return static_cast<std::uint16_t>(static_cast<unsigned>(p[0]) | (static_cast<unsigned>(p[1]) << 8));
}

std::uint32_t readU32Le(const unsigned char *p)
{
    return static_cast<std::uint32_t>(p[0])
           | (static_cast<std::uint32_t>(p[1]) << 8)
           | (static_cast<std::uint32_t>(p[2]) << 16)
           | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::int32_t readI32Le(const unsigned char *p)
{
    return static_cast<std::int32_t>(readU32Le(p));
}

std::uint64_t readU64Le(const unsigned char *p)
{
    std::uint64_t value = 0;
    for (int i = 7; i >= 0; --i) {
        value = (value << 8) | static_cast<std::uint64_t>(p[i]);
    }
    return value;
}

/// Apery の Zobrist ハッシュテーブル（std::mt19937_64 の既定シード 5489 から決定的に生成）
struct AperyZobristTable {
    std::array<std::array<std::uint64_t, kAperySquareCount>, kAperyPieceCount> piece{};
    std::array<std::array<std::uint64_t, kAperyHandMaxCount>, kAperyHandPieceCount> hand{};
    std::uint64_t turn = 0;

    AperyZobristTable()
    {
        std::mt19937_64 rng(std::mt19937_64::default_seed);
        for (int p = 0; p < kAperyPieceCount; ++p) {
            for (int sq = 0; sq < kAperySquareCount; ++sq) {
                piece[static_cast<size_t>(p)][static_cast<size_t>(sq)] = rng();
            }
        }
        for (int hp = 0; hp < kAperyHandPieceCount; ++hp) {
            for (int n = 0; n < kAperyHandMaxCount; ++n) {
                hand[static_cast<size_t>(hp)][static_cast<size_t>(n)] = rng();
            }
        }
        turn = rng();
    }
};

const AperyZobristTable &zobristTable()
{
    static const AperyZobristTable table;
    return table;
}

int pieceKindToAperyBoardIndex(PieceKind kind)
{
    switch (kind) {
    case PieceKind::Pawn: return 1;
    case PieceKind::Lance: return 2;
    case PieceKind::Knight: return 3;
    case PieceKind::Silver: return 4;
    case PieceKind::Bishop: return 5;
    case PieceKind::Rook: return 6;
    case PieceKind::Gold: return 7;
    case PieceKind::King: return 8;
    case PieceKind::ProPawn: return 9;
    case PieceKind::ProLance: return 10;
    case PieceKind::ProKnight: return 11;
    case PieceKind::ProSilver: return 12;
    case PieceKind::Horse: return 13;
    case PieceKind::Dragon: return 14;
    }
    return 0;
}

int pieceToAperyBoardIndex(Piece piece)
{
    if (piece == Piece::None) return 0;
    return pieceKindToAperyBoardIndex(pieceKind(piece)) + (isWhitePiece(piece) ? 16 : 0);
}

int aperySquare(int file, int rank)
{
    return (file - 1) * 9 + (rank - 1);
}

int sfenPlyOrDefault(const QString &sfen)
{
    const QString field = UsiPosition::sfenOf(sfen).section(QLatin1Char(' '), 3, 3, QString::SectionSkipEmpty);
    bool ok = false;
    const int ply = field.toInt(&ok);
    return (ok && ply >= 1) ? ply : 1;
}

class AperyBinBookSource final : public JosekiBookSource
{
public:
    AperyBinBookSource(std::unique_ptr<QFile> file, qint64 entryCount)
        : m_file(std::move(file))
        , m_entryCount(entryCount)
        , m_cache(kCacheCapacity)
    {
    }

    bool isEmpty() const override { return m_entryCount <= 0; }

    /// Apery .bin は 16 バイト固定長の指し手配列であり、ユニーク局面数は O(1) で算出しない
    std::optional<int> positionCount() const override { return std::nullopt; }

    bool contains(const QString &sfen) const override
    {
        return !movesAt(sfen).isEmpty();
    }

    QString registeredSfen(const QString &sfen) const override
    {
        if (movesAt(sfen).isEmpty()) return QString();
        return SfenUtils::normalizeSfenKey(sfen) + QLatin1Char(' ') + QString::number(sfenPlyOrDefault(sfen));
    }

    QList<int> registeredPlies(const QString &sfen) const override
    {
        if (movesAt(sfen).isEmpty()) return {};
        return {sfenPlyOrDefault(sfen)};
    }

    QList<JosekiMove> movesAt(const QString &sfen) const override
    {
        const std::optional<std::uint64_t> key = AperyBookCodec::hashFromSfen(sfen);
        if (!key) return {};
        return lookupByKey(*key);
    }

    QList<JosekiMove> movesAt(const Position &position) const override
    {
        return lookupByKey(AperyBookCodec::hash(position));
    }

private:
    QList<JosekiMove> lookupByKey(std::uint64_t key) const
    {
        if (m_entryCount <= 0 || !m_file) return {};

        QMutexLocker locker(&m_mutex);
        if (const QList<JosekiMove> *cached = m_cache.find(key)) {
            return *cached;
        }

        // lower_bound 二分探索（昇順の 64bit Zobrist キーで最初に key 以上になる位置）
        qint64 lo = 0;
        qint64 hi = m_entryCount;
        std::array<unsigned char, kAperyEntrySize> buf{};

        while (lo < hi) {
            const qint64 mid = lo + (hi - lo) / 2;
            if (!JosekiRegularFile::readExactAt(*m_file, mid * kAperyEntrySize,
                                                reinterpret_cast<char *>(buf.data()), 8)) {
                return {};
            }
            const std::uint64_t midKey = readU64Le(buf.data());
            if (midKey < key) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }

        QList<JosekiMove> moves;
        if (lo < m_entryCount) {
            QSet<QString> seenMoves;
            // 連続する同一キーのエントリをチャンク読み込みする
            constexpr qint64 kBatch = 64;
            std::array<unsigned char, kBatch * kAperyEntrySize> batch{};
            qint64 idx = lo;
            while (idx < m_entryCount && moves.size() < kMaxMovesPerKey) {
                const qint64 count = std::min(kBatch, m_entryCount - idx);
                if (!JosekiRegularFile::readExactAt(*m_file, idx * kAperyEntrySize,
                                                    reinterpret_cast<char *>(batch.data()),
                                                    count * kAperyEntrySize)) {
                    break;
                }
                bool stopped = false;
                for (qint64 i = 0; i < count; ++i) {
                    const unsigned char *rec = batch.data() + static_cast<size_t>(i * kAperyEntrySize);
                    const std::uint64_t recKey = readU64Le(rec);
                    if (recKey != key) {
                        stopped = true;
                        break;
                    }
                    const std::uint16_t rawMove = readU16Le(rec + 8);
                    const std::uint16_t freq = readU16Le(rec + 10);
                    const std::int32_t score = readI32Le(rec + 12);
                    const std::optional<QString> usi = AperyBookCodec::decodeMove16(rawMove);
                    if (!usi || seenMoves.contains(*usi)) continue;
                    seenMoves.insert(*usi);

                    JosekiMove move;
                    move.move = *usi;
                    move.value = score;
                    move.depth = 0;
                    move.frequency = static_cast<int>(freq);
                    moves.append(std::move(move));
                    if (moves.size() >= kMaxMovesPerKey) {
                        stopped = true;
                        break;
                    }
                }
                if (stopped) break;
                idx += count;
            }
        }

        m_cache.put(key, moves);
        return moves;
    }

    mutable QMutex m_mutex;
    mutable std::unique_ptr<QFile> m_file;
    qint64 m_entryCount = 0;
    mutable BoundedCache<std::uint64_t, QList<JosekiMove>, CacheEvictionPolicy::Lru> m_cache;
};

} // namespace

// ============================================================
// AperyBookCodec
// ============================================================

std::uint64_t AperyBookCodec::hash(const Position &position)
{
    const AperyZobristTable &table = zobristTable();
    std::uint64_t key = 0;

    // 盤上の駒（空升は XOR しない）
    for (int file = 1; file <= Position::kFiles; ++file) {
        for (int rank = 1; rank <= Position::kRanks; ++rank) {
            const Piece p = position.pieceAt(file, rank);
            if (p == Piece::None) continue;
            const int pIdx = pieceToAperyBoardIndex(p);
            const int sq = aperySquare(file, rank);
            key ^= table.piece[static_cast<size_t>(pIdx)][static_cast<size_t>(sq)];
        }
    }

    // 手番側の持ち駒（Apery の HandPiece 順: 歩0, 香1, 桂2, 銀3, 金4, 角5, 飛6 ＝ ShogiBoardQ の PieceKind 0..6）
    const Turn side = position.sideToMove();
    for (int hp = 0; hp < kAperyHandPieceCount; ++hp) {
        const Piece handPiece = makePiece(side, static_cast<PieceKind>(hp));
        const int count = std::clamp(position.handCount(handPiece), 0, kAperyHandMaxCount - 1);
        key ^= table.hand[static_cast<size_t>(hp)][static_cast<size_t>(count)];
    }

    if (side == Turn::White) {
        key ^= table.turn;
    }
    return key;
}

std::optional<std::uint64_t> AperyBookCodec::hashFromSfen(QStringView sfen)
{
    const std::optional<Position> pos = SfenUtils::positionFromSfenLike(sfen.toString());
    if (!pos) return std::nullopt;
    return hash(*pos);
}

std::optional<std::uint16_t> AperyBookCodec::encodeMove16(QStringView usiMove)
{
    const std::optional<UsiMove> parsed = UsiMove::parse(usiMove);
    if (!parsed || !parsed->isValid() || usiMove.trimmed().size() != usiMove.size()) {
        return std::nullopt;
    }
    if (parsed->isDrop() && !usiMove.at(0).isUpper()) {
        return std::nullopt;
    }

    const std::uint16_t toSq = static_cast<std::uint16_t>(aperySquare(parsed->to.file, parsed->to.rank));
    std::uint16_t fromVal = 0;
    if (parsed->isDrop()) {
        const int aperyIdx = pieceKindToAperyBoardIndex(pieceKind(parsed->drop));
        if (aperyIdx < 1 || aperyIdx > 7) return std::nullopt;
        fromVal = static_cast<std::uint16_t>(81 + aperyIdx - 1);
    } else {
        fromVal = static_cast<std::uint16_t>(aperySquare(parsed->from.file, parsed->from.rank));
    }
    const std::uint16_t promBit = parsed->promote ? static_cast<std::uint16_t>(1u << 14) : 0u;
    return static_cast<std::uint16_t>(promBit | (fromVal << 7) | toSq);
}

std::optional<QString> AperyBookCodec::decodeMove16(std::uint16_t fromToPro)
{
    if ((fromToPro & 0x8000u) != 0u) return std::nullopt;
    const unsigned toSq = fromToPro & 0x7Fu;
    const unsigned fromVal = (fromToPro >> 7) & 0x7Fu;
    const bool promote = ((fromToPro >> 14) & 1u) != 0u;
    if (toSq >= 81u) return std::nullopt;

    const char toFile = static_cast<char>('1' + static_cast<int>(toSq / 9u));
    const char toRank = static_cast<char>('a' + static_cast<int>(toSq % 9u));

    if (fromVal < 81u) {
        if (fromVal == toSq) return std::nullopt;
        const char fromFile = static_cast<char>('1' + static_cast<int>(fromVal / 9u));
        const char fromRank = static_cast<char>('a' + static_cast<int>(fromVal % 9u));
        QString usi;
        usi.reserve(promote ? 5 : 4);
        usi.append(QLatin1Char(fromFile));
        usi.append(QLatin1Char(fromRank));
        usi.append(QLatin1Char(toFile));
        usi.append(QLatin1Char(toRank));
        if (promote) usi.append(QLatin1Char('+'));
        return usi;
    }

    if (fromVal >= 81u && fromVal < 88u) {
        if (promote) return std::nullopt;
        QString usi;
        usi.reserve(4);
        usi.append(QLatin1Char(kAperyDropLetters[fromVal - 81u]));
        usi.append(QLatin1Char('*'));
        usi.append(QLatin1Char(toFile));
        usi.append(QLatin1Char(toRank));
        return usi;
    }

    return std::nullopt;
}

JosekiLoadResult AperyBookCodec::openOnTheFly(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    auto file = std::make_unique<QFile>();
    qint64 fileSize = 0;
    if (!JosekiRegularFile::openReadOnly(filePath, 0, *file, fileSize, &result.errorMessage)) {
        return result;
    }

    if (fileSize % kAperyEntrySize != 0) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはApery定跡フォーマット(.bin)ではありません（サイズが16バイトの倍数ではありません）。\nファイル: %1"))
                                  .arg(filePath);
        return result;
    }

    const qint64 entryCount = fileSize / kAperyEntrySize;
    if (entryCount > 0) {
        // 先頭ブロックのソート順と指し手妥当性を検証
        const qint64 headCount = std::min(entryCount, kValidateHeadEntries);
        QByteArray headBuf(headCount * kAperyEntrySize, Qt::Uninitialized);
        if (!JosekiRegularFile::readExactAt(*file, 0, headBuf.data(), headBuf.size())) {
            result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                "Apery定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
            return result;
        }

        std::uint64_t prevKey = 0;
        for (qint64 i = 0; i < headCount; ++i) {
            if ((i & 0x3FF) == 0 && isCanceled(cancel)) {
                result.canceled = true;
                return result;
            }
            const auto *rec = reinterpret_cast<const unsigned char *>(headBuf.constData())
                              + static_cast<size_t>(i * kAperyEntrySize);
            const std::uint64_t key = readU64Le(rec);
            const std::uint16_t rawMove = readU16Le(rec + 8);
            if (i > 0 && key < prevKey) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "Apery定跡ファイルのキーが昇順に並んでいません。\nファイル: %1")).arg(filePath);
                return result;
            }
            if (!decodeMove16(rawMove).has_value()) {
                result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                    "このファイルはApery定跡フォーマット(.bin)ではありません（指し手データが不正です）。\nファイル: %1"))
                                          .arg(filePath);
                return result;
            }
            prevKey = key;
        }

        // 大規模ファイルでは等間隔サンプリングでも昇順・指し手妥当性を確認
        if (entryCount > headCount) {
            std::array<unsigned char, kAperyEntrySize> rec{};
            std::uint64_t samplePrev = prevKey;
            for (int s = 1; s <= kValidateSamplePoints; ++s) {
                if (isCanceled(cancel)) {
                    result.canceled = true;
                    return result;
                }
                const qint64 idx = headCount + ((entryCount - 1 - headCount) * s) / kValidateSamplePoints;
                if (!JosekiRegularFile::readExactAt(*file, idx * kAperyEntrySize,
                                                    reinterpret_cast<char *>(rec.data()), kAperyEntrySize)) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "Apery定跡ファイルの読み込み中にエラーが発生しました。\nファイル: %1")).arg(filePath);
                    return result;
                }
                const std::uint64_t key = readU64Le(rec.data());
                const std::uint16_t rawMove = readU16Le(rec.data() + 8);
                if (key < samplePrev) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "Apery定跡ファイルのキーが昇順に並んでいません。\nファイル: %1")).arg(filePath);
                    return result;
                }
                if (!decodeMove16(rawMove).has_value()) {
                    result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook",
                        "このファイルはApery定跡フォーマット(.bin)ではありません（指し手データが不正です）。\nファイル: %1"))
                                              .arg(filePath);
                    return result;
                }
                samplePrev = key;
            }
        }
    }

    result.readOnlySource = std::make_shared<AperyBinBookSource>(std::move(file), entryCount);
    result.success = true;
    qCInfo(lcKifu) << "Opened Apery book on-the-fly with" << entryCount << "entries:" << filePath;
    return result;
}
