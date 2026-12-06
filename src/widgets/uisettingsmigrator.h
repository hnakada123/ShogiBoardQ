#ifndef UISETTINGSMIGRATOR_H
#define UISETTINGSMIGRATOR_H

/// @file uisettingsmigrator.h
/// @brief UI モデル列構造に依存する設定（テーブル列幅等）の起動時冪等マイグレータ

namespace UiSettingsMigrator {

/// テーブル列幅などの UI 依存設定を現行の列構成へ移行する（起動時に1回呼ぶ。何度呼んでも安全）。
void migrateAll();

} // namespace UiSettingsMigrator

#endif // UISETTINGSMIGRATOR_H
