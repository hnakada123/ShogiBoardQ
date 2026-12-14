#ifndef ENGINERESOURCETEXT_H
#define ENGINERESOURCETEXT_H

/// @file engineresourcetext.h
/// @brief エンジンリソース推奨・診断の UI 向けローカライズ文面整形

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

namespace EngineResourceText {

QString profileDisplayName(EngineResourceProfile profile);
QString profileDescription(EngineResourceProfile profile);

QString formatFinding(const EngineResourcePolicy::PolicyFinding& finding);
QString formatMemoryMb(qint64 memoryMb);
QString formatSystemMemoryMb(qint64 memoryMb);
QString formatOptionValue(OptionResourceKind kind, qint64 value);
QString formatConfirmMessage(const ResourceAssessment& assessment);

} // namespace EngineResourceText

#endif // ENGINERESOURCETEXT_H
