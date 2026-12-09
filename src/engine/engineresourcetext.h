#ifndef ENGINERESOURCETEXT_H
#define ENGINERESOURCETEXT_H

/// @file engineresourcetext.h
/// @brief エンジンリソース推奨・診断の UI 向けローカライズ文面整形

#include <QString>

#include "engineresourcepolicy.h"

struct ResourceAssessment;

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
