#ifndef SETTINGSSTORE_H
#define SETTINGSSTORE_H

/// @file settingsstore.h
/// @brief QSettings アクセスと設定ファイルパス解決のキャッシュ基盤

#include <QLatin1StringView>
#include <QString>
#include <QVariant>

class QSettings;

namespace SettingsStore {

/// 設定ファイル（ShogiBoardQ.ini）のフルパスを返す（環境変数とアプリ名をキーに解決結果をキャッシュ）
QString settingsFilePath();

/// 共有 QSettings インスタンスへの参照を返す
QSettings& open();

/// 型付きアクセス向けの共通読み書き API（更新時は SettingsNotifier へ通知する）
QVariant readVariant(QLatin1StringView key, const QVariant& fallback);
void writeVariant(QLatin1StringView key, const QVariant& value);
bool contains(QLatin1StringView key);
void remove(QLatin1StringView key);

/// 設定が書き換えられた・再読込された・直接 open() されたときに増える世代番号
quint64 generation();

/// 未反映変更をディスクへ同期する
void sync();

/// メモリキャッシュとパスキャッシュを破棄し、次回アクセス時にディスクから読み直す
void reload();

/// 全設定を消去して同期し、通知する
[[nodiscard]] bool resetAll();

} // namespace SettingsStore

#endif // SETTINGSSTORE_H
