#ifndef PRIVATESQLITEDB_H
#define PRIVATESQLITEDB_H

/// @file privatesqlitedb.h
/// @brief 所有者限定 SQLite データベース接続管理の共通ヘルパ（詰将棋・定跡学習等で共有）

#include <QSqlDatabase>
#include <QString>

namespace PrivateSqliteDb {

/// 一意な接続名で SQLite データベースハンドルを作成する（busy_timeout=5000ms）
QSqlDatabase createConnection(const QString& connectionPrefix, const QString& databaseFilePath);

/// ディレクトリ権限を整えてオープンし、DB/WAL/SHM のファイル権限を所有者のみに制限する
bool openPrivate(QSqlDatabase& db, const QString& directory, QString* errorOut = nullptr);

/// WAL / synchronous=NORMAL を適用し、WAL/SHM の権限も所有者のみに制限する
void configureWal(QSqlDatabase& db);

/// PRAGMA user_version が schemaVersion 未満なら更新する
void ensureSchemaVersion(QSqlDatabase& db, int schemaVersion);

/// 接続を閉じて QSqlDatabase から安全に登録解除する
void closeAndRemove(QSqlDatabase& db);

} // namespace PrivateSqliteDb

#endif // PRIVATESQLITEDB_H
