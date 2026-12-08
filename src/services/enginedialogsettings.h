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
inline const Setting<int> engineSettingsFontSize{"FontSize/engineSettings", 12};

/// エンジン設定ダイアログのウィンドウサイズ（デフォルト: 800x800）
inline const Setting<QSize> engineSettingsDialogSize{"EngineSettings/dialogSize", QSize(800, 800)};

/// エンジン設定ダイアログのおすすめ用途プリセット（"balanced" / "performance" / "light"）
inline const Setting<QString> engineResourceProfile{"EngineSettings/resourceProfile",
                                                    QStringLiteral("balanced")};

/// エンジン登録ダイアログのフォントサイズ（デフォルト: 12）
inline const Setting<int> engineRegistrationFontSize{"FontSize/engineRegistration", 12};

/// エンジン登録ダイアログのウィンドウサイズ（デフォルト: 880x620）
inline const Setting<QSize> engineRegistrationDialogSize{"EngineRegistration/dialogSize", QSize(880, 620)};

} // namespace EngineDialogSettings

#endif // ENGINEDIALOGSETTINGS_H
