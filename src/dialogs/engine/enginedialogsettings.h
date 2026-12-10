#ifndef ENGINEDIALOGSETTINGS_H
#define ENGINEDIALOGSETTINGS_H

/// @file enginedialogsettings.h
/// @brief エンジン設定ダイアログの永続化
///
/// エンジン設定変更・エンジン登録ダイアログに関する設定を提供します。

#include <QSize>
#include <QString>
#include "setting.h"

namespace EngineDialogSettings {

/// エンジン設定ダイアログのフォントサイズ（デフォルト: 12）
inline constexpr SettingKey<int> engineSettingsFontSize{"FontSize/engineSettings", 12};

/// エンジン設定ダイアログのウィンドウサイズ（デフォルト: 800x800）
inline constexpr SettingKey<QSize> engineSettingsDialogSize{"EngineSettings/dialogSize", QSize(800, 800)};

/// エンジン設定ダイアログのおすすめ用途プリセット（"balanced" / "performance" / "light"）
inline constexpr SettingKey<QString> engineResourceProfile{"EngineSettings/resourceProfile", "balanced"};

/// エンジン登録ダイアログのフォントサイズ（デフォルト: 12）
inline constexpr SettingKey<int> engineRegistrationFontSize{"FontSize/engineRegistration", 12};

/// エンジン登録ダイアログのウィンドウサイズ（デフォルト: 880x620）
inline constexpr SettingKey<QSize> engineRegistrationDialogSize{"EngineRegistration/dialogSize", QSize(880, 620)};

} // namespace EngineDialogSettings

#endif // ENGINEDIALOGSETTINGS_H
