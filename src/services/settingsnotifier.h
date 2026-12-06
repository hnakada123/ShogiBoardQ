#ifndef SETTINGSNOTIFIER_H
#define SETTINGSNOTIFIER_H

/// @file settingsnotifier.h
/// @brief 設定変更をアプリ内の購読者へ通知するイベントバス

#include <QObject>
#include <QString>

/**
 * @brief 設定キーの変更と全設定リセットを通知するシングルトン
 *
 * 同じ設定キーを共有する複数ウィジェット（例: CSA 通信ログのドックと待機ダイアログ）が、
 * 静的生ポインタリストを使わず Qt シグナル/スロットで疎結合に同期するために使用する。
 */
class SettingsNotifier : public QObject
{
    Q_OBJECT

public:
    static SettingsNotifier& instance();

    void notifySettingChanged(const QString& key);
    void notifyAllSettingsReset();

signals:
    void settingChanged(const QString& key);
    void allSettingsReset();

private:
    SettingsNotifier() = default;
    ~SettingsNotifier() override = default;
    SettingsNotifier(const SettingsNotifier&) = delete;
    SettingsNotifier& operator=(const SettingsNotifier&) = delete;
};

#endif // SETTINGSNOTIFIER_H
