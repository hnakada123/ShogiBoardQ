#ifndef CLICOMMANDSPECS_H
#define CLICOMMANDSPECS_H

/// @file clicommandspecs.h
/// @brief shogiboardq-cli のコマンドごとの引数の表と、コマンドラインから JSON への変換

#include "paramspec.h"

#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <array>
#include <cstddef>
#include <optional>

/// shogiboardq-cli の全コマンド識別子（CliCommandSpecs::meta() / all() / main.cpp の単一正本順序）
enum class CliCommandId {
    Version,
    Describe,
    Environment,
    ListEngines,
    ValidateSfen,
    ConvertKifu,
    RenderBoard,
    Analyze,
    AnalyzeKifu,
    Mate,
    GenerateTsume,
    GrowTsume,
    SpliceTsume,
    VerifyTsume,
    VerifyMatch,
    ValidatePieces,
    ValidateCourses,
    MoveEffects,
    InspectPosition,
    ExplainMove,
    CompareMoves,
    CoachingHint,
    Count
};

/// 出力の種類（失敗も同じ種類で書く）
enum class CliOutputMode {
    Json,   ///< 結果を JSON 1つで書く
    Events, ///< 進み具合と結果を JSON Lines のイベントで書く（長い処理。--stdin-control で止められる）
};

/// コマンド 1 つのメタデータ（QCoreApplication 生成前にも安全に参照できる純 POD）
struct CliCommandMeta {
    CliCommandId id;
    const char* name;
    CliOutputMode output;
    bool needsGui;
};

/**
 * @brief CLI の全コマンドの引数の表
 *
 * オプション名は引数名の "_" を "-" にしたもの（max_positions → --max-positions）。
 * オプションの登録・使い方の表示・値の変換と検査（範囲・既定値）をこの表から行う。
 * `describe` は表を JSON Schema として出す（MCP サーバーのスキーマとの一致は mcp/tests で検査する）。
 */
namespace CliCommandSpecs {

inline constexpr std::size_t kCommandCount = static_cast<std::size_t>(CliCommandId::Count);

/// 全コマンドのメタデータ表（CliCommandId 順。all() と 1:1 で対応）
const std::array<CliCommandMeta, kCommandCount>& meta();
/// C 文字列名からメタデータを検索する（QCoreApplication 生成前の needsGui 判定用）
const CliCommandMeta* findMeta(const char* name);
/// QString 名からメタデータを検索する
const CliCommandMeta* findMeta(const QString& name);

const QList<OperationSpec>& all();
/// 名前のコマンド（無ければ nullptr）
const OperationSpec* find(const QString& name);

/// 引数名に対応するオプション名（"--" を除く）
QString optionName(const QString& paramName);

/**
 * @brief コマンドの引数（コマンド名を除く）を表で読み、検査して既定値を補った JSON にする
 *
 * 真偽値はフラグ（指定すれば true）、文字列の配列は空白区切りの1つの値。失敗したら nullopt と error。
 */
std::optional<QJsonObject> parse(const OperationSpec& command, const QStringList& args, QString* error);

/// 使い方（全コマンドのオプションの一覧）
QString usage();

} // namespace CliCommandSpecs

#endif // CLICOMMANDSPECS_H
