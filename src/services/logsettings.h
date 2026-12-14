#ifndef LOGSETTINGS_H
#define LOGSETTINGS_H

/// @file logsettings.h
/// @brief 通信ログパネルの表示設定の宣言（widgets / network で共有）

#include "setting.h"

namespace LogSettings {

/// CSA通信ログのフォントサイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> csaLogFontSize{"FontSize/csaLog", 10, 8, 24};

/// CSA通信ログの長い行を折り返すか
inline constexpr SettingKey<bool> csaLogWrapLines{"CsaLog/wrapLines", false};

} // namespace LogSettings

#endif // LOGSETTINGS_H
