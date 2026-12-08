#ifndef ENGINERESOURCEADVISOR_H
#define ENGINERESOURCEADVISOR_H

/// @file engineresourceadvisor.h
/// @brief PC スペックに基づく USI エンジンオプションの推奨値算出と上限超過診断

#include <QCoreApplication>
#include <QHash>
#include <QList>
#include <QString>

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

/// 診断で検出された個別の注意・警告
struct ResourceFinding
{
    QString optionName;
    OptionResourceKind kind = OptionResourceKind::None;
    ResourceSeverity severity = ResourceSeverity::Ok;
    QString message;
};

/// 現在の設定全体に対する診断結果
struct ResourceAssessment
{
    ResourceSeverity maxSeverity = ResourceSeverity::Ok;
    QList<ResourceFinding> summaryFindings;          ///< 上部バナー・確認ダイアログ用（重複なし）
    QHash<QString, ResourceFinding> optionFindings;  ///< オプション名 → インライン警告（最高重要度）
    qint64 estimatedHashMb = 0;                      ///< 推定ハッシュメモリ合計 (MB)
    qint64 configuredThreads = 0;                    ///< 設定中のスレッド数（未設定なら 0）
};

/// PC スペックから USI エンジンの推奨設定を算出し、上限超過を診断する静的クラス
class EngineResourceAdvisor
{
    Q_DECLARE_TR_FUNCTIONS(EngineResourceAdvisor)

public:
    /// オプション名と型から対象リソース種別を判定する（spin 型のみ対象）
    static OptionResourceKind classifyOption(const EngineOption& option);

    /// 自動提案・警告の対象となるオプションを 1 つ以上持つか
    static bool hasManagedOptions(const QList<EngineOption>& options);

    /// プリセット ↔ 設定保存用キー文字列の変換
    static QString profileKey(EngineResourceProfile profile);
    static EngineResourceProfile profileFromKey(const QString& key);

    /// 画面に並べる順のプリセット（負荷の軽い順: デフォルト・軽め・標準・性能重視）
    static QList<EngineResourceProfile> profiles();

    /// プリセットの表示名（短い名前。用途のボタンに出す）
    static QString profileDisplayName(EngineResourceProfile profile);

    /// プリセットの説明（用途のボタンの下に出す）
    static QString profileDescription(EngineResourceProfile profile);

    /// PC スペックと用途プリセットから、対象オプションの推奨値を算出する。
    /// Default はエンジンが報告した既定値を返す（PC スペックが分からなくても返す）
    static QList<OptionRecommendation> recommend(const SystemSpec& spec,
                                                 const QList<EngineOption>& options,
                                                 EngineResourceProfile profile);

    /// 現在のオプション設定値を PC スペックと照合して診断する
    static ResourceAssessment evaluate(const SystemSpec& spec,
                                       const QList<EngineOption>& options,
                                       const QHash<QString, qint64>& currentValues,
                                       bool ponderEnabled = false);

    /// メモリ量 (MB) を読みやすい表記にする（例: "4096 MB (4.0 GB)" / "512 MB"）
    static QString formatMemoryMb(qint64 memoryMb);

    /// PC メモリ容量 (MB) を GB 中心で表示する（例: "16.0 GB" / "512 MB"）
    static QString formatSystemMemoryMb(qint64 memoryMb);

    /// 対象オプションの値を短く表記する（ハッシュは "4096 MB"、スレッド数は数のまま）
    static QString formatOptionValue(OptionResourceKind kind, qint64 value);

    /// Danger 超過時の保存前確認ダイアログ本文を整形する
    static QString formatConfirmMessage(const ResourceAssessment& assessment);
};

#endif // ENGINERESOURCEADVISOR_H
