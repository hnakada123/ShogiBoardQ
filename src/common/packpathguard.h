#ifndef PACKPATHGUARD_H
#define PACKPATHGUARD_H

/// @file packpathguard.h
/// @brief 外部アセットパック（カスタム駒・定跡コース等）共通の安全パス検証・ID 正規化・原子的配置

#include <QDir>
#include <QString>
#include <QtGlobal>

namespace PackPathGuard {

inline constexpr int kMaxPackIdLength = 64;

/// 末尾スラッシュを 1 つ保証する（空文字列はそのまま返す）
QString withTrailingSlash(const QString& dirPath);
/// バックスラッシュ正規化・cleanPath のうえ末尾スラッシュを除く（NUL 混入時は空）
QString stripTrailingSlashes(const QString& path);

/// 単一階層ファイル名・サブフォルダ名として安全か（パストラバーサル・制御文字禁止）
bool isSafeRelativeName(const QString& name);
/// パック ID として安全か（隠し名・Windows 予約デバイス名・禁止文字・長さを検査）
bool isSafePackId(const QString& packId);

/// シンボリックリンク・UNC でない既存通常ディレクトリか
bool isRegularDirNoSymlink(const QString& path);
/// シンボリックリンク・UNC でない既存通常ファイルか
bool isRegularFileNoSymlink(const QString& path);

/// canonicalBase 配下に収まる既存通常ディレクトリかを検証し、正規化パスを返す
bool isRegularDirWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut);

/// canonicalBase 配下に収まる既存通常ファイルかを検証する。
/// maxBytes >= 0 のときは 0 < size <= maxBytes も検証する。
bool isRegularFileWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut,
                         qint64* sizeOut = nullptr, qint64 maxBytes = -1);

/// ディレクトリを安全に用意する（未作成なら作成し、symlink 拒否・正規化パス検証を行う）
bool prepareDirectory(const QString& dirPath, QString& canonicalOut);

/// canonicalRoot 配下の packId ディレクトリを安全に解決する（見つからない・脱出時は空）
QString resolvePackDirectory(const QString& rootPath, const QString& packId);

/// ステージングディレクトリを targetPackId へ原子的に配置（またはロールバック付き置換）する。
/// 失敗時は canonicalStaging を削除して false を返す。
bool commitStagedDirectory(const QString& canonicalRoot, const QString& stagingDirPath,
                           const QString& targetPackId, bool overwrite);

/// 任意文字列から安全なパック ID を生成する
QString sanitizePackId(const QString& rawName, const QString& fallback = QStringLiteral("custom_pack"));

/// rootDir 内で重複しないパック ID（baseId, baseId-2, ...）を割り当てる（上限超過時は空）
QString allocateUniquePackId(const QDir& rootDir, const QString& baseId);

} // namespace PackPathGuard

#endif // PACKPATHGUARD_H
