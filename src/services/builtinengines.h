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

/// ビルド時に組み込んだ Shidare のバージョン（例: "1.0.4"。未定義なら空）
QString shidareVersion();

#ifndef Q_OS_WIN
/// 内蔵エンジンの所有者を判定するときの、起動した利用者とアプリ本体の所有者
struct InstallUsers
{
    uint self = 0;         ///< 起動した利用者
    uint selfGroup = 0;    ///< 起動した利用者のグループ
    uint application = 0;  ///< アプリ本体（動いている実行ファイル）の所有者
};

/// 所有者と書込権限（st_uid・st_gid・st_mode）から、内蔵エンジンのファイル・フォルダとして信頼できるか。
/// 所有者は root・自分・アプリ本体の所有者だけを認める。アプリ本体の所有者を認めるのは、ほかのアカウントが
/// インストールしたアプリでも内蔵エンジンを使えるようにするため（本体を差し替えられる人なので、認めても危険は
/// 増えない）。だれでも書き込めるもの、自分のグループ以外に書込みを許すものは、所有者によらず認めない
bool isTrustedInstall(uint owner, uint group, uint mode, const InstallUsers& users);
#endif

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

/// 画面・棋譜に出すエンジン名（内蔵 Shidare なら "Shidare 1.0.4" のようにバージョンを添える）
QString displayName(const QString& engineName);
QString displayName(const EngineEntry& entry);

/// 内蔵エンジン engineName の既定 USI オプション一覧（対象外なら空）
QList<EngineOption> defaultOptions(const QString& engineName, const QString& executablePath = QString());

/// 内蔵エンジン engineName の既定オプション一覧に、保存済みの現在値を重ねて返す。保存した時点の既定値のままの
/// 項目は重ねず、今の既定値にする（利用者が変えた値だけを引き継ぐ）
QList<EngineOption> mergeSavedOptions(const QString& engineName, const QList<EngineOption>& saved,
                                      const QString& executablePath = QString());

} // namespace BuiltinEngines

#endif // BUILTINENGINES_H
