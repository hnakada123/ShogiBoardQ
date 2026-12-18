/// @file automationcommands.cpp
/// @brief 自動化 API のメソッド群の登録と、メソッドが共有する表示中の局面・手順の読み取り

#include "automationcommands.h"

#include "appcapabilities.h"

#include "appactivitystate.h"
#include "automationdispatcher.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "shogiboard.h"

QStringList AutomationCommands::currentLinePositions(const AutomationContext& context)
{
    QStringList positions;
    if (!context.navState) return positions;
    const QList<KifuBranchNode*> path = context.navState->selectedPath();
    for (const KifuBranchNode* node : path) positions.append(node->sfen());
    return positions;
}

RecordLine AutomationCommands::currentRecordLine(const AutomationContext& context)
{
    return context.navState ? context.navState->currentRecordLine() : RecordLine();
}

int AutomationContext::currentPly() const
{
    return navState ? navState->currentPly() : 0;
}

QString AutomationCommands::currentSfen(const AutomationContext& context)
{
    // 局面編集中は編集している盤の局面（表示中の手のノードは編集の前の局面のまま）
    const bool editing = context.operationPolicy
        ? context.operationPolicy->capabilities().isPositionEditing
        : (context.activity && AppCapabilities::compute(context.activity->activity()).isPositionEditing);
    if (context.board && editing) return context.board->toSfen();
    const QString displayed = context.navState ? context.navState->currentSfen() : QString();
    if (!displayed.isEmpty()) return displayed;
    return context.board ? context.board->toSfen() : QString();
}

namespace {

void registerCommands(AutomationDispatcher& dispatcher, const AutomationContext& context, bool restricted)
{
    dispatcher.setRestricted(restricted);
    AutomationCommands::registerAppCommands(dispatcher, context, restricted);
    AutomationCommands::registerPositionCommands(dispatcher, context);
    AutomationCommands::registerKifuCommands(dispatcher, context, restricted);
    AutomationCommands::registerBoardCommands(dispatcher, context);
    AutomationCommands::registerBranchCommands(dispatcher, context);
    AutomationCommands::registerMenuCommands(dispatcher, context);
    AutomationCommands::registerActionCommands(dispatcher, context);
    AutomationCommands::registerDialogCommands(dispatcher, context);
    AutomationCommands::registerWidgetCommands(dispatcher, context);
    AutomationCommands::registerDockCommands(dispatcher, context);
    AutomationCommands::registerScreenshotCommands(dispatcher, context);
    AutomationCommands::registerClipboardCommands(dispatcher, context);
    AutomationCommands::registerUiCommands(dispatcher, context);
}

} // namespace

void AutomationCommands::registerAll(AutomationDispatcher& dispatcher, const AutomationContext& context)
{
    registerCommands(dispatcher, context, false);
}

void AutomationCommands::registerRestricted(AutomationDispatcher& dispatcher, const AutomationContext& context)
{
    registerCommands(dispatcher, context, true);
}
