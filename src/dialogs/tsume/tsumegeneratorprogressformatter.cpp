/// @file tsumegeneratorprogressformatter.cpp
/// @brief 詰将棋局面生成ダイアログの 3 モード進捗表示テキスト整形の実装

#include "tsumegeneratorprogressformatter.h"

#include <QCoreApplication>

namespace TsumeGeneratorProgressFormatter {

QString formatElapsedTime(qint64 ms)
{
    const int totalSec = static_cast<int>(ms / 1000);
    const int hours = totalSec / 3600;
    const int minutes = (totalSec % 3600) / 60;
    const int seconds = totalSec % 60;
    return QStringLiteral("%1:%2:%3")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

QString formatRetroPhase(const TsumeRetrogradeProgress& progress)
{
    using Phase = TsumeRetrogradeProgress::Phase;
    switch (progress.phase) {
    case Phase::Loading:
        return QCoreApplication::translate("TsumeshogiGeneratorDialog", "種局面・除外の局面を読み込み中");
    case Phase::Certifying:
        if (progress.trimTotal > 0) {
            return QCoreApplication::translate(
                       "TsumeshogiGeneratorDialog",
                       "厳密証明・不要駒検査中（候補 %1/%2、問い合わせ %3 回）")
                .arg(progress.trimIndex)
                .arg(progress.trimTotal)
                .arg(progress.certifierQueries);
        }
        return QCoreApplication::translate("TsumeshogiGeneratorDialog", "厳密証明中（問い合わせ %1 回）")
            .arg(progress.certifierQueries);
    case Phase::Repairing:
        return QCoreApplication::translate("TsumeshogiGeneratorDialog", "余詰修復中（キュー %1 件）")
            .arg(progress.repairQueueSize);
    case Phase::CheckingFirst:
        return QCoreApplication::translate("TsumeshogiGeneratorDialog", "初手余詰検査中（最大到達 %1 手）")
            .arg(progress.maxPliesReached);
    case Phase::Growing:
        break;
    }
    return QCoreApplication::translate(
               "TsumeshogiGeneratorDialog", "逆算・成長探索中（最大到達 %1 手 / フロンティア %2）")
        .arg(progress.maxPliesReached)
        .arg(progress.frontierNodes);
}

FormattedProgress formatRandom(const TsumeRandomProgress& progress)
{
    FormattedProgress out;
    out.counts = QCoreApplication::translate("TsumeshogiGeneratorDialog", "探索済み: %1 局面 / 採択: %2 局面")
                     .arg(progress.tried)
                     .arg(progress.found);
    out.elapsed = QCoreApplication::translate("TsumeshogiGeneratorDialog", "経過時間: %1")
                      .arg(formatElapsedTime(progress.elapsedMs));
    out.verification = QCoreApplication::translate(
                           "TsumeshogiGeneratorDialog", "検査で除外: %1 局面（うち判定不能: %2 局面）")
                           .arg(progress.rejected)
                           .arg(progress.inconclusive);
    switch (progress.phase) {
    case TsumeRandomProgress::Phase::Searching:
        out.status = QCoreApplication::translate("TsumeshogiGeneratorDialog", "探索中");
        break;
    case TsumeRandomProgress::Phase::Trimming:
        out.status = QCoreApplication::translate("TsumeshogiGeneratorDialog", "トリミング中（候補 %1/%2）")
                         .arg(progress.trimCandidate)
                         .arg(progress.trimTotal);
        break;
    case TsumeRandomProgress::Phase::Verifying:
        out.status = QCoreApplication::translate("TsumeshogiGeneratorDialog", "余詰検査中（問い合わせ %1 回）")
                         .arg(progress.verificationQueries);
        break;
    }
    return out;
}

FormattedProgress formatRetro(const TsumeRetrogradeProgress& progress)
{
    FormattedProgress out;
    out.counts = QCoreApplication::translate(
                     "TsumeshogiGeneratorDialog", "候補生成: %1 局面 / 最大到達: %2 手 / 採択: %3 局面")
                     .arg(progress.generatedCandidates)
                     .arg(progress.maxPliesReached)
                     .arg(progress.found);
    out.elapsed = QCoreApplication::translate("TsumeshogiGeneratorDialog", "経過時間: %1")
                      .arg(formatElapsedTime(progress.elapsedMs));
    out.verification =
        QCoreApplication::translate(
            "TsumeshogiGeneratorDialog",
            "検査で除外: %1 局面（判定不能: %2 / 免疫遮断: %3 / フロンティア: %4 / 修復成功: %5）")
            .arg(progress.certifiedRejected)
            .arg(progress.certifiedInconclusive)
            .arg(progress.immuneSkipped)
            .arg(progress.frontierNodes)
            .arg(progress.repairSucceeded);
    if (progress.immuneEpitopes > 0) {
        out.verificationTooltip =
            QCoreApplication::translate("TsumeshogiGeneratorDialog", "学習済みの余詰エピトープ抗体: %1 件")
                .arg(progress.immuneEpitopes);
    }
    out.status = formatRetroPhase(progress);
    return out;
}

FormattedProgress formatSplice(const TsumeSpliceRunner::Stats& stats)
{
    FormattedProgress out;
    out.counts = QCoreApplication::translate("TsumeshogiGeneratorDialog", "候補生成: %1 局面 / 採択: %2 局面 / 部品数: %3")
                     .arg(stats.generated)
                     .arg(stats.found)
                     .arg(stats.exons);
    out.elapsed = QCoreApplication::translate("TsumeshogiGeneratorDialog", "経過時間: %1")
                      .arg(formatElapsedTime(stats.elapsedMs));
    out.verification = QCoreApplication::translate(
                           "TsumeshogiGeneratorDialog", "検査で除外: %1 局面（免疫遮断: %2 / 類似除外: %3）")
                           .arg(stats.rejected)
                           .arg(stats.skippedImmune)
                           .arg(stats.skippedSimilar);
    out.status = QCoreApplication::translate("TsumeshogiGeneratorDialog", "手順接合・厳密証明中（第 %1 / %2 段）")
                     .arg(qMax(1, stats.currentRound))
                     .arg(qMax(1, stats.totalRounds));
    return out;
}

} // namespace TsumeGeneratorProgressFormatter
