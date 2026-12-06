#ifndef TSUMESQLITEDB_H
#define TSUMESQLITEDB_H

/// @file tsumesqlitedb.h
/// @brief 詰将棋（挑戦履歴・解析キャッシュ）共通のプライベート SQLite 接続管理ヘルパ

#include <QSqlDatabase>
#include <QString>

namespace TsumeSqliteDb {

/// 一意な接続名で SQLite データベースハンドルを作成する（busy_timeout=5000ms）
QSqlDatabase createConnection(const QString& connectionPrefix, const QString& databaseFilePath);

/// ディレクトリ権限を整えてオープンし、DB/WAL/SHM のファイル権限を所有者のみに制限する
bool openPrivate(QSqlDatabase& db, const QString& directory, QString* errorOut = nullptr);

/// WAL / synchronous=NORMAL を適用する
void configureWal(QSqlDatabase& db);

/// PRAGMA user_version が schemaVersion 未満なら更新する
void ensureSchemaVersion(QSqlDatabase& db, int schemaVersion);

/// 接続を閉じて QSqlDatabase から安全に登録解除する
void closeAndRemove(QSqlDatabase& db);

} // namespace TsumeSqliteDb

#endif // TSUMESQLITEDB_H
