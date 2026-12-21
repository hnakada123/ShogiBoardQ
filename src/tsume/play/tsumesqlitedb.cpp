/// @file tsumesqlitedb.cpp
/// @brief 詰将棋共通のプライベート SQLite 接続管理ヘルパの実装（PrivateSqliteDb へ委譲）

#include "tsumesqlitedb.h"

#include "privatesqlitedb.h"

namespace TsumeSqliteDb {

QSqlDatabase createConnection(const QString& connectionPrefix, const QString& databaseFilePath)
{
    return PrivateSqliteDb::createConnection(connectionPrefix, databaseFilePath);
}

bool openPrivate(QSqlDatabase& db, const QString& directory, QString* errorOut)
{
    return PrivateSqliteDb::openPrivate(db, directory, errorOut);
}

void configureWal(QSqlDatabase& db)
{
    PrivateSqliteDb::configureWal(db);
}

void ensureSchemaVersion(QSqlDatabase& db, int schemaVersion)
{
    PrivateSqliteDb::ensureSchemaVersion(db, schemaVersion);
}

void closeAndRemove(QSqlDatabase& db)
{
    PrivateSqliteDb::closeAndRemove(db);
}

} // namespace TsumeSqliteDb
