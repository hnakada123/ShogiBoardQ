#ifndef ENGINERESOURCEPOLICY_H
#define ENGINERESOURCEPOLICY_H

/// @file engineresourcepolicy.h
/// @brief USI エンジンリソース推奨・診断の純粋ロジック（UI 文字列・翻訳非依存）

#include <QHash>
#include <QList>
#include <QString>
#include <QtGlobal>

#include "engineoption.h"
#include "systemspec.h"

/// おすすめ設定の用途プリセット
enum class EngineResourceProfile {
    Balanced,     ///< 標準（バランス）: 通常対局・日常利用向け
    Performance,  ///< 性能重視: 検討・棋譜解析向け
    Light,        ///< 軽め（省負荷）: エンジン同士の対局・他作業併用向け
    Default       ///< デフォルト: エンジンが報告する既定値に戻す（PC スペックを使わない）
};

/// PC リソースと直接結びつく USI オプションの種別
enum class OptionResourceKind {
    None,      ///< 対象外
    Threads,   ///< 探索スレッド数 (Threads / USI_Threads / NumberOfThreads)
    MainHash,  ///< 主置換表メモリ MB (USI_Hash / Hash / TTSize)
    AuxHash    ///< 補助ハッシュメモリ MB (EvalHash)
};

/// 上限超過・負荷診断の重要度
enum class ResourceSeverity {
    Ok,       ///< 問題なし
    Caution,  ///< 注意（PC の余力が少ない・他作業や2エンジン対局で重くなる可能性）
    Danger    ///< 上限超過・危険（保存前に確認ダイアログを表示）
};

/// 個別オプションへの推奨値
struct OptionRecommendation
{
    QString optionName;
    OptionResourceKind kind = OptionResourceKind::None;
    qint64 currentValue = 0;
    qint64 recommendedValue = 0;
};

namespace EngineResourcePolicy {

/// 推奨値算出と上限超過診断で共有するしきい値定数（単一正本）
namespace Thresholds {
inline constexpr qint64 kMinRecommendedHashMb = 16;
inline constexpr qint64 k32BitSafeHashCapMb = 1024;
inline constexpr qint64 k32BitDangerHashMb = 1536;
inline constexpr qint64 kLightHashCapMb = 4096;
inline constexpr qint64 kBalancedHashCapMb = 8192;
inline constexpr qint64 kPerformanceHashCapMb = 16384;
inline constexpr qint64 kMaxAuxHashRecommendationMb = 256;

inline constexpr qint64 kHashCautionRamPercent = 50;
inline constexpr qint64 kHashDangerRamPercent = 75;
inline constexpr qint64 kHashDangerMinReserveMb = 1024;
inline constexpr qint64 kHashCautionAvailPercent = 85;
inline constexpr qint64 kHashCautionMinMb = 512;
} // namespace Thresholds

/// 診断結果の構造化コード（UI 文面整形は EngineResourceText が担当）
enum class FindingCode {
    None,
    ThreadsExceedLogical,
    ThreadsEqualLogicalWithPonder,
    ThreadsEqualLogical,
    MainHashMismatch,
    HashExceeds32BitLimit,
    HashExceedsTotalRam,
    HashExceedsDangerRamPercent,
    HashExceedsCautionRamPercent,
    HashNearAvailableMemory,
};

/// 構造化された診断項目（文字列を持たない純粋データ）
struct PolicyFinding
{
    QString optionName;
    QString secondaryOptionName;
    OptionResourceKind kind = OptionResourceKind::None;
    ResourceSeverity severity = ResourceSeverity::Ok;
    FindingCode code = FindingCode::None;
    qint64 primaryValue = 0;
    qint64 secondaryValue = 0;
    qint64 limitValue = 0;
};

/// 現在の設定全体に対する構造化診断結果
struct PolicyAssessment
{
    ResourceSeverity maxSeverity = ResourceSeverity::Ok;
    QList<PolicyFinding> summaryFindings;
    QHash<QString, PolicyFinding> optionFindings;
    qint64 estimatedHashMb = 0;
    qint64 configuredThreads = 0;
};

OptionResourceKind classifyOption(const EngineOption& option);
bool hasManagedOptions(const QList<EngineOption>& options);

QString profileKey(EngineResourceProfile profile);
EngineResourceProfile profileFromKey(const QString& key);
QList<EngineResourceProfile> profiles();

QList<OptionRecommendation> recommend(const SystemSpec& spec,
                                      const QList<EngineOption>& options,
                                      EngineResourceProfile profile);

PolicyAssessment evaluate(const SystemSpec& spec,
                          const QList<EngineOption>& options,
                          const QHash<QString, qint64>& currentValues,
                          bool ponderEnabled = false);

} // namespace EngineResourcePolicy

#endif // ENGINERESOURCEPOLICY_H
