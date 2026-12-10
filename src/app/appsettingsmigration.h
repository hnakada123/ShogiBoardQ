#ifndef APPSETTINGSMIGRATION_H
#define APPSETTINGSMIGRATION_H

/// @file appsettingsmigration.h
/// @brief アプリ起動時に全層（コア・ネットワーク・詰将棋・外観・UI列幅）の設定マイグレーションを一括実行するファサード

namespace AppSettingsMigration {

/// 全ドメインの設定を現行スキーマへ移行する（起動時 1 回呼び出し）
void migrateIfNeeded();

} // namespace AppSettingsMigration

#endif // APPSETTINGSMIGRATION_H
