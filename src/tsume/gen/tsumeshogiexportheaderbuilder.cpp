/// @file tsumeshogiexportheaderbuilder.cpp
/// @brief 詰将棋局面生成のファイル保存に付けるコメントヘッダの生成

#include "tsumeshogiexportheaderbuilder.h"

namespace {

QString commentLine(const QString& text)
{
    return QStringLiteral("# ") + text;
}

QString formatMaxPositions(int limit)
{
    return limit > 0
        ? QString::number(limit)
        : TsumeshogiExportHeaderBuilder::tr("無制限");
}

QString formatFinalMoveRule(bool allowAlternatives)
{
    return allowAlternatives
        ? TsumeshogiExportHeaderBuilder::tr("最終手の複数解を許容する")
        : TsumeshogiExportHeaderBuilder::tr("最終手の複数解を許容しない");
}

QString formatSurplusRule(bool requireNoSurplus)
{
    return requireNoSurplus
        ? TsumeshogiExportHeaderBuilder::tr("駒余りを禁止する")
        : TsumeshogiExportHeaderBuilder::tr("駒余りを許容する");
}

QStringList buildHeaderPrefix(const QString& title, const QDateTime& generatedAt,
                              const QString& engineName, int targetMoves,
                              int maxAttack, int maxDefend)
{
    QStringList lines;
    lines << commentLine(title)
          << commentLine(TsumeshogiExportHeaderBuilder::tr("生成日時: %1")
                             .arg(generatedAt.toString(QStringLiteral("yyyy/MM/dd HH:mm:ss"))))
          << commentLine(TsumeshogiExportHeaderBuilder::tr("エンジン: %1").arg(engineName))
          << commentLine(TsumeshogiExportHeaderBuilder::tr("目標手数: %1 手詰").arg(targetMoves))
          << commentLine(TsumeshogiExportHeaderBuilder::tr("攻め駒上限: %1 枚").arg(maxAttack))
          << commentLine(TsumeshogiExportHeaderBuilder::tr("守り駒上限: %1 枚").arg(maxDefend));
    return lines;
}

} // namespace

QStringList TsumeshogiExportHeaderBuilder::build(const QString& appVersion,
                                                 const QDateTime& generatedAt,
                                                 const TsumeshogiGenerator::Settings& settings)
{
    QStringList lines = buildHeaderPrefix(
        tr("ShogiBoardQ %1 詰将棋局面生成").arg(appVersion), generatedAt,
        settings.engineName, settings.targetMoves,
        settings.posGenSettings.maxAttackPieces, settings.posGenSettings.maxDefendPieces);
    lines << commentLine(tr("配置範囲: %1 マス（玉中心）").arg(settings.posGenSettings.attackRange))
          << commentLine(tr("探索時間/局面: %1 秒").arg(QString::number(settings.timeoutMs / 1000.0)))
          << commentLine(tr("生成上限: %1").arg(formatMaxPositions(settings.maxPositionsToFind)))
          << commentLine(tr("余詰検査: %1").arg(formatFinalMoveRule(settings.allowFinalMoveAlternatives)));
    return lines;
}

QStringList TsumeshogiExportHeaderBuilder::build(const QString& appVersion,
                                                 const QDateTime& generatedAt,
                                                 const TsumeRetrogradeSettings& settings)
{
    QStringList lines = buildHeaderPrefix(
        tr("ShogiBoardQ %1 詰将棋局面生成（逆算・編集）").arg(appVersion), generatedAt,
        settings.engineName, settings.targetMoves,
        settings.maxAttackPieces, settings.maxDefendPieces);
    lines << commentLine(tr("ビーム幅: %1 / 分岐数: %2").arg(settings.beamWidth).arg(settings.branchFactor))
          << commentLine(tr("探索時間/手: %1 秒 / 検証予算: %2 秒")
                             .arg(QString::number(settings.stepTimeoutMs / 1000.0))
                             .arg(QString::number(static_cast<double>(settings.verifyBudgetMs) / 1000.0)))
          << commentLine(tr("生成上限: %1").arg(formatMaxPositions(settings.maxPositionsToFind)))
          << commentLine(tr("厳密検査: %1 / %2")
                             .arg(formatFinalMoveRule(settings.allowFinalMoveAlternatives),
                                  formatSurplusRule(settings.requireNoSurplus)));
    return lines;
}

QStringList TsumeshogiExportHeaderBuilder::build(const QString& appVersion,
                                                 const QDateTime& generatedAt,
                                                 const TsumeSpliceRunner::Config& config)
{
    QStringList lines = buildHeaderPrefix(
        tr("ShogiBoardQ %1 詰将棋局面生成（手順接合）").arg(appVersion), generatedAt,
        tr("内蔵詰み探索（df-pn）"), config.targetMoves,
        config.limits.maxAttackPieces, config.limits.maxDefendPieces);
    lines << commentLine(tr("反復段数: %1 段").arg(config.iterations))
          << commentLine(tr("探索時間/問い合わせ: %1 秒").arg(QString::number(config.verifyTimeoutMs / 1000.0)))
          << commentLine(tr("生成上限: %1").arg(formatMaxPositions(config.maxPositions)))
          << commentLine(tr("厳密検査: %1 / %2")
                             .arg(formatFinalMoveRule(config.allowFinalMoveAlternatives),
                                  formatSurplusRule(config.requireNoSurplus)));
    return lines;
}

QStringList TsumeshogiExportHeaderBuilder::build(const QString& appVersion,
                                                 const QDateTime& generatedAt,
                                                 const TsumeGenerationRequest& request)
{
    return std::visit(
        [&](const auto& params) { return build(appVersion, generatedAt, params); },
        request.params);
}
