#ifndef PRIVATEFILEIO_H
#define PRIVATEFILEIO_H

/// @file privatefileio.h
/// @brief 所有者限定ディレクトリ・原子的プライベートファイル I/O（自動化 API 用）

#include <QByteArray>
#include <QString>
#include <optional>

namespace PrivateFileIO {

/// ディレクトリが無ければ所有者専用（0700）で作成し、既存時は所有者一致・他者書込禁止を確認する
bool preparePrivateDirectory(const QString& dirPath, QString* error = nullptr);

/// 親ディレクトリを所有者専用で確認したうえで、シンボリックリンク非追従・0600 で原子的に書き込む
bool writeAtomic(const QString& targetPath, const QByteArray& payload, QString* error = nullptr);

/// 通常ファイルかつシンボリックリンクでない場合に最大 maxBytes まで読み込む（失敗時は nullopt）
std::optional<QByteArray> readSmallRegularFile(const QString& targetPath, qsizetype maxBytes);

} // namespace PrivateFileIO

#endif // PRIVATEFILEIO_H
