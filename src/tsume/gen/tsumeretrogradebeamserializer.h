#ifndef TSUMERETROGRADEBEAMSERIALIZER_H
#define TSUMERETROGRADEBEAMSERIALIZER_H

/// @file tsumeretrogradebeamserializer.h
/// @brief TsumeRetrogradeBeam のチェックポイント JSON 書き出し・復元シリアライザ

#include "tsumeretrogradebeam.h"

#include <QJsonObject>

#include <optional>

/**
 * @brief TsumeRetrogradeBeam の途中保存（v2 JSON 形式）の書き出しと検証付き復元を担当する
 */
class TsumeRetrogradeBeamSerializer
{
public:
    /// ビーム状態を root に書き出す（inFlight は評価待ちの先頭として保存する）
    static void writeJson(const TsumeRetrogradeBeam& beam, QJsonObject& root, qint64 elapsedMs,
                          const std::optional<TsumeRetrogradeBeam::EvalItem>& inFlight);

    /// root からビーム状態を検証付きで復元する（beam.reset() の後に呼ぶ）
    static void readJson(TsumeRetrogradeBeam& beam, const QJsonObject& root);

private:
    static void restoreFrontierFromJson(TsumeRetrogradeBeam& beam, const QJsonObject& root, int maxPlies);
    static void restoreQueuesFromJson(TsumeRetrogradeBeam& beam, const QJsonObject& root, int maxPlies);
};

#endif // TSUMERETROGRADEBEAMSERIALIZER_H
