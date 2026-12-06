/// @file josekisettings.cpp
/// @brief 定跡の配列設定アクセス実装

#include "josekisettings.h"

namespace JosekiSettings {

ListSetting<int> josekiWindowColumnWidths()
{
    return ListSetting<int>{QStringLiteral("JosekiWindow/columnWidths"), "width"};
}

} // namespace JosekiSettings
