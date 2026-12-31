/// @file kifulibraryrepository.cpp
/// @brief 棋譜ライブラリ・同一局面索引・個人戦績集計の SQLite リポジトリ実装

#include "kifulibraryrepository.h"

#include "apppaths.h"
#include "gamedatetext.h"
#include "kifulibraryfolders.h"
#include "privatesqlitedb.h"

#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <algorithm>
#include <utility>

namespace {

/// 2: 対局日を "YYYY-MM-DD" にそろえた（版 1 は「2024年05月05日」の形を読めずにそのまま入れていた）
constexpr int kSchemaVersion = 2;

/// Qt の QSQLITE ドライバは null QString (QString()) を SQL NULL としてバインドするため、NOT NULL 列用に空文字へ正規化する
QString nonNullText(const QString& s)
{
    return s.isNull() ? QString(QLatin1String("")) : s;
}

void addOutcomeToTally(KifuPlayerStats::Tally& tally, int myWinCode, int recordWinnerCode)
{
    ++tally.games;
    if (recordWinnerCode == myWinCode) {
        ++tally.wins;
    } else if (recordWinnerCode == KifuLibraryWinner::kNoneOrDraw) {
        ++tally.draws;
    } else {
        ++tally.losses;
    }
}

QList<KifuPlayerStats::BreakdownRow> sortedBreakdown(const QHash<QString, KifuPlayerStats::Tally>& map)
{
    QList<KifuPlayerStats::BreakdownRow> rows;
    rows.reserve(map.size());
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        rows.append({it.key(), it.value()});
    }
    std::sort(rows.begin(), rows.end(), [](const KifuPlayerStats::BreakdownRow& a,
                                           const KifuPlayerStats::BreakdownRow& b) {
        if (a.tally.games != b.tally.games) return a.tally.games > b.tally.games;
        if (a.tally.wins != b.tally.wins) return a.tally.wins > b.tally.wins;
        return a.id < b.id;
    });
    return rows;
}

KifuLibraryRecord readRecordRow(const QSqlQuery& q)
{
    KifuLibraryRecord r;
    r.id = q.value(0).toLongLong();
    r.filePath = q.value(1).toString();
    r.fileSize = q.value(2).toLongLong();
    r.fileMtimeMs = q.value(3).toLongLong();
    r.gameDate = q.value(4).toString();
    r.blackPlayer = q.value(5).toString();
    r.whitePlayer = q.value(6).toString();
    r.handicap = q.value(7).toString();
    r.event = q.value(8).toString();
    r.moveCount = q.value(9).toInt();
    r.winnerCode = q.value(10).toInt();
    r.terminalCode = q.value(11).toString();
    r.blackOpeningId = q.value(12).toString();
    r.whiteOpeningId = q.value(13).toString();
    r.blackCastleId = q.value(14).toString();
    r.whiteCastleId = q.value(15).toString();
    r.headerOpening = q.value(16).toString();
    return r;
}

} // namespace

KifuLibraryRepository::KifuLibraryRepository(const QString& dataDirectory, QObject* parent)
    : QObject(parent)
    , m_dataDirectory(dataDirectory)
{
}

KifuLibraryRepository::~KifuLibraryRepository()
{
    PrivateSqliteDb::closeAndRemove(m_db);
}

bool KifuLibraryRepository::open()
{
    if (m_db.isOpen()) return true;
    m_error.clear();

    const QString dir = m_dataDirectory.isEmpty() ? AppPaths::dataDirectory() : m_dataDirectory;
    const QString dbPath = QDir(dir).filePath(QStringLiteral("kifu_library.sqlite"));
    m_db = PrivateSqliteDb::createConnection(QStringLiteral("kifu_library_"), dbPath);
    if (!PrivateSqliteDb::openPrivate(m_db, dir, &m_error)) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    PrivateSqliteDb::configureWal(m_db);
    if (!createTables()) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    if (PrivateSqliteDb::schemaVersion(m_db) < 2 && !normalizeStoredDates()) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    PrivateSqliteDb::ensureSchemaVersion(m_db, kSchemaVersion);
    return true;
}

bool KifuLibraryRepository::createTables()
{
    QSqlQuery q(m_db);
    const QStringList ddl = {
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS kifu_records ("
            "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  file_path TEXT NOT NULL UNIQUE,"
            "  file_size INTEGER NOT NULL DEFAULT 0,"
            "  file_mtime_ms INTEGER NOT NULL DEFAULT 0,"
            "  game_date TEXT NOT NULL DEFAULT '',"
            "  black_player TEXT NOT NULL DEFAULT '',"
            "  white_player TEXT NOT NULL DEFAULT '',"
            "  handicap TEXT NOT NULL DEFAULT '',"
            "  event TEXT NOT NULL DEFAULT '',"
            "  move_count INTEGER NOT NULL DEFAULT 0,"
            "  winner_code INTEGER NOT NULL DEFAULT 0,"
            "  terminal_code TEXT NOT NULL DEFAULT '',"
            "  black_opening_id TEXT NOT NULL DEFAULT '',"
            "  white_opening_id TEXT NOT NULL DEFAULT '',"
            "  black_castle_id TEXT NOT NULL DEFAULT '',"
            "  white_castle_id TEXT NOT NULL DEFAULT '',"
            "  header_opening TEXT NOT NULL DEFAULT ''"
            ")"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_kifu_records_date "
            "  ON kifu_records (game_date DESC, id DESC)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS kifu_positions ("
            "  pos_blob BLOB NOT NULL,"
            "  record_id INTEGER NOT NULL,"
            "  PRIMARY KEY (pos_blob, record_id)"
            ") WITHOUT ROWID"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_kifu_positions_record "
            "  ON kifu_positions (record_id)"),
    };
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_error = q.lastError().text();
            return false;
        }
    }
    return true;
}

bool KifuLibraryRepository::normalizeStoredDates()
{
    QHash<qint64, QString> dates;
    QSqlQuery read(m_db);
    if (!read.exec(QStringLiteral("SELECT id, game_date FROM kifu_records WHERE game_date NOT GLOB "
                                  "'[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'"))) {
        m_error = read.lastError().text();
        return false;
    }
    while (read.next()) {
        const QString date = GameDateText::isoDate(read.value(1).toString());
        if (!date.isEmpty()) dates.insert(read.value(0).toLongLong(), date);
    }
    read.finish();
    if (dates.isEmpty()) return true;

    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    QSqlQuery write(m_db);
    write.prepare(QStringLiteral("UPDATE kifu_records SET game_date = ? WHERE id = ?"));
    for (auto it = dates.cbegin(); it != dates.cend(); ++it) {
        write.bindValue(0, it.value());
        write.bindValue(1, it.key());
        if (!write.exec()) {
            m_error = write.lastError().text();
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}

int KifuLibraryRepository::totalRecordCount()
{
    if (!open()) return 0;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM kifu_records")) && q.next()) {
        return q.value(0).toInt();
    }
    return 0;
}

QHash<QString, KifuLibraryScanner::FileStamp> KifuLibraryRepository::knownFileStamps()
{
    QHash<QString, KifuLibraryScanner::FileStamp> result;
    if (!open()) return result;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT file_path, file_size, file_mtime_ms FROM kifu_records"))) {
        while (q.next()) {
            result.insert(q.value(0).toString(), {q.value(1).toLongLong(), q.value(2).toLongLong()});
        }
    }
    return result;
}

bool KifuLibraryRepository::upsertOneInTransaction(const KifuLibraryScannedGame& game)
{
    const KifuLibraryRecord& r = game.record;
    if (r.filePath.isEmpty()) return false;

    QSqlQuery up(m_db);
    up.prepare(QStringLiteral(
        "INSERT INTO kifu_records ("
        "  file_path, file_size, file_mtime_ms, game_date, black_player, white_player,"
        "  handicap, event, move_count, winner_code, terminal_code,"
        "  black_opening_id, white_opening_id, black_castle_id, white_castle_id, header_opening"
        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(file_path) DO UPDATE SET"
        "  file_size = excluded.file_size,"
        "  file_mtime_ms = excluded.file_mtime_ms,"
        "  game_date = excluded.game_date,"
        "  black_player = excluded.black_player,"
        "  white_player = excluded.white_player,"
        "  handicap = excluded.handicap,"
        "  event = excluded.event,"
        "  move_count = excluded.move_count,"
        "  winner_code = excluded.winner_code,"
        "  terminal_code = excluded.terminal_code,"
        "  black_opening_id = excluded.black_opening_id,"
        "  white_opening_id = excluded.white_opening_id,"
        "  black_castle_id = excluded.black_castle_id,"
        "  white_castle_id = excluded.white_castle_id,"
        "  header_opening = excluded.header_opening"));
    up.addBindValue(nonNullText(r.filePath));
    up.addBindValue(r.fileSize);
    up.addBindValue(r.fileMtimeMs);
    up.addBindValue(nonNullText(r.gameDate));
    up.addBindValue(nonNullText(r.blackPlayer));
    up.addBindValue(nonNullText(r.whitePlayer));
    up.addBindValue(nonNullText(r.handicap));
    up.addBindValue(nonNullText(r.event));
    up.addBindValue(r.moveCount);
    up.addBindValue(r.winnerCode);
    up.addBindValue(nonNullText(r.terminalCode));
    up.addBindValue(nonNullText(r.blackOpeningId));
    up.addBindValue(nonNullText(r.whiteOpeningId));
    up.addBindValue(nonNullText(r.blackCastleId));
    up.addBindValue(nonNullText(r.whiteCastleId));
    up.addBindValue(nonNullText(r.headerOpening));
    if (!up.exec()) {
        m_error = up.lastError().text();
        return false;
    }

    QSqlQuery idQuery(m_db);
    idQuery.prepare(QStringLiteral("SELECT id FROM kifu_records WHERE file_path = ?"));
    idQuery.addBindValue(r.filePath);
    if (!idQuery.exec() || !idQuery.next()) {
        m_error = idQuery.lastError().text();
        return false;
    }
    const qint64 recordId = idQuery.value(0).toLongLong();

    QSqlQuery delPos(m_db);
    delPos.prepare(QStringLiteral("DELETE FROM kifu_positions WHERE record_id = ?"));
    delPos.addBindValue(recordId);
    if (!delPos.exec()) {
        m_error = delPos.lastError().text();
        return false;
    }

    if (!game.positionBlobs.isEmpty()) {
        QSqlQuery insPos(m_db);
        insPos.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO kifu_positions (pos_blob, record_id) VALUES (?, ?)"));
        for (const QByteArray& blob : game.positionBlobs) {
            insPos.bindValue(0, blob);
            insPos.bindValue(1, recordId);
            if (!insPos.exec()) {
                m_error = insPos.lastError().text();
                return false;
            }
        }
    }
    return true;
}

bool KifuLibraryRepository::upsertGames(const QList<KifuLibraryScannedGame>& games)
{
    if (games.isEmpty()) return open();
    if (!open()) return false;
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    for (const KifuLibraryScannedGame& game : games) {
        if (!upsertOneInTransaction(game)) {
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    emit libraryChanged();
    return true;
}

bool KifuLibraryRepository::upsertSingleFile(const QString& filePath, const JosekiOpeningDetector& detector)
{
    const std::optional<KifuLibraryScannedGame> scanned = KifuLibraryScanner::scanFile(filePath, detector);
    if (!scanned) return false;
    return upsertGames({*scanned});
}

int KifuLibraryRepository::removeOutside(const QStringList& folders)
{
    const KifuLibraryFolders targets(folders);
    return removeRecordsIf([&targets](const QString& path) { return !targets.covers(path); });
}

int KifuLibraryRepository::pruneAfterScan(const QStringList& folders, const QSet<QString>& presentPaths)
{
    const KifuLibraryFolders targets(folders);
    return removeRecordsIf([&targets, &presentPaths](const QString& path) {
        return !targets.covers(path) || (targets.coversOnDisk(path) && !presentPaths.contains(path));
    });
}

int KifuLibraryRepository::removeRecordsIf(const std::function<bool(const QString& canonicalPath)>& isStale)
{
    if (!open()) return 0;

    QList<qint64> staleIds;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT id, file_path FROM kifu_records"))) {
        m_error = q.lastError().text();
        return 0;
    }
    while (q.next()) {
        if (isStale(q.value(1).toString())) staleIds.append(q.value(0).toLongLong());
    }
    if (staleIds.isEmpty()) return 0;

    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return 0;
    }
    QSqlQuery delPos(m_db);
    delPos.prepare(QStringLiteral("DELETE FROM kifu_positions WHERE record_id = ?"));
    QSqlQuery delRec(m_db);
    delRec.prepare(QStringLiteral("DELETE FROM kifu_records WHERE id = ?"));
    for (const qint64 id : std::as_const(staleIds)) {
        delPos.bindValue(0, id);
        delRec.bindValue(0, id);
        if (!delPos.exec() || !delRec.exec()) {
            m_error = (delPos.lastError().isValid() ? delPos : delRec).lastError().text();
            m_db.rollback();
            return 0;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return 0;
    }
    emit libraryChanged();
    return static_cast<int>(staleIds.size());
}

QList<KifuLibraryRecord> KifuLibraryRepository::search(const KifuLibraryQuery& query)
{
    QList<KifuLibraryRecord> results;
    if (!open()) return results;

    QString sql = QStringLiteral(
        "SELECT r.id, r.file_path, r.file_size, r.file_mtime_ms, r.game_date,"
        "       r.black_player, r.white_player, r.handicap, r.event, r.move_count,"
        "       r.winner_code, r.terminal_code, r.black_opening_id, r.white_opening_id,"
        "       r.black_castle_id, r.white_castle_id, r.header_opening "
        "FROM kifu_records r ");
    QVariantList binds;
    QStringList where;

    if (!query.positionBlob.isEmpty()) {
        sql += QStringLiteral("INNER JOIN kifu_positions p ON p.record_id = r.id ");
        where.append(QStringLiteral("p.pos_blob = ?"));
        binds.append(query.positionBlob);
    }
    if (!query.playerText.trimmed().isEmpty()) {
        const QString pat = QStringLiteral("%") + query.playerText.trimmed() + QStringLiteral("%");
        where.append(QStringLiteral("(r.black_player LIKE ? OR r.white_player LIKE ?)"));
        binds.append(pat);
        binds.append(pat);
    }
    if (!query.keyword.trimmed().isEmpty()) {
        const QString pat = QStringLiteral("%") + query.keyword.trimmed() + QStringLiteral("%");
        where.append(QStringLiteral(
            "(r.file_path LIKE ? OR r.event LIKE ? OR r.black_player LIKE ? OR r.white_player LIKE ? OR r.header_opening LIKE ?)"));
        for (int i = 0; i < 5; ++i) binds.append(pat);
    }
    if (!query.openingOrCastleId.isEmpty()) {
        where.append(QStringLiteral(
            "(r.black_opening_id = ? OR r.white_opening_id = ? OR r.black_castle_id = ? OR r.white_castle_id = ?)"));
        for (int i = 0; i < 4; ++i) binds.append(query.openingOrCastleId);
    }
    if (!query.handicap.isEmpty()) {
        where.append(QStringLiteral("r.handicap = ?"));
        binds.append(query.handicap);
    }
    switch (query.result) {
    case KifuLibraryQuery::ResultFilter::BlackWin:
        where.append(QStringLiteral("r.winner_code = 1"));
        break;
    case KifuLibraryQuery::ResultFilter::WhiteWin:
        where.append(QStringLiteral("r.winner_code = 2"));
        break;
    case KifuLibraryQuery::ResultFilter::DrawOrOther:
        where.append(QStringLiteral("r.winner_code = 0"));
        break;
    case KifuLibraryQuery::ResultFilter::All:
        break;
    }

    if (!where.isEmpty()) {
        sql += QStringLiteral("WHERE ") + where.join(QStringLiteral(" AND ")) + QLatin1Char(' ');
    }
    sql += QStringLiteral("ORDER BY r.game_date DESC, r.file_mtime_ms DESC, r.id DESC LIMIT ?");
    binds.append(qBound(1, query.limit, 10000));

    QSqlQuery q(m_db);
    q.prepare(sql);
    for (const QVariant& v : binds) q.addBindValue(v);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return results;
    }
    while (q.next()) {
        results.append(readRecordRow(q));
    }
    return results;
}

QStringList KifuLibraryRepository::distinctOpeningAndCastleIds()
{
    QStringList list;
    if (!open()) return list;
    QSet<QString> ids;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral(
            "SELECT black_opening_id, white_opening_id, black_castle_id, white_castle_id FROM kifu_records"))) {
        while (q.next()) {
            for (int col = 0; col < 4; ++col) {
                const QString val = q.value(col).toString();
                if (!val.isEmpty()) ids.insert(val);
            }
        }
    }
    list = ids.values();
    list.sort();
    return list;
}

QStringList KifuLibraryRepository::distinctHandicaps()
{
    QStringList list;
    if (!open()) return list;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral(
            "SELECT DISTINCT handicap FROM kifu_records WHERE handicap <> '' ORDER BY handicap"))) {
        while (q.next()) list.append(q.value(0).toString());
    }
    return list;
}

QStringList KifuLibraryRepository::frequentPlayerNames(int maxCount)
{
    QStringList result;
    if (!open() || maxCount <= 0) return result;
    QHash<QString, int> freq;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT black_player, white_player FROM kifu_records"))) {
        while (q.next()) {
            for (int col = 0; col < 2; ++col) {
                const QString name = q.value(col).toString().trimmed();
                if (!name.isEmpty()) ++freq[name];
            }
        }
    }
    QList<QPair<QString, int>> pairs;
    for (auto it = freq.cbegin(); it != freq.cend(); ++it) {
        pairs.append({it.key(), it.value()});
    }
    std::sort(pairs.begin(), pairs.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? (a.second > b.second) : (a.first < b.first);
    });
    for (int i = 0; i < qMin(maxCount, static_cast<int>(pairs.size())); ++i) {
        result.append(pairs.at(i).first);
    }
    return result;
}

KifuPlayerStats KifuLibraryRepository::computePlayerStats(const QStringList& playerNames,
                                                          const QString& handicapFilter)
{
    KifuPlayerStats stats;
    if (!open()) return stats;

    QSet<QString> normalizedNames;
    for (const QString& raw : playerNames) {
        const QString clean = raw.trimmed().toCaseFolded();
        if (!clean.isEmpty()) normalizedNames.insert(clean);
    }
    if (normalizedNames.isEmpty()) return stats;

    QString sql = QStringLiteral(
        "SELECT black_player, white_player, winner_code,"
        "       black_opening_id, white_opening_id, black_castle_id, white_castle_id "
        "FROM kifu_records");
    QSqlQuery q(m_db);
    if (!handicapFilter.isEmpty()) {
        q.prepare(sql + QStringLiteral(" WHERE handicap = ?"));
        q.addBindValue(handicapFilter);
    } else {
        q.prepare(sql);
    }
    if (!q.exec()) return stats;

    QHash<QString, KifuPlayerStats::Tally> myOpenings;
    QHash<QString, KifuPlayerStats::Tally> myCastles;
    QHash<QString, KifuPlayerStats::Tally> oppOpenings;

    while (q.next()) {
        const QString black = q.value(0).toString().trimmed().toCaseFolded();
        const QString white = q.value(1).toString().trimmed().toCaseFolded();
        const bool isBlack = normalizedNames.contains(black);
        const bool isWhite = normalizedNames.contains(white);
        // どちらにも該当しない局、または先後とも同名（一人研究など）の局は個人勝敗から除外する
        if (isBlack == isWhite) continue;

        const int winner = q.value(2).toInt();
        const int myWinCode = isBlack ? KifuLibraryWinner::kBlack : KifuLibraryWinner::kWhite;
        const QString myOpening = q.value(isBlack ? 3 : 4).toString();
        const QString oppOpening = q.value(isBlack ? 4 : 3).toString();
        const QString myCastle = q.value(isBlack ? 5 : 6).toString();

        addOutcomeToTally(stats.total, myWinCode, winner);
        addOutcomeToTally(isBlack ? stats.asBlack : stats.asWhite, myWinCode, winner);
        addOutcomeToTally(myOpenings[myOpening], myWinCode, winner);
        addOutcomeToTally(myCastles[myCastle], myWinCode, winner);
        addOutcomeToTally(oppOpenings[oppOpening], myWinCode, winner);
    }

    stats.byMyOpening = sortedBreakdown(myOpenings);
    stats.byMyCastle = sortedBreakdown(myCastles);
    stats.byOpponentOpening = sortedBreakdown(oppOpenings);
    return stats;
}
