#ifndef BUILTINENGINES_H
#define BUILTINENGINES_H

/// @file builtinengines.h
/// @brief アプリに内蔵（同梱）している通常対局用 USI エンジン（Shidare）の検出と既定オプション

#include <QList>
#include <QString>

#include <optional>

#include "engineentry.h"
#include "engineoption.h"

/**
 * @brief アプリに内蔵している USI エンジン（Shidare）
 *
 * 実行ファイルの実体と同じフォルダ（ExecutableDirectory::path()）にある Shidare 実行ファイルを
 * 登録不要のエンジンとして提供する。識別名 kShidareName はバージョンや表示言語に依らず一定で、
 * 選択の保存や USI オプション設定の保存キーにもそのまま使う。
 */
namespace BuiltinEngines {

/// 内蔵 Shidare の識別名（設定ファイルの選択保存・EngineOptions のキーに使う）
inline constexpr char kShidareName[] = "Shidare";
/// 内蔵 Shidare の作者
inline constexpr char kShidareAuthor[] = "hnakada123";

/// ビルド時に組み込んだ Shidare のバージョン（例: "1.0.3"。未定義なら空）
QString shidareVersion();

/// 指定したアプリの実行ファイルフォルダから内蔵 Shidare の実行ファイルを探す（無ければ空）
QString shidareExecutablePathIn(const QString& executableDirectory);
/// 現在のアプリの実行ファイルフォルダから内蔵 Shidare の実行ファイルを探す（無ければ空）
QString shidareExecutablePath();

/// 内蔵 Shidare の実行ファイルに対応する既定の BookDir（通常は "book"、macOS バンドル内配置では
/// "../Resources/Shidare/book"）
QString shidareDefaultBookDir(const QString& executablePath);

/// 内蔵 Shidare の実行ファイルに対応する既定の EvalFile（同梱 NNUE があれば "eval/shidare.nnue" または
/// "../Resources/Shidare/eval/shidare.nnue"、無ければ "<empty>"）
QString shidareDefaultEvalFile(const QString& executablePath);

/// 指定したアプリの実行ファイルフォルダで使える内蔵 Shidare の項目（無ければ std::nullopt）
std::optional<EngineEntry> shidareIn(const QString& executableDirectory);
/// 現在のアプリで使える内蔵 Shidare の項目（無ければ std::nullopt）
std::optional<EngineEntry> shidare();

/// 現在のアプリで使える内蔵エンジンの一覧
QList<EngineEntry> entries();

/// engineName が内蔵エンジンの識別名かどうか
bool isBuiltinName(const QString& engineName);

/// 画面・棋譜に出すエンジン名（内蔵 Shidare なら "Shidare 1.0.3" のようにバージョンを添える）
QString displayName(const QString& engineName);
QString displayName(const EngineEntry& entry);

/// 内蔵エンジン engineName の既定 USI オプション一覧（対象外なら空）
QList<EngineOption> defaultOptions(const QString& engineName, const QString& executablePath = QString());

/// 内蔵エンジン engineName の既定オプション一覧に、保存済みの現在値を重ねて返す
QList<EngineOption> mergeSavedOptions(const QString& engineName, const QList<EngineOption>& saved,
                                      const QString& executablePath = QString());

} // namespace BuiltinEngines

#endif // BUILTINENGINES_H
