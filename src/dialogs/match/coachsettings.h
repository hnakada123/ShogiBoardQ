#ifndef COACHSETTINGS_H
#define COACHSETTINGS_H

/// @file coachsettings.h
/// @brief 指導対局の表示設定

#include "boardsquaresize.h"
#include "setting.h"
#include <QSize>

namespace CoachSettings {
inline constexpr BoundedSettingKey<int> port{"Coach/port", 1234, 1, 65535};
inline constexpr SettingKey<QString> model{"Coach/model", "local-model"};
inline constexpr SettingKey<QSize> size{"SizeRelated/coach", QSize(980, 630)};
inline constexpr SettingKey<int> font{"DialogAppearance/coach/fontSize", 0};
inline constexpr BoundedSettingKey<int> square{"Coach/square", 34, BoardSquareSize::kMin, BoardSquareSize::kMax};
}

#endif // COACHSETTINGS_H
