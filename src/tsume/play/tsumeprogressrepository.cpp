/// @file tsumeprogressrepository.cpp
/// @brief 詰将棋の挑戦・正答履歴リポジトリの実装

#include "tsumeprogressrepository.h"

#include "apppaths.h"
#include "tsumesqlitedb.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

namespace {
constexpr int kSchemaVersion = 1;
constexpr qsizetype kQueryBatchSize = 500;
} // namespace

QString TsumeProgressRepository::Progress::text() const
{
    if (solves > 0) {
        return QCoreApplication::translate("TsumeProgressRepository", "正解 ／ 挑戦%1回・正解%2回")
            .arg(attempts)
            .arg(solves);
    }
    if (attempts > 0) {
        return QCoreApplication::translate("TsumeProgressRepository", "未正解 ／ 挑戦%1回").arg(attempts);
    }
    return QCoreApplication::translate("TsumeProgressRepository", "まだ");
}

TsumeProgressRepository::TsumeProgressRepository(const QString& dataDirectory, QObject* parent)
    : QObject(parent)
    , m_dataDirectory(dataDirectory.isEmpty() ? AppPaths::dataDirectory() : dataDirectory)
{
    m_db = TsumeSqliteDb::createConnection(QStringLiteral("tsume-progress-"),
                                           m_dataDirectory + QStringLiteral("/tsume_progress.sqlite"));
}

TsumeProgressRepository::~TsumeProgressRepository()
{
    TsumeSqliteDb::closeAndRemove(m_db);
}

bool TsumeProgressRepository::open()
{
    m_error.clear();
    if (!TsumeSqliteDb::openPrivate(m_db, m_dataDirectory, &m_error)) return false;
    TsumeSqliteDb::configureWal(m_db);
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS progress ("
            "position TEXT PRIMARY KEY, "
            "attempts INTEGER NOT NULL DEFAULT 0, "
            "solves INTEGER NOT NULL DEFAULT 0, "
            "last_attempt TEXT, "
            "last_solved TEXT)"))
        || !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS solve_log ("
            "day TEXT NOT NULL, "
            "position TEXT NOT NULL, "
            "first INTEGER NOT NULL DEFAULT 0, "
            "elapsed_ms INTEGER NOT NULL DEFAULT 0, "
            "PRIMARY KEY(day, position))"))) {
        m_error = query.lastError().text();
        m_db.close();
        return false;
    }
    TsumeSqliteDb::ensureSchemaVersion(m_db, kSchemaVersion);
    return true;
}

TsumeProgressRepository::Progress TsumeProgressRepository::progress(const QString& id)
{
    return progress(QStringList{id}).value(id);
}

QHash<QString, TsumeProgressRepository::Progress> TsumeProgressRepository::progress(const QStringList& ids)
{
    QHash<QString, Progress> result;
    if (!m_db.isOpen()) return result;
    const QStringList uniqueIds = QSet<QString>(ids.cbegin(), ids.cend()).values();
    m_error.clear();
    for (qsizetype begin = 0; begin < uniqueIds.size(); begin += kQueryBatchSize) {
        const qsizetype count = std::min(kQueryBatchSize, uniqueIds.size() - begin);
        QStringList placeholders;
        placeholders.reserve(count);
        for (qsizetype i = 0; i < count; ++i) placeholders.append(QStringLiteral("?"));
        QSqlQuery query(m_db);
        query.prepare(QStringLiteral(
                          "SELECT position,attempts,solves,last_attempt,last_solved FROM progress WHERE position IN (")
                      + placeholders.join(QLatin1Char(',')) + QLatin1Char(')'));
        for (qsizetype i = 0; i < count; ++i) query.addBindValue(uniqueIds[begin + i]);
        if (!query.exec()) {
            m_error = query.lastError().text();
            return {};
        }
        while (query.next()) {
            result.insert(query.value(0).toString(),
                          Progress{query.value(1).toInt(), query.value(2).toInt(),
                                   query.value(3).toString(), query.value(4).toString()});
        }
    }
    return result;
}

bool TsumeProgressRepository::record(const QString& id, bool solved)
{
    if (!m_db.isOpen() || id.isEmpty()) return false;
    QSqlQuery query(m_db);
    query.prepare(
        solved
            ? QStringLiteral(
                  "INSERT INTO progress(position,attempts,solves,last_solved) VALUES(?,1,1,?) "
                  "ON CONFLICT(position) DO UPDATE SET solves=solves+1,last_solved=excluded.last_solved")
            : QStringLiteral(
                  "INSERT INTO progress(position,attempts,last_attempt) VALUES(?,1,?) "
                  "ON CONFLICT(position) DO UPDATE SET attempts=attempts+1,last_attempt=excluded.last_attempt"));
    query.addBindValue(id);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    m_error.clear();
    emit progressChanged(id);
    return true;
}

bool TsumeProgressRepository::recordAttempt(const QString& id)
{
    return record(id, false);
}

bool TsumeProgressRepository::recordSolved(const QString& id, qint64 elapsedMs)
{
    // 初めての正答かは、正答数を増やす前に決める
    return recordDay(id, elapsedMs) && record(id, true);
}

bool TsumeProgressRepository::recordDay(const QString& id, qint64 elapsedMs)
{
    if (!m_db.isOpen() || id.isEmpty()) return false;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO solve_log(day,position,first,elapsed_ms) "
        "VALUES(?,?,NOT EXISTS(SELECT 1 FROM progress WHERE position=? AND solves>0),?) "
        "ON CONFLICT(day,position) DO NOTHING"));
    query.addBindValue(QDate::currentDate().toString(Qt::ISODate));
    query.addBindValue(id);
    query.addBindValue(id);
    query.addBindValue(std::clamp<qint64>(elapsedMs, 0, kMaxElapsedMs));
    if (query.exec()) return true;
    m_error = query.lastError().text();
    return false;
}

QHash<QString, TsumeProgressRepository::DaySolve> TsumeProgressRepository::solvedOn(QDate day)
{
    QHash<QString, DaySolve> result;
    if (!m_db.isOpen()) return result;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT position,elapsed_ms,first FROM solve_log WHERE day=?"));
    query.addBindValue(day.toString(Qt::ISODate));
    if (!query.exec()) {
        m_error = query.lastError().text();
        return result;
    }
    while (query.next())
        result.insert(query.value(0).toString(), {query.value(1).toLongLong(), query.value(2).toBool()});
    return result;
}

int TsumeProgressRepository::solveStreak(QDate today)
{
    if (!m_db.isOpen()) return 0;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT DISTINCT day FROM solve_log WHERE day<=? ORDER BY day DESC"));
    query.addBindValue(today.toString(Qt::ISODate));
    if (!query.exec()) {
        m_error = query.lastError().text();
        return 0;
    }
    int streak = 0;
    QDate expected = today;
    while (query.next()) {
        const QDate day = QDate::fromString(query.value(0).toString(), Qt::ISODate);
        if (streak == 0 && day == today.addDays(-1)) expected = day;   // 今日はまだ解いていない
        if (day != expected) break;
        ++streak;
        expected = expected.addDays(-1);
    }
    return streak;
}

bool TsumeProgressRepository::resetProgress(const QStringList& ids)
{
    if (!m_db.isOpen()) {
        if (m_error.isEmpty()) m_error = QStringLiteral("Progress database is not open.");
        return false;
    }
    m_error.clear();
    if (ids.isEmpty()) return true;
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    QSqlQuery query(m_db);
    const QSet<QString> uniqueIds(ids.cbegin(), ids.cend());
    bool succeeded = true;
    for (const QString& statement : {QStringLiteral("DELETE FROM progress WHERE position=?"),
                                     QStringLiteral("DELETE FROM solve_log WHERE position=?")}) {
        succeeded = succeeded && query.prepare(statement);
        if (!succeeded) break;
        for (const auto& id : uniqueIds) {
            query.bindValue(0, id);
            if (!query.exec()) {
                succeeded = false;
                break;
            }
        }
    }
    if (!succeeded) {
        m_error = query.lastError().text();
        m_db.rollback();
        return false;
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    emit progressReset();
    return true;
}

bool TsumeProgressRepository::resetAllProgress()
{
    if (!m_db.isOpen()) {
        if (m_error.isEmpty()) m_error = QStringLiteral("Progress database is not open.");
        return false;
    }
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("DELETE FROM progress")) || !query.exec(QStringLiteral("DELETE FROM solve_log"))) {
        m_error = query.lastError().text();
        return false;
    }
    m_error.clear();
    emit progressReset();
    return true;
}
