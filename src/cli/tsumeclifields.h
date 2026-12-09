#ifndef TSUMECLIFIELDS_H
#define TSUMECLIFIELDS_H

/// @file tsumeclifields.h
/// @brief 詰将棋 CLI コマンド（generate-tsume / grow-tsume / splice-tsume）の単一正本 FieldSpec 表

#include "fieldspec.h"
#include "tsumeretrogradesettings.h"
#include "tsumeshogigenerator.h"
#include "tsumesplicerunner.h"

namespace TsumeCliFields {

/// generate-tsume の構造体対応パラメータ表（スキーマ・アンパック・started 出力の単一正本）
const QList<FieldSpec<TsumeshogiGenerator::Settings>>& generateFields();

/// grow-tsume の構造体対応パラメータ表（スキーマ・アンパック・started 出力の単一正本）
const QList<FieldSpec<TsumeRetrogradeSettings>>& growFields();

/// splice-tsume の構造体対応パラメータ表（スキーマ・アンパック・started 出力の単一正本）
const QList<FieldSpec<TsumeSpliceRunner::Config>>& spliceFields();

} // namespace TsumeCliFields

#endif // TSUMECLIFIELDS_H
