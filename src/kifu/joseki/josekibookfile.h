#ifndef JOSEKIBOOKFILE_H
#define JOSEKIBOOKFILE_H

/// @file josekibookfile.h
/// @brief 定跡ファイル（.db / .ybb / .sbk / .bin）の統一入出力 API・拡張子判定・フィルタ定義

#include <QString>
#include <QtGlobal>
#include <memory>

#include "josekibook.h"
#include "josekibooksource.h"
#include "threadtypes.h"

/// 定跡ファイルの読み込み結果（ワーカースレッドで作り、メインスレッドで使う値）
struct JosekiLoadResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    JosekiBook book;
    /// オンザフライ／読み取り専用で開いた場合の参照元（非 null のとき book は空）
    std::shared_ptr<const JosekiBookSource> readOnlySource;

    bool isReadOnly() const { return readOnlySource != nullptr; }
};

/// 定跡ファイルの保存結果
struct JosekiSaveResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    int savedCount = 0;  ///< 書いた局面の登録（sfen 行）の数
};

/// 定跡形式（.db / .ybb / .sbk / .bin）の読み書き（UI に触れないので、ワーカースレッドから呼べる）
namespace JosekiBookFile {
/// .ybb / ソート済み .db を自動的にオンザフライ読み取り専用へ切り替えるファイルサイズ閾値（64 MB）
inline constexpr qint64 kDefaultOnTheFlyThresholdBytes = 64LL * 1024 * 1024;

/// 定跡ファイルを開く（Apery .bin や閾値超の .ybb / ソート済み .db はオンザフライ読取専用で開く）
[[nodiscard]] JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel = {});
/// 編集・マージ用に全件メモリへ読み込む（Apery .bin は非対応のためエラー）
[[nodiscard]] JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel = {});
[[nodiscard]] JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel = {});

/// やねうら王バイナリ定跡ファイルの拡張子（.ybb。大文字小文字を区別しない）か
bool isYbbSuffix(const QString &filePath);
/// ShogiGUI 定跡ファイルの拡張子（.sbk。大文字小文字を区別しない）か
bool isSbkSuffix(const QString &filePath);
/// Apery 定跡ファイルの拡張子（.bin。大文字小文字を区別しない）か
bool isBinSuffix(const QString &filePath);
/// 定跡ファイルの拡張子（.db / .ybb / .sbk / .bin。大文字小文字を区別しない）のファイルか
bool hasBookSuffix(const QString &filePath);
/// 保存ダイアログで選んだパスに拡張子が無ければ、選んだ絞り込みに応じて .db / .ybb / .sbk を付ける
QString pathForSaving(const QString &filePath, const QString &selectedFilter);
/// 定跡ファイルを開くダイアログの絞り込み（定跡ファイル .db/.ybb/.sbk/.bin・個別形式・すべてのファイル）
QString fileFilter();
/// 定跡ファイルをマージするダイアログの絞り込み（.db/.ybb/.sbk・個別形式・すべてのファイル。読み取り専用の .bin は除く）
QString mergeFileFilter();
/// 定跡ファイルを保存するダイアログの絞り込み（.db・.ybb・.sbk・すべてのファイル）
QString saveFileFilter();
/// 現在のファイルパスに対応する保存ダイアログの既定の絞り込み
QString saveFilterFor(const QString &currentPath);

/// 現在のオンザフライ自動切替閾値（バイト）
qint64 onTheFlyThresholdBytes();
/// テスト専用: オンザフライ切替閾値を一時変更する（<= 0 で既定値へ戻す）
void setOnTheFlyThresholdBytesForTesting(qint64 bytes);
} // namespace JosekiBookFile

#endif // JOSEKIBOOKFILE_H
