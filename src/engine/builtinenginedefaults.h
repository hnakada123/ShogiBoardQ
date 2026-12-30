#ifndef BUILTINENGINEDEFAULTS_H
#define BUILTINENGINEDEFAULTS_H

/// @file builtinenginedefaults.h
/// @brief 内蔵エンジンの最初の設定（PC に合わせたスレッド数とハッシュ）

#include <QList>

#include "engineoption.h"
#include "systemspec.h"

/**
 * @brief 内蔵エンジンを、設定を開かなくても PC に合ったスレッド数・ハッシュで使えるようにする
 *
 * エンジンが報告する既定値（1スレッド・16MB）のままでは、検討・棋譜解析が PC の力をほとんど使わない。
 * 値はエンジン設定のおすすめ「軽め」（ほかの作業やエンジン2台の対局の余力を残す）と同じ算出で、
 * ハッシュは対局の開始を待たせない大きさまでにする。棋力を制限した対局の強さは変わらない。
 */
namespace BuiltinEngineDefaults {

/// 最初の設定で使うハッシュの上限（MB）
inline constexpr qint64 kMaxHashMb = 1024;

/// options のうち、spec に合わせて変える項目だけ（currentValue がおすすめの値）
QList<EngineOption> recommended(const QList<EngineOption>& options, const SystemSpec& spec);

/// 内蔵エンジンの設定がまだ保存されていなければ、おすすめの値を保存する（起動時に1回呼ぶ）
void applyOnFirstRun();

} // namespace BuiltinEngineDefaults

#endif // BUILTINENGINEDEFAULTS_H
