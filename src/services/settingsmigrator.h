#ifndef SETTINGSMIGRATOR_H
#define SETTINGSMIGRATOR_H

/// @file settingsmigrator.h
/// @brief コア設定（services 層）の旧形式から現行形式への起動時冪等マイグレータ

namespace SettingsMigrator {

/// 旧バージョンの設定キー・値を現行形式へ移行する（起動時に1回呼ぶ。何度呼んでも安全）。
void migrateAll();

} // namespace SettingsMigrator

#endif // SETTINGSMIGRATOR_H
