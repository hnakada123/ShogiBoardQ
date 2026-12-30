/// @file kifulibraryscanner.cpp
/// @brief 棋譜ファイル・フォルダ走査と戦型判定・圧縮局面抽出の実装

#include "kifulibraryscanner.h"

#include "gameinfo.h"
#include "gameinfokeys.h"
#include "josekiimport.h"
#include "josekiopeningdetector.h"
#include "kifuloadparser.h"
#include "packedsfen.h"
#include "recordentry.h"
#include "sfenutils.h"
#include "terminaltype.h"

#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

namespace KifuLibraryScanner {

namespace {

constexpr int kOpeningDetectMaxPlies = 80;
constexpr int kMaxIndexedPositionsPerGame = 512;

QString findHeaderValue(const QList<KifGameInfoItem>& items, const QString& key)
{
    for (const KifGameInfoItem& item : items) {
        if (item.key.trimmed() == key) {
            const QString val = item.value.trimmed();
            if (!val.isEmpty()) return val;
        }
    }
    return {};
}

QString normalizeGameDate(const QList<KifGameInfoItem>& items, const QFileInfo& info)
{
    QString raw = findHeaderValue(items, GameInfoKeys::kGameDate);
    if (raw.isEmpty()) raw = findHeaderValue(items, GameInfoKeys::kStartDateTime);
    if (!raw.isEmpty()) {
        static const QRegularExpression dateRe(QStringLiteral(R"((\d{4})[\/\-\.](\d{1,2})[\/\-\.](\d{1,2}))"));
        const QRegularExpressionMatch m = dateRe.match(raw);
        if (m.hasMatch()) {
            return QStringLiteral("%1-%2-%3")
                .arg(m.captured(1))
                .arg(m.captured(2).toInt(), 2, 10, QLatin1Char('0'))
                .arg(m.captured(3).toInt(), 2, 10, QLatin1Char('0'));
        }
        return raw.left(16);
    }
    const QDateTime modified = info.lastModified();
    return modified.isValid() ? modified.date().toString(Qt::ISODate) : QString();
}

QList<QByteArray> extractUniquePositionBlobs(const QStringList& sfens)
{
    QList<QByteArray> blobs;
    QSet<QByteArray> seen;
    const int limit = qMin(static_cast<int>(sfens.size()), kMaxIndexedPositionsPerGame);
    blobs.reserve(limit);
    for (int i = 0; i < limit; ++i) {
        const QByteArray blob = packPositionBlob(sfens.at(i));
        if (!blob.isEmpty() && !seen.contains(blob)) {
            seen.insert(blob);
            blobs.append(blob);
        }
    }
    return blobs;
}

} // namespace

QByteArray packPositionBlob(const QString& sfen)
{
    const QString key = SfenUtils::normalizeSfenKey(sfen);
    if (key.isEmpty()) return {};
    const QByteArray utf8 = key.toUtf8();
    const std::optional<YaneuraouPacked::PackedSfen> packed = YaneuraouPacked::packFromSfenKey(utf8);
    if (!packed) return {};
    return QByteArray(reinterpret_cast<const char*>(packed->data()), static_cast<qsizetype>(packed->size()));
}

std::optional<KifuLibraryScannedGame> scanFile(const QString& filePath,
                                               const JosekiOpeningDetector& detector,
                                               const CancelFlag& cancel)
{
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) return std::nullopt;
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty()) return std::nullopt;

    const KifuLoadResult loaded = KifuLoadParser::parseFile(canonical, std::nullopt, cancel);
    if (cancel && cancel->load(std::memory_order_relaxed)) return std::nullopt;
    if (!loaded.success || loaded.positionOnly) return std::nullopt;

    const RecordLine& main = loaded.record.mainline;
    KifuLibraryScannedGame out;
    KifuLibraryRecord& rec = out.record;
    rec.filePath = canonical;
    rec.fileSize = info.size();
    rec.fileMtimeMs = info.lastModified().toMSecsSinceEpoch();
    rec.gameDate = normalizeGameDate(loaded.gameInfo, info);
    rec.blackPlayer = GameInfo::playerName(loaded.gameInfo, Turn::Black).trimmed();
    rec.whitePlayer = GameInfo::playerName(loaded.gameInfo, Turn::White).trimmed();
    rec.handicap = findHeaderValue(loaded.gameInfo, GameInfoKeys::kHandicap);
    if (rec.handicap.isEmpty()) {
        rec.handicap = GameInfo::handicapLabel(loaded.startSfen());
    }
    rec.event = findHeaderValue(loaded.gameInfo, GameInfoKeys::kEvent);
    if (rec.event.isEmpty()) {
        rec.event = findHeaderValue(loaded.gameInfo, GameInfoKeys::kTitle);
    }
    rec.headerOpening = findHeaderValue(loaded.gameInfo, GameInfoKeys::kOpening);
    rec.moveCount = main.moveCount();

    if (const RecordEntry* term = main.terminal()) {
        rec.terminalCode = term->terminal == TerminalType::Custom
            ? term->terminalText
            : TerminalTypes::label(term->terminal);
        if (const std::optional<Turn> win = term->winner()) {
            rec.winnerCode = (*win == Turn::Black) ? KifuLibraryWinner::kBlack : KifuLibraryWinner::kWhite;
        }
    }

    const QStringList sfens = main.sfens();
    if (!sfens.isEmpty() && detector.indexedCourseCount() > 0) {
        const JosekiOpeningDetector::Result detected =
            detector.detect(sfens.mid(0, kOpeningDetectMaxPlies + 1));
        if (detected.black.opening) rec.blackOpeningId = detected.black.opening->storageId;
        if (detected.white.opening) rec.whiteOpeningId = detected.white.opening->storageId;
        if (detected.black.castle) rec.blackCastleId = detected.black.castle->storageId;
        if (detected.white.castle) rec.whiteCastleId = detected.white.castle->storageId;
    }

    out.positionBlobs = extractUniquePositionBlobs(sfens);
    return out;
}

BatchResult scanDirectories(const QStringList& directories,
                            const QHash<QString, FileStamp>& knownStamps,
                            const JosekiOpeningDetector& detector,
                            const CancelFlag& cancel,
                            const std::function<void(int current, int total)>& onProgress)
{
    BatchResult result;
    const QStringList files = JosekiImport::expandPaths(directories);
    const int total = static_cast<int>(files.size());
    if (onProgress) onProgress(0, total);

    for (int i = 0; i < total; ++i) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            result.canceled = true;
            return result;
        }
        const QFileInfo info(files.at(i));
        const QString canonical = info.canonicalFilePath();
        if (canonical.isEmpty()) {
            ++result.skippedCount;
            if (onProgress) onProgress(i + 1, total);
            continue;
        }
        result.presentPaths.append(canonical);

        const FileStamp currentStamp{info.size(), info.lastModified().toMSecsSinceEpoch()};
        const auto knownIt = knownStamps.constFind(canonical);
        if (knownIt != knownStamps.constEnd() && *knownIt == currentStamp) {
            ++result.unchangedCount;
            if (onProgress) onProgress(i + 1, total);
            continue;
        }

        if (std::optional<KifuLibraryScannedGame> game = scanFile(canonical, detector, cancel)) {
            result.updated.append(std::move(*game));
        } else if (cancel && cancel->load(std::memory_order_relaxed)) {
            result.canceled = true;
            return result;
        } else {
            ++result.skippedCount;
        }
        if (onProgress) onProgress(i + 1, total);
    }
    return result;
}

} // namespace KifuLibraryScanner
