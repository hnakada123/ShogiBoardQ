/// @file automationactionpolicy.cpp
/// @brief 自動化 API から実行してよい QAction の許可判定の実装

#include "automationactionpolicy.h"

#include "automationmeta.h"

#include <QAction>

bool AutomationActionPolicy::allowsP2pPlay()
{
#ifdef SBQ_P2P_DOCS_AUTOMATION
    return qEnvironmentVariable(kP2pDocsLabVariable) == QLatin1String("1");
#else
    return false;
#endif
}

bool AutomationActionPolicy::isAllowed(const QAction* action)
{
    if (!action) return false;
    switch (AutomationMeta::actionAccess(action)) {
    case AutomationMeta::ActionAccess::Allowed:
        return true;
    case AutomationMeta::ActionAccess::P2pDocsLabOnly:
        return allowsP2pPlay();
    case AutomationMeta::ActionAccess::Denied:
        return false;
    }
    return false;
}
