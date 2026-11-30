/// @file tsumeprogressrepository.cpp
/// @brief 詰将棋の挑戦・正答履歴リポジトリの実装

#include "tsumeprogressrepository.h"

#include "apppaths.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <algorithm>

namespace {
constexpr int kSchemaVersion = 1;
constexpr qsizetype kQueryBatchSize = 500;
} // namespace

QString TsumeProgressRepository::Progress::text() const
{
    if (solves > 0) {
        return QCoreApplication::translate("TsumeProgressStore", "正答済み ／ 挑戦%1回・正答%2回")
            .arg(attempts)
            .arg(solves);
    }
    if (attempts > 0) {
        return QCoreApplication::translate("TsumeProgressStore", "挑戦済み・未正答 ／ 挑戦%1回").arg(attempts);
    }
    return QCoreApplication::translate("TsumeProgressStore", "未挑戦");
}

TsumeProgressRepository::TsumeProgressRepository(const QString& dataDirectory, QObject* parent)
    : QObject(parent)
    , m_dataDirectory(dataDirectory.isEmpty() ? AppPaths::dataDirectory() : dataDirectory)
{
    const QString suffix = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("tsume-progress-") + suffix);
    m_db.setDatabaseName(m_dataDirectory + QStringLiteral("/tsume_progress.sqlite"));
    m_db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
}

TsumeProgressRepository::~TsumeProgressRepository()
{
    const QString name = m_db.connectionName();
    m_db.close();
    m_db = QSqlDatabase();
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

bool TsumeProgressRepository::open()
{
    m_error.clear();
    AppPaths::ensurePrivateDirectory(m_dataDirectory);
    if (!m_db.open()) {
        m_error = m_db.lastError().text();
        return false;
    }
    // 挑戦の履歴は所有者だけが読めるようにする（WAL の -wal・-shm はデータベースと同じ権限で作られる）
    const QString databasePath = m_db.databaseName();
    for (const QString& suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
        AppPaths::restrictToOwner(databasePath + suffix);
    }
    QSqlQuery query(m_db);
    query.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    query.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS progress ("
            "position TEXT PRIMARY KEY, "
            "attempts INTEGER NOT NULL DEFAULT 0, "
            "solves INTEGER NOT NULL DEFAULT 0, "
            "last_attempt TEXT, "
            "last_solved TEXT)"))) {
        m_error = query.lastError().text();
        m_db.close();
        return false;
    }
    int version = 0;
    if (query.exec(QStringLiteral("PRAGMA user_version")) && query.next()) {
        version = query.value(0).toInt();
    }
    query.finish();
    if (version < kSchemaVersion) {
        query.exec(QStringLiteral("PRAGMA user_version=%1").arg(kSchemaVersion));
    }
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

bool TsumeProgressRepository::recordSolved(const QString& id)
{
    return record(id, true);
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
    bool succeeded = query.prepare(QStringLiteral("DELETE FROM progress WHERE position=?"));
    if (succeeded) {
        const QSet<QString> uniqueIds(ids.cbegin(), ids.cend());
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
    if (!query.exec(QStringLiteral("DELETE FROM progress"))) {
        m_error = query.lastError().text();
        return false;
    }
    m_error.clear();
    emit progressReset();
    return true;
}
