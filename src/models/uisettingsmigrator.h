#ifndef UISETTINGSMIGRATOR_H
#define UISETTINGSMIGRATOR_H

/// @file uisettingsmigrator.h
/// @brief UI モデル列構造に依存する設定（テーブル列幅等）の起動時冪等マイグレータ

namespace UiSettingsMigrator {

/// 現行の UI 設定スキーマバージョン
inline constexpr int kCurrentSchemaVersion = 1;

/// 現在の UI スキーマバージョンが古い場合のみ移行を実行する（アプリ起動時の高速経路）
void migrateIfNeeded();

/// テーブル列幅などの UI 依存設定を現行の列構成へ移行する（何度呼んでも安全な冪等マイグレータ）
void migrateAll();

} // namespace UiSettingsMigrator

#endif // UISETTINGSMIGRATOR_H
