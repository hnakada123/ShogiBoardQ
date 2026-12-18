#ifndef PATHPOLICY_H
#define PATHPOLICY_H

/// @file pathpolicy.h
/// @brief CLI・自動化 API で共有するパス安全性検査（予約名・ADS・NUL・絶対パス・シンボリックリンク。GUI 非依存）

#include <QString>
#include <QStringView>
#include <optional>

#include "errorkinds.h"

namespace PathPolicy {

/// Windows の予約デバイス名（CON/PRN/AUX/NUL/COM1-9/LPT1-9 等）かどうかを返す
bool isWindowsReservedName(QStringView component);

/// NUL バイト・NTFS 代替データストリーム（':'）・Windows 予約名などの危険なパス構文を含むか
bool hasUnsafeSyntax(QStringView path);

/// パス中に親ディレクトリ参照（".." セグメント）を含むか
bool hasDotDotSegment(QStringView path);

/// パス自身または祖先ディレクトリにシンボリックリンクが含まれていれば最初に見つかったリンクパスを返す
/// （macOS の /tmp・/var のような OS 管理ルートリンクは除外する）
std::optional<QString> findSymlinkAncestor(const QString& path, bool includeSelf = true);

/// 既存の非シンボリックリンクディレクトリであることを検証する（問題がなければ nullopt）
std::optional<Failure> checkExistingDirectory(const QString& path, const QString& label,
                                              bool rejectSymLink = true);

} // namespace PathPolicy

#endif // PATHPOLICY_H
