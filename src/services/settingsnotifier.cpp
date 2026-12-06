/// @file settingsnotifier.cpp
/// @brief 設定変更通知シングルトンの実装

#include "settingsnotifier.h"

SettingsNotifier& SettingsNotifier::instance()
{
    static SettingsNotifier inst;
    return inst;
}

void SettingsNotifier::notifySettingChanged(const QString& key)
{
    emit settingChanged(key);
}

void SettingsNotifier::notifyAllSettingsReset()
{
    emit allSettingsReset();
}
