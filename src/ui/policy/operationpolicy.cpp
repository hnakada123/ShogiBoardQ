/// @file operationpolicy.cpp
/// @brief 盤を人間が操作できるか・棋譜を移って・変えてよいか・対局が進行中かの判定の実装

#include "operationpolicy.h"

#include "appactivitystate.h"
#include "gamechannels.h"
#include "livegamesession.h"

AppCapabilities OperationPolicy::capabilities() const
{
    if (m_disabled || !m_deps.activity) return {};

    AppCapabilities::Context ctx;
    if (m_deps.contextOverride) {
        ctx = *m_deps.contextOverride;
    } else {
        if (m_deps.channels) {
            ctx.activeChannelHasHuman = m_deps.channels->activeHasHumanPlayer();
            ctx.canResumeGame = m_deps.channels->canResumeGame();
            ctx.activeChannelUsesEngine = m_deps.channels->activeUsesEnginePlayer();
            const GameChannel* channel = m_deps.channels->active();
            ctx.activeChannelHumanToMove = channel && channel->isHumanToMove();
            ctx.hidesThinking = channel && channel->hidesThinking();
        }
        ctx.liveSessionActive = m_deps.liveSession && m_deps.liveSession->isActive();
    }
    return AppCapabilities::compute(m_deps.activity->activity(), ctx);
}

AppCapabilities OperationPolicy::resolveCapabilities(const OperationPolicy* policy,
                                                     const AppActivityState* activity,
                                                     AppCapabilities nullFallback)
{
    if (policy) return policy->capabilities();
    if (activity) return AppCapabilities::compute(activity->activity());
    return nullFallback;
}

OperationPolicy::BoardInput OperationPolicy::boardInput() const
{
    return capabilities().boardInput;
}

bool OperationPolicy::canBrowseRecord() const
{
    return capabilities().canBrowseRecord;
}

bool OperationPolicy::canSaveRecord() const
{
    return capabilities().canSaveRecord;
}

bool OperationPolicy::canEditRecord() const
{
    return capabilities().canEditRecord;
}

bool OperationPolicy::canAnnotateRecord() const
{
    return capabilities().canAnnotateRecord;
}

bool OperationPolicy::canReplaceRecord() const
{
    return capabilities().canReplaceRecord;
}

bool OperationPolicy::allowsMoveAdvice() const
{
    return capabilities().allowsMoveAdvice;
}

bool OperationPolicy::isHumanTurnNow() const
{
    const BoardInput input = boardInput();
    return input == BoardInput::Variation || input == BoardInput::Game;
}

bool OperationPolicy::isGameActivelyInProgress() const
{
    const GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr;
    return channel && channel->isInProgress();
}
