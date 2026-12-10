/// @file tsumesqlitedb.cpp
/// @brief 詰将棋共通のプライベート SQLite 接続管理ヘルパの実装

#include "tsumesqlitedb.h"

#include "apppaths.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace TsumeSqliteDb {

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
    AppPaths::ensurePrivateDirectory(directory);
    if (!db.open()) {
        if (errorOut) *errorOut = db.lastError().text();
        return false;
    }
    {
        QSqlQuery pragma(db);
        pragma.exec(QStringLiteral("PRAGMA trusted_schema = OFF"));
    }
    const QString databasePath = db.databaseName();
    for (const QString& suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
        AppPaths::restrictToOwner(databasePath + suffix);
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

} // namespace TsumeSqliteDb
