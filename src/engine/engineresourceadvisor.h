#ifndef ENGINERESOURCEADVISOR_H
#define ENGINERESOURCEADVISOR_H

/// @file engineresourceadvisor.h
/// @brief PC スペックに基づく USI エンジンオプションの推奨値算出と上限超過診断（ファサード）

#include <QHash>
#include <QList>
#include <QString>

#include "engineresourcepolicy.h"
#include "engineresourcetext.h"

/// PC スペックから USI エンジンの推奨設定を算出し、上限超過を診断するファサードクラス。
/// 純粋な数値算出・しきい値判定は EngineResourcePolicy、UI 文面整形は EngineResourceText へ委譲する。
class EngineResourceAdvisor
{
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
