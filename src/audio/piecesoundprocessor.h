#ifndef PIECESOUNDPROCESSOR_H
#define PIECESOUNDPROCESSOR_H

/// @file piecesoundprocessor.h
/// @brief 駒音 WAV の音質加工（音の高さ・3バンドイコライザー）

#include <QByteArray>
#include <QVector>

#include "piecesoundtone.h"

/**
 * @brief 効果音（駒音・秒読み音声）の PCM 波形に音質加工を施す純粋な処理クラス
 *
 * - WAV のデコード（PCM 8/16/24/32bit・浮動小数 32bit、多チャンネルはモノラルに混ぜる）/
 *   16bit PCM モノラル WAV へのエンコード
 * - 音の高さ: 再生速度を変えるリサンプリング（高くすると短く、低くすると長くなる）
 * - 3バンドEQ: 低音（ローシェルフ）・中音（ピーキング）・高音（ハイシェルフ）。RBJ Audio EQ Cookbook の
 *   双二次フィルタ。帯域の周波数は音ごとに EqualizerBands で決める（駒音 kPieceBands・秒読み音声 kVoiceBands）
 * - クリップ防止: ピークが上限を超えた場合のみ全体を減衰
 *
 * 駒音（PieceSoundPlayer）と秒読み音声（ByoyomiSoundPlayer）が使う。
 * Qt GUI / Multimedia に依存しないため単体テストできる。
 */
class PieceSoundProcessor
{
public:
    /// イコライザーの帯域（低音のローシェルフ・中音のピーキング・高音のハイシェルフの周波数 Hz）
    struct EqualizerBands {
        double lowShelfHz;
        double midPeakHz;
        double midPeakQ;
        double highShelfHz;
    };

    /// 駒音の帯域（駒のカチッという音向け: 2.5 kHz 以下・5 kHz 付近・9 kHz 以上）
    static constexpr EqualizerBands kPieceBands{2500.0, 5000.0, 1.0, 9000.0};
    /// 秒読み音声の帯域（声と対局時計の電子音向け: 400 Hz 以下・1.2 kHz 付近・2.5 kHz 以上）。
    /// 内蔵の対局時計音（440〜1109 Hz と、その倍音）にも3つとも効くようにする
    static constexpr EqualizerBands kVoiceBands{400.0, 1200.0, 1.0, 2500.0};

    static constexpr float kPeakLimit = 0.89f;

    /// デコード済みの波形
    struct Pcm {
        QVector<float> samples;  ///< -1.0〜1.0 のモノラル信号
        int sampleRate = 0;      ///< サンプリング周波数 Hz

        bool isValid() const { return sampleRate > 0 && !samples.isEmpty(); }
    };

    /// WAV をデコードする（PCM 8/16/24/32bit・浮動小数 32bit。多チャンネルは平均してモノラルにする。
    /// 対応外の形式・壊れたファイルは無効な Pcm を返す）
    static Pcm decodeWav(const QByteArray& wav);

    /// 16bit PCM モノラル WAV にエンコードする
    static QByteArray encodeWav(const Pcm& pcm);

    /// 駒音の音質パラメータを適用した波形を返す（既定値なら入力をそのまま返す）
    static Pcm apply(const Pcm& input, const PieceSoundTone& tone);

    /// イコライザーだけを bands の帯域で適用した波形を返す（既定値なら入力をそのまま返す）。
    /// ナイキスト周波数に近い帯域（サンプリング周波数の低い WAV の高音など）は掛けない
    static Pcm equalize(const Pcm& input, const SoundEqualizer& eq, const EqualizerBands& bands);

    /// 半音数を再生速度倍率に変換する（+12 → 2.0、-12 → 0.5）
    static double pitchRatio(int semitones);

private:
    /// 双二次フィルタ係数（a0 で正規化済み）
    struct Biquad {
        double b0, b1, b2, a1, a2;
    };

    static Biquad lowShelf(double sampleRate, double hz, double gainDb);
    static Biquad highShelf(double sampleRate, double hz, double gainDb);
    static Biquad peaking(double sampleRate, double hz, double q, double gainDb);
    static Biquad lowPass(double sampleRate, double hz);
    static void run(QVector<float>& samples, const Biquad& f);
    static void equalizeInPlace(QVector<float>& samples, double sampleRate, const SoundEqualizer& eq,
                                const EqualizerBands& bands);
    static void limitPeak(QVector<float>& samples);
    static QVector<float> resample(const QVector<float>& in, double ratio);
};

#endif // PIECESOUNDPROCESSOR_H
