#ifndef SETTINGSSTORE_H
#define SETTINGSSTORE_H

/// @file settingsstore.h
/// @brief QSettings アクセスと設定ファイルパス解決のキャッシュ基盤

#include <QLatin1StringView>
#include <QString>
#include <QStringView>
#include <QVariant>
#include <type_traits>
#include <utility>

class QSettings;

namespace SettingsStore {

/// 設定ファイル（ShogiBoardQ.ini）のフルパスを返す（環境変数とアプリ名をキーに解決結果をキャッシュ）
QString settingsFilePath();

/// 共有 QSettings インスタンスへの参照を返す（直接書換を想定しキャッシュ世代を進める）
QSettings& open();

/// 読み取り専用の共有 QSettings ビューを返す（キャッシュ世代を進めない）
const QSettings& readView();

namespace detail {
QSettings& accessForRead();
QSettings& accessForWrite();
void commitWrite(QStringView notifyKey);
} // namespace detail

/// beginReadArray / beginGroup 等を伴う読み取りブロックを実行する（キャッシュ世代を進めない）
template <typename Fn>
decltype(auto) withReadAccess(Fn&& fn)
{
    return std::forward<Fn>(fn)(detail::accessForRead());
}

/// グループ・配列等の書き込みブロックを実行し、完了後にキャッシュ世代を 1 回進め必要なら通知する
template <typename Fn>
decltype(auto) withWriteAccess(Fn&& fn, QStringView notifyKey = {})
{
    if constexpr (std::is_void_v<std::invoke_result_t<Fn, QSettings&>>) {
        std::forward<Fn>(fn)(detail::accessForWrite());
        detail::commitWrite(notifyKey);
    } else {
        auto result = std::forward<Fn>(fn)(detail::accessForWrite());
        detail::commitWrite(notifyKey);
        return result;
    }
}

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

/// 全設定を消去して同期し、通知する（SettingsNotifier::settingChanged に空キーを送る）
[[nodiscard]] bool resetAll();

} // namespace SettingsStore

#endif // SETTINGSSTORE_H
