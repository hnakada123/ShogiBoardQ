#ifndef TSUMECERTIFICATIONSERIALIZER_H
#define TSUMECERTIFICATIONSERIALIZER_H

/// @file tsumecertificationserializer.h
/// @brief TsumeCertificationPipeline の JSON チェックポイント直列化・復元

#include "tsumecertificationpipeline.h"

#include <QJsonObject>

#include <memory>

namespace TsumeCertificationSerializer {

QJsonObject toJson(const TsumeCertificationPipeline& pipeline);

std::unique_ptr<TsumeCertificationPipeline> fromJson(
    const QJsonObject& json,
    const TsumeCertificationPipeline::Policy& policy,
    TsumeMateCache* sharedCache = nullptr);

} // namespace TsumeCertificationSerializer

#endif // TSUMECERTIFICATIONSERIALIZER_H
