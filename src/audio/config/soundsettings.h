#ifndef SOUNDSETTINGS_H
#define SOUNDSETTINGS_H

/// @file soundsettings.h
/// @brief 駒音・秒読み音声に関する設定の永続化

#include <QString>

#include "piecesoundtone.h"
#include "setting.h"
#include "soundequalizer.h"

namespace SoundSettings {

/// 駒音（駒を指したときの効果音）の有効/無効（デフォルト: true）
inline constexpr SettingKey<bool> pieceSoundEnabled{"Sound/pieceSoundEnabled", true};

/// 駒音の音量 0〜100 %（デフォルト: 30。範囲外の値は丸める）。標準の駒音（piece_move.wav）は既定の音量で聴くことを前提に調整されている
inline constexpr BoundedSettingKey<int> pieceSoundVolume{"Sound/pieceSoundVolume", 30, 0, 100};

/// 駒音の音質（音の高さ・3バンドEQ。デフォルト: すべて 0。範囲外の値は丸める）
inline const StructSetting<PieceSoundTone> pieceSoundTone{
    {SettingField<PieceSoundTone>::of("Sound/pieceSoundPitch", &PieceSoundTone::pitchSemitones),
     SettingField<PieceSoundTone>::of("Sound/pieceSoundEqLow", &PieceSoundTone::lowDb),
     SettingField<PieceSoundTone>::of("Sound/pieceSoundEqMid", &PieceSoundTone::midDb),
     SettingField<PieceSoundTone>::of("Sound/pieceSoundEqHigh", &PieceSoundTone::highDb)},
    &PieceSoundTone::clamped};

/// 秒読み音声の有効/無効（デフォルト: true）
inline constexpr SettingKey<bool> byoyomiSoundEnabled{"Sound/byoyomiSoundEnabled", true};

/// 秒読み音声の音量 0〜100 %（デフォルト: 50）
inline constexpr BoundedSettingKey<int> byoyomiSoundVolume{"Sound/byoyomiSoundVolume", 50, 0, 100};

/// 秒読み音声のカスタム WAV フォルダ（空なら内蔵の対局時計音を使用）
inline constexpr SettingKey<QString> byoyomiSoundVoiceDir{"Sound/byoyomiSoundVoiceDir"};

/// 秒読み音声の3バンドEQ（内蔵の対局時計音・カスタム音声の両方に掛ける。デフォルト: すべて 0。範囲外の値は丸める）
inline const StructSetting<SoundEqualizer> byoyomiSoundEqualizer{
    {SettingField<SoundEqualizer>::of("Sound/byoyomiSoundEqLow", &SoundEqualizer::lowDb),
     SettingField<SoundEqualizer>::of("Sound/byoyomiSoundEqMid", &SoundEqualizer::midDb),
     SettingField<SoundEqualizer>::of("Sound/byoyomiSoundEqHigh", &SoundEqualizer::highDb)},
    &SoundEqualizer::clamped};

} // namespace SoundSettings

#endif // SOUNDSETTINGS_H
