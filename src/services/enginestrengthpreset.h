#ifndef ENGINESTRENGTHPRESET_H
#define ENGINESTRENGTHPRESET_H

/// @file enginestrengthpreset.h
/// @brief 対局開始画面用のエンジン棋力（段級位）プリセット判定と USI オプション変換

#include <QList>
#include <QPair>
#include <QString>
#include <optional>

#include "engineoption.h"

/**
 * @brief エンジンが報告した USI オプションから段級位プリセットの選択肢とセッション上書き値を生成する
 *
 * Shidare 等の `USI_LimitStrength`（check）＋段級位スケールの `USI_Strength`（spin、負数が級・正数が段）を
 * 持つエンジンを対象とし、EngineProfileStore の保存設定を書き換えずに1対局単位の sessionOptions を組み立てる。
 */
namespace EngineStrengthPreset {

/// コンボボックスの1項目
struct Item {
    QString id;          ///< 保存用識別子（"" = エンジン設定に従う、"max" = 全力、"6d".."1d"、"1k".."15k"）
    QString label;       ///< コンボ表示名
    QString shortLabel;  ///< サマリ・対局者名に添える短い表記（"" のときは空）
};

/// エンジンの段級位プリセット対応範囲
struct Capability {
    bool supported = false;
    int minStrength = 0;  ///< USI_Strength の最小値（例: -15）
    int maxStrength = 0;  ///< USI_Strength の最大値（例: 6）
};

/// 全力（棋力制限なし）を表すプリセット ID
inline constexpr char kMaxPresetId[] = "max";

/// オプション一覧から段級位プリセットに対応しているか判定する
Capability inspect(const QList<EngineOption>& options);

/// 登録名（内蔵 Shidare 含む）から保存済みオプションを読み込んで対応判定する
Capability inspectEngine(const QString& engineName);

/// 対応範囲に応じた選択肢一覧を返す（非対応なら空）
QList<Item> items(const Capability& cap);

/// presetId が段級位指定（"Nd" / "Nk"）で範囲内なら USI_Strength の数値を返す
std::optional<int> parseDanKyuValue(const QString& presetId, const Capability& cap);

/// プリセット ID から起動時の一時上書き USI オプション列を生成する（"" または非対応・範囲外なら空）
QList<QPair<QString, QString>> sessionOptionsFor(const QString& presetId, const QList<EngineOption>& options);
QList<QPair<QString, QString>> sessionOptionsForEngine(const QString& presetId, const QString& engineName);

/// サマリ帯や棋譜対局者名に添える短い表示名を返す（"" または非対応・無効 ID なら空）
QString shortLabelFor(const QString& presetId, const Capability& cap);
QString shortLabelForEngine(const QString& presetId, const QString& engineName);

} // namespace EngineStrengthPreset

#endif // ENGINESTRENGTHPRESET_H
