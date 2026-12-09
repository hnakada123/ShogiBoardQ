#ifndef SETTINGSMIGRATOR_H
#define SETTINGSMIGRATOR_H

/// @file settingsmigrator.h
/// @brief コア設定（services 層）の旧形式から現行形式への起動時冪等マイグレータ

namespace SettingsMigrator {

/// 現行のコア設定スキーマバージョン
inline constexpr int kCurrentSchemaVersion = 2;

/// 現在のスキーマバージョンが古い場合のみ移行を実行する（アプリ・CLI 起動時の高速経路）
void migrateIfNeeded();

/// 旧バージョンの設定キー・値を現行形式へ移行する（何度呼んでも安全な冪等マイグレータ）
void migrateAll();

} // namespace SettingsMigrator

#endif // SETTINGSMIGRATOR_H
