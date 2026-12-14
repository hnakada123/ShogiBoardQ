#ifndef SOUNDEQUALIZER_H
#define SOUNDEQUALIZER_H

/// @file soundequalizer.h
/// @brief 効果音の3バンドイコライザーの値（駒音・秒読み音声で共通）

#include <algorithm>

/**
 * @brief 3バンドイコライザーのゲイン（低音・中音・高音、dB）
 *
 * 範囲は ±kMaxGainDb で、すべて 0 が既定（加工なし）。帯域の周波数は音ごとに違い、
 * audio の PieceSoundProcessor::EqualizerBands で決める（駒音は kPieceBands、秒読み音声は kVoiceBands）。
 * 設定の保存・復元、設定ダイアログの欄（widgets の SoundEqualizerBox）、PieceSoundProcessor の入力に使う。
 */
struct SoundEqualizer {
    static constexpr int kMaxGainDb = 12;

    int lowDb = 0;
    int midDb = 0;
    int highDb = 0;

    /// 加工なし（既定値）かどうか
    bool isDefault() const { return lowDb == 0 && midDb == 0 && highDb == 0; }

    /// 各値を許容範囲に丸めた複製を返す
    SoundEqualizer clamped() const
    {
        SoundEqualizer eq;
        eq.lowDb = std::clamp(lowDb, -kMaxGainDb, kMaxGainDb);
        eq.midDb = std::clamp(midDb, -kMaxGainDb, kMaxGainDb);
        eq.highDb = std::clamp(highDb, -kMaxGainDb, kMaxGainDb);
        return eq;
    }

    bool operator==(const SoundEqualizer& other) const
    {
        return lowDb == other.lowDb && midDb == other.midDb && highDb == other.highDb;
    }

    bool operator!=(const SoundEqualizer& other) const { return !(*this == other); }
};

#endif // SOUNDEQUALIZER_H
