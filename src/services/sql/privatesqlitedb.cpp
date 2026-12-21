/// @file privatesqlitedb.cpp
/// @brief 所有者限定 SQLite データベース接続管理の共通ヘルパ実装

#include "privatesqlitedb.h"

#include "apppaths.h"
#include "privatefileio.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace PrivateSqliteDb {

QSqlDatabase createConnection(const QString& connectionPrefix, const QString& databaseFilePath)
{
    const QString suffix = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionPrefix + suffix);
    db.setDatabaseName(databaseFilePath);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    return db;
}

bool openPrivate(QSqlDatabase& db, const QString& directory, QString* errorOut)
{
    if (!AppPaths::ensurePrivateDirectory(directory)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to prepare private database directory.");
        return false;
    }
    const QString databasePath = db.databaseName();
    const bool isMemoryDb = databasePath.isEmpty() || databasePath == QLatin1String(":memory:")
        || databasePath.startsWith(QLatin1String("file::memory:"));
    if (!isMemoryDb) {
        for (const QString& suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm"),
                                      QStringLiteral("-journal")}) {
            if (!PrivateFileIO::isNonSymlinkRegularOrAbsent(databasePath + suffix)) {
                if (errorOut) *errorOut = QStringLiteral("Refusing non-regular database file or symbolic link.");
                return false;
            }
        }
        if (!PrivateFileIO::precreateOwnerOnlyFileIfAbsent(databasePath)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to secure database file permissions.");
            return false;
        }
    }
    if (!db.open()) {
        if (errorOut) *errorOut = db.lastError().text();
        return false;
    }
    {
        QSqlQuery pragma(db);
        pragma.exec(QStringLiteral("PRAGMA trusted_schema = OFF"));
    }
    if (!isMemoryDb) {
        for (const QString& suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
            AppPaths::restrictToOwner(databasePath + suffix);
        }
    }
    return true;
}

void configureWal(QSqlDatabase& db)
{
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    query.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    const QString databasePath = db.databaseName();
    for (const QString& suffix : {QStringLiteral("-wal"), QStringLiteral("-shm")}) {
        AppPaths::restrictToOwner(databasePath + suffix);
    }
}

void ensureSchemaVersion(QSqlDatabase& db, int schemaVersion)
{
    QSqlQuery query(db);
    int version = 0;
    if (query.exec(QStringLiteral("PRAGMA user_version")) && query.next()) {
        version = query.value(0).toInt();
    }
    query.finish();
    if (version < schemaVersion) {
        query.exec(QStringLiteral("PRAGMA user_version=%1").arg(schemaVersion));
    }
}

void closeAndRemove(QSqlDatabase& db)
{
    const QString name = db.connectionName();
    db.close();
    db = QSqlDatabase();
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

} // namespace PrivateSqliteDb
