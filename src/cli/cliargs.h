#ifndef CLIARGS_H
#define CLIARGS_H

/// @file cliargs.h
/// @brief shogiboardq-cli のコマンド共通の引数解釈（局面・エンジン）

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

#include "registeredengines.h"
#include "tsumegenerationinput.h"
#include "usiposition.h"

namespace CliArgs {

/// 引数の "sfen"・"moves"（CliCommandSpecs::parse で読んだ値）から、エンジンに探索させる局面を解決する
/// （開始局面は正規化した SFEN、手は合法手だけ）。失敗時は nullopt と error
std::optional<UsiPosition> resolvePosition(const QJsonObject& params, QString* error);
/// 引数の "engine" の登録エンジンを解決する。失敗時は nullopt と error
std::optional<EngineEntry> resolveEngine(const QJsonObject& params, QString* error);
/// 詰将棋コマンド用のエンジン解決。"engine" が省略・空・"builtin"（大文字小文字無視）なら内蔵 Shidare を返す
std::optional<EngineEntry> resolveTsumeEngine(const QJsonObject& params, QString* error);
/// 詰将棋生成の入力ファイル（種は引数 seedParam、ほかは "donor_file"・"exclude_file"）を読む。
/// 使えないファイルがあれば failEvent を出力して終了コードを返す
std::optional<int> readTsumeInput(const QJsonObject& params, const QString& seedParam,
                                  TsumeGenerationInput::SeedRule seedRule, TsumeGenerationInput::Lines& lines);

} // namespace CliArgs

#endif // CLIARGS_H
