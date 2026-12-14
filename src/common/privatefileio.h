#ifndef PRIVATEFILEIO_H
#define PRIVATEFILEIO_H

/// @file privatefileio.h
/// @brief 所有者限定ディレクトリ・原子的プライベートファイル I/O の共通基盤

#include <QByteArray>
#include <QString>

#include <optional>

namespace PrivateFileIO {

/// ディレクトリが無ければ所有者専用（0700）で作成し、既存時は所有者一致・他者書込禁止を確認する
bool preparePrivateDirectory(const QString& dirPath, QString* error = nullptr);

/// ディレクトリが無ければ所有者専用（0700）で作成し、既存時もシンボリックリンクを拒否して 0700 へ強制する
bool ensureOwnerOnlyDirectory(const QString& dirPath);

/// 既存の通常ファイル（シンボリックリンク非追従・所有者一致）を 0600 へ制限する
bool restrictFileToOwner(const QString& filePath);

/// 親ディレクトリを所有者専用で確認したうえで、シンボリックリンク非追従・0600 で原子的に書き込む
bool writeAtomic(const QString& targetPath, const QByteArray& payload, QString* error = nullptr);

/// 親ディレクトリを 0700 へ強制したうえで、Qt 内部バッファを経由せず 0600 で原子的に書き込む
bool writeOwnerOnlyAtomic(const QString& targetPath, const QByteArray& bytes);

/// 既存ディレクトリ内に、通常ファイル以外の上書きを拒否しつつ 0600 で原子的に書き込む
/// （親ディレクトリの権限変更は行わない。スクリーンショット等の所有者限定ファイル出力向け）
bool writeOwnerOnlyAtomicFile(const QString& targetPath, const QByteArray& bytes, QString* error = nullptr);

/// 排他的に確保した連番ファイルパス（自動保存など既存ファイルの上書きを避ける用途向け）
struct ReservedRegularFile {
    QString path;
    bool placeholderCreated = false; ///< 予約用に空ファイルを作成したか（書き込み失敗時の掃除要否）
};

/// initialPath から重複しない連番パス（base.ext, base_2.ext, ...）を排他確保して返す
std::optional<ReservedRegularFile> reserveUniqueRegularFile(const QString& initialPath, int maxSerial = 10000);

/// 通常ファイルかつシンボリックリンクでない場合に最大 maxBytes まで読み込む（失敗時は nullopt）
std::optional<QByteArray> readSmallRegularFile(const QString& targetPath, qsizetype maxBytes);

/// ファイルの中身を 0 で上書きしてから削除する（シンボリックリンクは追従せず削除のみ）
void scrubAndRemove(const QString& path);

} // namespace PrivateFileIO

#endif // PRIVATEFILEIO_H
