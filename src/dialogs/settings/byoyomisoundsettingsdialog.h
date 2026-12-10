#ifndef BYOYOMISOUNDSETTINGSDIALOG_H
#define BYOYOMISOUNDSETTINGSDIALOG_H

/// @file byoyomisoundsettingsdialog.h
/// @brief 秒読み音声設定ダイアログ（音量・カスタム音声フォルダ・イコライザー・試聴）の定義

#include "appdialog.h"
#include <QString>

#include "byoyomisoundcue.h"
#include "soundequalizer.h"

class QLineEdit;
class QSlider;
class QSpinBox;
class SoundEqualizerBox;

/**
 * @brief 秒読み音声の音量・カスタム音声フォルダ・3バンドイコライザーを調整するモーダルダイアログ
 *
 * 変更は即座にシグナルで通知し、試聴ボタンで音を確認できる（値を知らせるだけで、プレイヤーには
 * DialogLauncher が結ぶ）。音量とイコライザーのスライダーを動かすと「カウント」の試聴を頼む
 * （ドラッグ中は頼まず、放したときに頼む。駒音の設定と同じ）。
 * キャンセルで閉じた場合は開いたときの値に戻す。
 */
class ByoyomiSoundSettingsDialog : public AppDialog
{
    Q_OBJECT

public:
    /// volume・equalizer・voiceDir は開いたときの音量・イコライザー・カスタム音声フォルダ
    ByoyomiSoundSettingsDialog(int volume, const SoundEqualizer& equalizer, const QString& voiceDir,
                               QWidget* parent = nullptr);

signals:
    /// 音量が変わった（0〜100 %）
    void volumeChanged(int percent);

    /// カスタム音声フォルダが変わった（空なら内蔵の対局時計音）
    void voiceDirectoryChanged(const QString& directory);

    /// イコライザーが変わった
    void equalizerChanged(const SoundEqualizer& equalizer);

    /// 試聴ボタンが押された
    void previewRequested(ByoyomiSoundCue cue);

public slots:
    void reject() override;

private slots:
    void onVolumeChanged(int value);
    void onEqualizerChanged(const SoundEqualizer& equalizer);
    void onSliderReleased();
    void onBrowseVoiceDir();
    void onClearVoiceDir();
    void onVoiceDirEdited();
    void previewNotice();
    void previewTick();
    void previewUrgent();
    void previewTimeout();
    void restoreDefaults();

private:
    void updateVolumeValue();
    /// スライダーのドラッグ中でなければ「カウント」の試聴を頼む
    void previewUnlessDragging();

    int m_initialVolume;
    SoundEqualizer m_initialEqualizer;
    QString m_initialVoiceDir;

    QSlider* m_volumeSlider = nullptr;
    QSpinBox* m_volumeValue = nullptr;
    QLineEdit* m_voiceDirEdit = nullptr;
    SoundEqualizerBox* m_equalizer = nullptr;
};

#endif // BYOYOMISOUNDSETTINGSDIALOG_H
