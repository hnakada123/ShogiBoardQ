#ifndef SOUNDEQUALIZERBOX_H
#define SOUNDEQUALIZERBOX_H

/// @file soundequalizerbox.h
/// @brief 3バンドイコライザーの欄（駒音・秒読み音声の設定ダイアログで共通）

#include <QGroupBox>

#include <array>

#include "soundequalizer.h"

class QSlider;
class QSpinBox;

/**
 * @brief 「イコライザー」の枠に、低音・中音・高音の縦のスライダーと dB の数値の欄を並べた部品
 *
 * 範囲は ±SoundEqualizer::kMaxGainDb で、3 dB ごとに目盛りを付ける。スライダーと数値の欄はどちらを変えても
 * もう片方が合う。部品の名前は namePrefix に "Low"・"Mid"・"High" を付けたもの（数値の欄はさらに "Value"）。
 * 利用者が変えた値は changed で知らせ（setValue では知らせない）、試聴の時機は受け手が決める
 * （ドラッグ中か isSliderDown、ドラッグを終えた sliderReleased）。
 */
class SoundEqualizerBox : public QGroupBox
{
    Q_OBJECT

public:
    explicit SoundEqualizerBox(const QString& namePrefix, QWidget* parent = nullptr);

    /// 今の値
    SoundEqualizer value() const;

    /// 値を入れる（changed は出さない）
    void setValue(const SoundEqualizer& equalizer);

    /// どれかのスライダーをドラッグ中か
    bool isSliderDown() const;

signals:
    /// 利用者が値を変えた
    void changed(const SoundEqualizer& equalizer);

    /// スライダーのドラッグを終えた
    void sliderReleased();

private slots:
    void onSliderChanged();

private:
    struct Band {
        QSlider* slider = nullptr;
        QSpinBox* input = nullptr;
    };

    std::array<Band, 3> m_bands;  ///< 低音・中音・高音
    bool m_updating = false;      ///< setValue の間は changed を出さない
};

#endif // SOUNDEQUALIZERBOX_H
