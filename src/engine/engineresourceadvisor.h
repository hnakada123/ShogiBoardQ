#ifndef ENGINERESOURCEADVISOR_H
#define ENGINERESOURCEADVISOR_H

/// @file engineresourceadvisor.h
/// @brief PC スペックに基づく USI エンジンオプションの推奨値算出と上限超過診断（ファサード）

#include <QCoreApplication>
#include <QHash>
#include <QList>
#include <QString>

#include "engineresourcepolicy.h"

/// 診断で検出された個別の注意・警告（ローカライズ文面付き）
struct ResourceFinding
{
    QString optionName;
    OptionResourceKind kind = OptionResourceKind::None;
    ResourceSeverity severity = ResourceSeverity::Ok;
    QString message;
};

/// 現在の設定全体に対する診断結果（ローカライズ文面付き）
struct ResourceAssessment
{
    ResourceSeverity maxSeverity = ResourceSeverity::Ok;
    QList<ResourceFinding> summaryFindings;          ///< 上部バナー・確認ダイアログ用（重複なし）
    QHash<QString, ResourceFinding> optionFindings;  ///< オプション名 → インライン警告（最高重要度）
    qint64 estimatedHashMb = 0;                      ///< 推定ハッシュメモリ合計 (MB)
    qint64 configuredThreads = 0;                    ///< 設定中のスレッド数（未設定なら 0）
};

/// PC スペックから USI エンジンの推奨設定を算出し、上限超過を診断するファサードクラス。
/// 純粋な数値算出・しきい値判定は EngineResourcePolicy、UI 文面整形は EngineResourceText へ委譲する。
class EngineResourceAdvisor
{
    Q_DECLARE_TR_FUNCTIONS(EngineResourceAdvisor)

public:
    static OptionResourceKind classifyOption(const EngineOption& option);
    static bool hasManagedOptions(const QList<EngineOption>& options);

    static QString profileKey(EngineResourceProfile profile);
    static EngineResourceProfile profileFromKey(const QString& key);
    static QList<EngineResourceProfile> profiles();
    static QString profileDisplayName(EngineResourceProfile profile);
    static QString profileDescription(EngineResourceProfile profile);

    static QList<OptionRecommendation> recommend(const SystemSpec& spec,
                                                 const QList<EngineOption>& options,
                                                 EngineResourceProfile profile);

    static ResourceAssessment evaluate(const SystemSpec& spec,
                                       const QList<EngineOption>& options,
                                       const QHash<QString, qint64>& currentValues,
                                       bool ponderEnabled = false);

    static QString formatMemoryMb(qint64 memoryMb);
    static QString formatSystemMemoryMb(qint64 memoryMb);
    static QString formatOptionValue(OptionResourceKind kind, qint64 value);
    static QString formatConfirmMessage(const ResourceAssessment& assessment);
};

#endif // ENGINERESOURCEADVISOR_H
