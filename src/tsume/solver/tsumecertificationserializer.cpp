/// @file tsumecertificationserializer.cpp
/// @brief TsumeCertificationPipeline の JSON チェックポイント直列化・復元の実装

#include "tsumecertificationserializer.h"

#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"

#include <QJsonArray>

#include <algorithm>

namespace TsumeCertificationSerializer {

QJsonObject toJson(const TsumeCertificationPipeline& pipeline)
{
    const TsumeCertificationPipeline::Snapshot snap = pipeline.exportSnapshot();
    QJsonObject obj;
    obj[QStringLiteral("stage")] = TsumeCertificationPipeline::stageName(snap.stage);
    obj[QStringLiteral("candidate_sfen")] = snap.candidateSfen;
    obj[QStringLiteral("resolved_target")] = snap.resolvedTarget;
    obj[QStringLiteral("base_sfen")] = snap.baseSfen;
    obj[QStringLiteral("base_pv")] = QJsonArray::fromStringList(snap.basePv);
    obj[QStringLiteral("trim_index")] = snap.trimIndex;
    obj[QStringLiteral("trim_sfen")] = snap.trimSfen;
    obj[QStringLiteral("trim_proven_in_target")] = snap.trimProvenInTarget;
    obj[QStringLiteral("removed_pieces")] = snap.removedPieces;
    obj[QStringLiteral("queries")] = snap.queries;
    obj[QStringLiteral("spent_ms")] = QString::number(snap.spentMs);
    if (snap.includeOwnedCache) {
        obj[QStringLiteral("verified_cache")] = snap.ownedCacheJson;
    }
    return obj;
}

std::unique_ptr<TsumeCertificationPipeline> fromJson(
    const QJsonObject& json,
    const TsumeCertificationPipeline::Policy& policy,
    TsumeMateCache* sharedCache)
{
    const QString candidate =
        TsumePositionOps::canonicalProblemSfen(json.value(QStringLiteral("candidate_sfen")).toString());
    if (candidate.isEmpty()) return nullptr;

    TsumeCertificationPipeline::Snapshot snap;
    snap.candidateSfen = candidate;
    snap.resolvedTarget = json.value(QStringLiteral("resolved_target")).toInt(0);
    snap.queries = std::clamp(json.value(QStringLiteral("queries")).toInt(), 0, 1000000000);
    const QJsonValue spentVal = json.value(QStringLiteral("spent_ms"));
    if (spentVal.isString()) {
        bool ok = false;
        const qint64 parsed = spentVal.toString().toLongLong(&ok);
        snap.spentMs = ok ? std::clamp<qint64>(parsed, 0, 86400000) : 0;
    } else {
        snap.spentMs = static_cast<qint64>(std::clamp(spentVal.toDouble(), 0.0, 86400000.0));
    }

    constexpr qsizetype kMaxRestoredBasePv = 512;
    const QJsonArray basePvArr = json.value(QStringLiteral("base_pv")).toArray();
    const qsizetype basePvCount = std::min<qsizetype>(basePvArr.size(), kMaxRestoredBasePv);
    for (qsizetype i = 0; i < basePvCount; ++i) {
        snap.basePv.append(basePvArr.at(i).toString());
    }
    snap.baseSfen = TsumePositionOps::canonicalProblemSfen(json.value(QStringLiteral("base_sfen")).toString());
    snap.trimIndex = json.value(QStringLiteral("trim_index")).toInt();
    snap.trimSfen = json.value(QStringLiteral("trim_sfen")).toString();
    snap.trimProvenInTarget = json.value(QStringLiteral("trim_proven_in_target")).toBool();
    snap.removedPieces = std::clamp(json.value(QStringLiteral("removed_pieces")).toInt(), 0,
                                    static_cast<int>(TsumePositionOps::kBoardSquares));

    const QString stageStr = json.value(QStringLiteral("stage")).toString();
    if (stageStr == QLatin1String("check_base")) snap.stage = TsumeCertificationPipeline::Stage::CheckBase;
    else if (stageStr == QLatin1String("verify_base")) snap.stage = TsumeCertificationPipeline::Stage::VerifyBase;
    else if (stageStr == QLatin1String("trim_probe")) snap.stage = TsumeCertificationPipeline::Stage::TrimProbe;
    else if (stageStr == QLatin1String("verify_trimmed")) snap.stage = TsumeCertificationPipeline::Stage::VerifyTrimmed;
    else return nullptr;

    const bool hasCache = json.contains(QStringLiteral("verified_cache"));
    const QJsonArray cacheArr = hasCache ? json.value(QStringLiteral("verified_cache")).toArray() : QJsonArray{};
    return TsumeCertificationPipeline::restoreSnapshot(snap, policy, sharedCache, hasCache, cacheArr);
}

} // namespace TsumeCertificationSerializer
