/// @file engineresourcetext.cpp
/// @brief エンジンリソース推奨・診断の UI 向けローカライズ文面整形の実装

#include "engineresourcetext.h"

#include "engineresourceadvisor.h"

#include <QCoreApplication>
#include <QStringList>

namespace EngineResourceText {

namespace {

/// 既存の翻訳コンテキスト（EngineResourceAdvisor）を維持してローカライズ文面を取得する
QString trAdvisor(const char* text)
{
    return QCoreApplication::translate("EngineResourceAdvisor", text);
}

} // namespace

QString profileDisplayName(EngineResourceProfile profile)
{
    switch (profile) {
    case EngineResourceProfile::Performance:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "性能重視"));
    case EngineResourceProfile::Light:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "軽め"));
    case EngineResourceProfile::Default:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "デフォルト"));
    case EngineResourceProfile::Balanced:
    default:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "標準"));
    }
}

QString profileDescription(EngineResourceProfile profile)
{
    switch (profile) {
    case EngineResourceProfile::Performance:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "検討・棋譜解析向けです。PCの余力を多く使います。"));
    case EngineResourceProfile::Light:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "エンジン同士の対局や、ほかの作業と並行するとき向けです。"));
    case EngineResourceProfile::Default:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "エンジンが報告する既定値に戻します。"));
    case EngineResourceProfile::Balanced:
    default:
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "通常の対局・日常の利用向けです。"));
    }
}

QString formatFinding(const EngineResourcePolicy::PolicyFinding& finding)
{
    using EngineResourcePolicy::FindingCode;
    switch (finding.code) {
    case FindingCode::ThreadsExceedLogical:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "%1 の設定値 (%2) がこのPCの論理CPUスレッド数 (%3) を超えています。"
                   "探索効率の低下やPC全体の動作が不安定になる原因になります。"))
            .arg(finding.optionName)
            .arg(finding.primaryValue)
            .arg(finding.limitValue);
    case FindingCode::ThreadsEqualLogicalWithPonder:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "%1 が論理CPUスレッド数 (%2) をすべて使用し、さらに先読みも有効です。"
                   "操作が重くなったり、エンジン同士の対局時に負荷が過大になる場合があります。"))
            .arg(finding.optionName)
            .arg(finding.limitValue);
    case FindingCode::ThreadsEqualLogical:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "%1 が論理CPUスレッド数 (%2) をすべて使用します。"
                   "他の作業や画面操作が重くなったり、エンジン同士の対局時に負荷が過大になる場合があります。"))
            .arg(finding.optionName)
            .arg(finding.limitValue);
    case FindingCode::MainHashMismatch:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "%1 (%2) と %3 (%4) の値が異なります。意図した置換表サイズになるよう同じ値に揃えることをおすすめします。"))
            .arg(finding.optionName, formatMemoryMb(finding.primaryValue),
                 finding.secondaryOptionName, formatMemoryMb(finding.secondaryValue));
    case FindingCode::HashExceeds32BitLimit:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "ハッシュ設定 (%1) が 32bit 環境で安全に確保できるメモリ上限 (%2) を超えています。"
                   "メモリ確保に失敗してエンジンが起動できない恐れがあります。"))
            .arg(formatMemoryMb(finding.primaryValue), formatMemoryMb(finding.limitValue));
    case FindingCode::HashExceedsTotalRam:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "ハッシュ設定 (%1) がこのPCの搭載メモリ (%2) 以上です。"
                   "メモリ不足によりエンジンが起動できないか、PCが極端に重くなる恐れがあります。"))
            .arg(formatMemoryMb(finding.primaryValue), formatSystemMemoryMb(finding.limitValue));
    case FindingCode::HashExceedsDangerRamPercent:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "ハッシュ設定 (%1) が搭載メモリ (%2) の75%を超えています。"
                   "メモリ不足やスワップ発生により動作が不安定になる恐れがあります。"))
            .arg(formatMemoryMb(finding.primaryValue), formatSystemMemoryMb(finding.limitValue));
    case FindingCode::HashExceedsCautionRamPercent:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "ハッシュ設定 (%1) が搭載メモリ (%2) の半分を超えています。"
                   "他のアプリや2エンジン同時起動時にメモリ不足になる場合があります。"))
            .arg(formatMemoryMb(finding.primaryValue), formatSystemMemoryMb(finding.limitValue));
    case FindingCode::HashNearAvailableMemory:
        return trAdvisor(QT_TRANSLATE_NOOP(
                   "EngineResourceAdvisor",
                   "ハッシュ設定 (%1) が現在の空きメモリ目安 (%2) に近い、または超えています。"
                   "他のアプリを閉じるか値を下げることを検討してください。"))
            .arg(formatMemoryMb(finding.primaryValue), formatSystemMemoryMb(finding.limitValue));
    case FindingCode::None:
        return {};
    }
    return {};
}

QString formatMemoryMb(qint64 memoryMb)
{
    if (memoryMb >= 1024) {
        const double gb = static_cast<double>(memoryMb) / 1024.0;
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "%1 MB (%2 GB)"))
            .arg(memoryMb)
            .arg(gb, 0, 'f', 1);
    }
    return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "%1 MB")).arg(memoryMb);
}

QString formatSystemMemoryMb(qint64 memoryMb)
{
    if (memoryMb >= 1024) {
        const double gb = static_cast<double>(memoryMb) / 1024.0;
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "%1 GB")).arg(gb, 0, 'f', 1);
    }
    return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "%1 MB")).arg(memoryMb);
}

QString formatOptionValue(OptionResourceKind kind, qint64 value)
{
    if (kind == OptionResourceKind::MainHash || kind == OptionResourceKind::AuxHash) {
        return trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "%1 MB")).arg(value);
    }
    return QString::number(value);
}

QString formatConfirmMessage(const ResourceAssessment& assessment)
{
    QStringList lines;
    lines.append(trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "現在の設定は、このPCのスペック上限を超えています。")));
    lines.append(QString());
    for (const ResourceFinding& finding : assessment.summaryFindings) {
        if (finding.severity == ResourceSeverity::Danger) {
            lines.append(trAdvisor(QT_TRANSLATE_NOOP("EngineResourceAdvisor", "・%1")).arg(finding.message));
        }
    }
    lines.append(QString());
    lines.append(trAdvisor(QT_TRANSLATE_NOOP(
        "EngineResourceAdvisor",
        "このまま設定を適用すると、動作が不安定になったりメモリ不足で終了する可能性があります。続行しますか？")));
    return lines.join(QLatin1Char('\n'));
}

} // namespace EngineResourceText
