/// @file usicommandcontroller.cpp
/// @brief USI ログパネルからの手動コマンド送信コントローラの実装

#include "usicommandcontroller.h"

#include <QCoreApplication>

#include "engineslots.h"
#include "logcategories.h"
#include "usi.h"
#include "usilogpanel.h"

UsiCommandController::UsiCommandController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_engines(deps.engines)
    , m_usiLog(deps.usiLog)
{
}

UsiCommandController::~UsiCommandController() = default;

void UsiCommandController::sendCommand(int target, const QString& command)
{
    qCDebug(lcUi).noquote() << "sendUsiCommand: target=" << target << "command=" << command;

    Usi* usi1 = m_engines ? m_engines->engineInSlot(1) : nullptr;
    Usi* usi2 = m_engines ? m_engines->engineInSlot(2) : nullptr;

    const auto sendIfReady = [this, &command](Usi* engine, const QString& label) {
        if (engine && engine->isRunning()) {
            engine->sendConsoleCommand(command);
            qCDebug(lcUi).noquote() << "Sent to" << label << ":" << command;
        } else {
            qCDebug(lcUi).noquote() << label << "is not available or not running";
            if (m_usiLog) {
                m_usiLog->appendStatus(
                    QCoreApplication::translate("AnalysisModule", "%1: エンジンが起動していません").arg(label));
            }
        }
    };

    if (target == 0 || target == 2) sendIfReady(usi1, QStringLiteral("E1"));
    if (target == 1 || target == 2) sendIfReady(usi2, QStringLiteral("E2"));
}
