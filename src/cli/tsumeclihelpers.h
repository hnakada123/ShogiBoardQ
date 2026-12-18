#ifndef TSUMECLIHELPERS_H
#define TSUMECLIHELPERS_H

/// @file tsumeclihelpers.h
/// @brief 詰将棋 CLI コマンド固有のイベント送出・出力追記・stdin 制御行登録ヘルパ

#include "clicontrolprotocol.h"
#include "clieventstream.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <utility>

namespace TsumeCliHelpers {

/// 詰将棋 CLI コマンド（grow-tsume / splice-tsume）向けの stdin 制御行コールバック束
struct ControlHandlers {
    std::function<void(const QString&)> onExclude;
    std::function<void(const QString&)> onSeed;
    std::function<void(const QString&)> onDonor;
    std::function<void(const QString&)> onEpitope;
};

/// 詰将棋固有の stdin 制御コマンド（exclude / seed / donor / epitope）を protocol へ登録する
inline void registerControlHandlers(CliControlProtocol& protocol, ControlHandlers handlers)
{
    if (handlers.onExclude) protocol.registerPrefix(QStringLiteral("exclude"), std::move(handlers.onExclude));
    if (handlers.onSeed) protocol.registerPrefix(QStringLiteral("seed"), std::move(handlers.onSeed));
    if (handlers.onDonor) protocol.registerPrefix(QStringLiteral("donor"), std::move(handlers.onDonor));
    if (handlers.onEpitope) protocol.registerPrefix(QStringLiteral("epitope"), std::move(handlers.onEpitope));
}

/// 学習した免疫エピトープを JSON Lines の epitope イベントとして送出する
inline void emitEpitope(const CliEventStream& stream, const QString& token)
{
    if (token.isEmpty()) return;
    QJsonObject obj;
    obj[QStringLiteral("token")] = token;
    stream.emitEvent(QStringLiteral("epitope"), obj);
}

/// 発見・検証済み詰将棋局面を出力ファイルへ追記する。失敗時は FileError イベントを送出して false を返す
template <typename Appender>
bool appendRecord(CliEventStream& stream, Appender* appender, const QString& sfen, const QStringList& pv,
                  bool verified)
{
    if (!appender || !appender->isOpen()) return true;
    QString ioErr;
    if (!appender->append(sfen, pv, verified, &ioErr)) {
        stream.failEvent(ErrorKind::FileError, QStringLiteral("Failed to write output file: %1").arg(ioErr));
        return false;
    }
    return true;
}

} // namespace TsumeCliHelpers

#endif // TSUMECLIHELPERS_H
