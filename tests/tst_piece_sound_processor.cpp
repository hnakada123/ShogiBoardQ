/// @file tst_piece_sound_processor.cpp
/// @brief PieceSoundProcessor（駒音の音質加工）の単体テスト
///
/// WAV のデコード/エンコード、音の高さ（リサンプリング）、3バンドEQ（駒音と秒読み音声の帯域）、
/// クリップ防止、パラメータの丸めを検証する。

#include <QtMath>
#include <QtTest>

#include <cmath>
#include <cstring>

#include "piecesoundprocessor.h"
#include "piecesoundtone.h"

class TestPieceSoundProcessor : public QObject
{
    Q_OBJECT

private:
    static constexpr int kSampleRate = 44100;

    /// 減衰ノイズ + 5 kHz 正弦波の合成クリック（決定的）
    static PieceSoundProcessor::Pcm makeClick(int frames = 8820)
    {
        PieceSoundProcessor::Pcm pcm;
        pcm.sampleRate = kSampleRate;
        pcm.samples.resize(frames);
        quint32 state = 12345u;
        for (int i = 0; i < frames; ++i) {
            state = state * 1664525u + 1013904223u;  // LCG
            const double noise = (static_cast<double>(state >> 8) / 16777216.0) * 2.0 - 1.0;
            const double t = static_cast<double>(i) / kSampleRate;
            const double env = std::exp(-t / 0.02);
            const double tone = 0.5 * std::sin(2.0 * M_PI * 5000.0 * t);
            pcm.samples[i] = static_cast<float>(0.6 * env * (0.7 * noise + tone));
        }
        return pcm;
    }

    /// lo〜hi Hz のパワー（Goertzel を 250 Hz 刻みで合計）
    static double bandPower(const QVector<float>& x, double lo, double hi)
    {
        double total = 0.0;
        const int steps = qCeil((hi - lo) / 250.0);
        for (int i = 0; i < steps; ++i) {
            const double f = lo + 250.0 * i;
            const double w = 2.0 * M_PI * f / kSampleRate;
            const double coeff = 2.0 * std::cos(w);
            double s0 = 0.0, s1 = 0.0, s2 = 0.0;
            for (const float v : x) {
                s0 = v + coeff * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            total += s1 * s1 + s2 * s2 - coeff * s1 * s2;
        }
        return total;
    }

    /// 指定の形の WAV を作る（チャンネルごとに values を順に入れる）
    static QByteArray makeWav(int format, int bits, int channels, bool extensible, int frames,
                              const QList<double>& values)
    {
        const auto u16 = [](QByteArray& out, int v) {
            out.append(static_cast<char>(v & 0xff));
            out.append(static_cast<char>((v >> 8) & 0xff));
        };
        const auto u32 = [](QByteArray& out, qint64 v) {
            for (int i = 0; i < 4; ++i) out.append(static_cast<char>((v >> (8 * i)) & 0xff));
        };
        QByteArray data;
        for (int f = 0; f < frames; ++f) {
            for (int c = 0; c < channels; ++c) {
                const double v = values[c % values.size()];
                if (format == 3 && bits == 32) {
                    const float fv = static_cast<float>(v);
                    quint32 raw;
                    std::memcpy(&raw, &fv, 4);
                    u32(data, raw);
                } else if (bits == 8) {
                    data.append(static_cast<char>(128 + std::lround(v * 127.0)));
                } else if (bits == 16 || bits == 12) {
                    u16(data, static_cast<int>(std::lround(v * 32767.0)));
                } else if (bits == 24) {
                    const qint64 iv = std::lround(v * 8388607.0);
                    for (int i = 0; i < 3; ++i) data.append(static_cast<char>((iv >> (8 * i)) & 0xff));
                } else if (bits == 32) {
                    u32(data, std::lround(v * 2147483647.0));
                } else {
                    data.append(QByteArray(bits / 8, '\0'));
                }
            }
        }
        const int blockAlign = channels * bits / 8;
        QByteArray fmt;
        u16(fmt, extensible ? 0xFFFE : format);
        u16(fmt, channels);
        u32(fmt, 22050);
        u32(fmt, 22050 * blockAlign);
        u16(fmt, blockAlign);
        u16(fmt, bits);
        if (extensible) {
            u16(fmt, 22);    // cbSize
            u16(fmt, bits);  // wValidBitsPerSample
            u32(fmt, 3);     // dwChannelMask
            u16(fmt, format);  // SubFormat の GUID の先頭2バイト
            fmt.append(QByteArray::fromHex("000000001000800000aa00389b71"));
        }
        QByteArray wav("RIFF");
        u32(wav, 4 + 8 + fmt.size() + 8 + data.size());
        wav.append("WAVEfmt ");
        u32(wav, fmt.size());
        wav.append(fmt);
        wav.append("data");
        u32(wav, data.size());
        wav.append(data);
        return wav;
    }

    static float peakOf(const QVector<float>& x)
    {
        float peak = 0.0f;
        for (const float v : x) peak = std::max(peak, std::fabs(v));
        return peak;
    }

private slots:
    void wavRoundtrip()
    {
        const auto src = makeClick(1000);
        const QByteArray wav = PieceSoundProcessor::encodeWav(src);
        QCOMPARE(wav.size(), 44 + 1000 * 2);
        QVERIFY(wav.startsWith("RIFF"));

        const auto decoded = PieceSoundProcessor::decodeWav(wav);
        QVERIFY(decoded.isValid());
        QCOMPARE(decoded.sampleRate, kSampleRate);
        QCOMPARE(decoded.samples.size(), src.samples.size());
        for (int i = 0; i < src.samples.size(); ++i) {
            QVERIFY(std::fabs(decoded.samples[i] - src.samples[i]) < 1.0f / 32768.0f + 1e-6f);
        }
    }

    void decodeRejectsGarbage()
    {
        QVERIFY(!PieceSoundProcessor::decodeWav(QByteArray("not a wav")).isValid());
        QVERIFY(!PieceSoundProcessor::decodeWav(QByteArray()).isValid());
    }

    /// カスタムの秒読み音声によくある形（ステレオ・8/24/32bit・浮動小数・WAVE_FORMAT_EXTENSIBLE）も読み、
    /// 多チャンネルは平均してモノラルにする
    void decodeCommonFormats_data()
    {
        QTest::addColumn<int>("format");
        QTest::addColumn<int>("bits");
        QTest::addColumn<int>("channels");
        QTest::addColumn<bool>("extensible");
        QTest::newRow("pcm16-stereo") << 1 << 16 << 2 << false;
        QTest::newRow("pcm8-mono") << 1 << 8 << 1 << false;
        QTest::newRow("pcm24-stereo") << 1 << 24 << 2 << false;
        QTest::newRow("pcm32-mono") << 1 << 32 << 1 << false;
        QTest::newRow("float32-stereo") << 3 << 32 << 2 << false;
        QTest::newRow("extensible-pcm24") << 1 << 24 << 2 << true;
    }

    void decodeCommonFormats()
    {
        QFETCH(int, format);
        QFETCH(int, bits);
        QFETCH(int, channels);
        QFETCH(bool, extensible);
        // 左 +0.5・右 -0.25 の繰り返し（平均 0.125。モノラルは +0.5）
        const QList<double> values{0.5, -0.25};
        const int frames = 100;
        const QByteArray wav = makeWav(format, bits, channels, extensible, frames, values);
        const auto pcm = PieceSoundProcessor::decodeWav(wav);
        QVERIFY(pcm.isValid());
        QCOMPARE(pcm.sampleRate, 22050);
        QCOMPARE(pcm.samples.size(), frames);
        const double expected = channels == 2 ? 0.125 : 0.5;
        const double tolerance = bits == 8 ? 1.0 / 64.0 : 1e-4;
        QVERIFY2(std::fabs(pcm.samples[10] - expected) < tolerance, qPrintable(QString::number(pcm.samples[10])));
    }

    void decodeRejectsUnsupportedFormats()
    {
        // 12bit・64bit 浮動小数・チャンネル数 0 は読まない
        QVERIFY(!PieceSoundProcessor::decodeWav(makeWav(1, 12, 1, false, 10, {0.5})).isValid());
        QVERIFY(!PieceSoundProcessor::decodeWav(makeWav(3, 64, 1, false, 10, {0.5})).isValid());
        QVERIFY(!PieceSoundProcessor::decodeWav(makeWav(1, 16, 0, false, 10, {0.5})).isValid());
    }

    /// 32-bit 上位ビットが立った不正 chunkSize や NaN/Inf サンプルを安全に扱う（監査 2026-12-10 M21）
    void decodeRejectsHugeChunkSizeAndEncodeSanitizesNonFinite()
    {
        QByteArray badChunk("RIFF");
        badChunk.append(QByteArray("\x24\x00\x00\x00WAVEjunk\xf0\xff\xff\xff", 16));
        badChunk.append(QByteArray(32, '\0'));
        QVERIFY(!PieceSoundProcessor::decodeWav(badChunk).isValid());

        PieceSoundProcessor::Pcm nonFinite;
        nonFinite.sampleRate = kSampleRate;
        nonFinite.samples = {
            std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),
            0.5f,
        };
        const QByteArray wav = PieceSoundProcessor::encodeWav(nonFinite);
        QVERIFY(!wav.isEmpty());
        const auto decoded = PieceSoundProcessor::decodeWav(wav);
        QVERIFY(decoded.isValid());
        QCOMPARE(decoded.samples.size(), 4);
        for (const float v : decoded.samples) {
            QVERIFY(std::isfinite(v));
        }
    }

    /// 秒読み音声の帯域: 高音を上げると 2.5 kHz より上が、低音を下げると 400 Hz より下が変わる
    void voiceBandsShapeVoiceRange()
    {
        PieceSoundProcessor::Pcm src;
        src.sampleRate = kSampleRate;
        src.samples.resize(8820);
        for (int i = 0; i < src.samples.size(); ++i) {
            const double t = static_cast<double>(i) / kSampleRate;
            src.samples[i] = static_cast<float>(0.2 * std::sin(2.0 * M_PI * 200.0 * t)
                                                + 0.2 * std::sin(2.0 * M_PI * 1250.0 * t)
                                                + 0.2 * std::sin(2.0 * M_PI * 5000.0 * t));
        }
        SoundEqualizer eq;
        eq.highDb = 12;
        auto out = PieceSoundProcessor::equalize(src, eq, PieceSoundProcessor::kVoiceBands);
        QVERIFY(bandPower(out.samples, 4750, 5250) / bandPower(out.samples, 1000, 1500)
                > 4.0 * bandPower(src.samples, 4750, 5250) / bandPower(src.samples, 1000, 1500));

        eq = SoundEqualizer{};
        eq.lowDb = -12;
        out = PieceSoundProcessor::equalize(src, eq, PieceSoundProcessor::kVoiceBands);
        QVERIFY(bandPower(out.samples, 200, 250) / bandPower(out.samples, 1000, 1500)
                < bandPower(src.samples, 200, 250) / bandPower(src.samples, 1000, 1500) / 4.0);

        QCOMPARE(PieceSoundProcessor::equalize(src, SoundEqualizer{}, PieceSoundProcessor::kVoiceBands).samples,
                 src.samples);
    }

    /// サンプリング周波数の低い WAV では、ナイキスト周波数に近い帯域を掛けずに壊れない波形を返す
    void equalizeSkipsBandsAboveNyquist()
    {
        PieceSoundProcessor::Pcm src;
        src.sampleRate = 4000;  // 高音のハイシェルフ 2.5 kHz はナイキスト周波数 2 kHz を超える
        src.samples.resize(400);
        for (int i = 0; i < src.samples.size(); ++i) {
            src.samples[i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 300.0 * i / 4000.0));
        }
        SoundEqualizer eq;
        eq.highDb = 12;
        const auto out = PieceSoundProcessor::equalize(src, eq, PieceSoundProcessor::kVoiceBands);
        QCOMPARE(out.samples, src.samples);
        eq.lowDb = 6;
        for (const float v : PieceSoundProcessor::equalize(src, eq, PieceSoundProcessor::kVoiceBands).samples) {
            QVERIFY(std::isfinite(v));
            QVERIFY(std::fabs(v) <= PieceSoundProcessor::kPeakLimit + 1e-5f);
        }
    }

    void defaultToneIsIdentity()
    {
        const auto src = makeClick();
        const auto out = PieceSoundProcessor::apply(src, PieceSoundTone{});
        QCOMPARE(out.sampleRate, src.sampleRate);
        QCOMPARE(out.samples, src.samples);
    }

    void pitchRatioFollowsSemitones()
    {
        QVERIFY(std::fabs(PieceSoundProcessor::pitchRatio(0) - 1.0) < 1e-12);
        QVERIFY(std::fabs(PieceSoundProcessor::pitchRatio(12) - 2.0) < 1e-12);
        QVERIFY(std::fabs(PieceSoundProcessor::pitchRatio(-12) - 0.5) < 1e-12);
    }

    void pitchUpShortensAndBrightens()
    {
        const auto src = makeClick();
        PieceSoundTone tone;
        tone.pitchSemitones = 12;
        const auto out = PieceSoundProcessor::apply(src, tone);
        QVERIFY(std::abs(out.samples.size() - src.samples.size() / 2) <= 2);

        // 5 kHz の正弦成分が 10 kHz 付近へ移動する
        const double srcHigh = bandPower(src.samples, 9000, 11000) / bandPower(src.samples, 4000, 6000);
        const double outHigh = bandPower(out.samples, 9000, 11000) / bandPower(out.samples, 4000, 6000);
        QVERIFY(outHigh > srcHigh * 4.0);
    }

    void pitchDownLengthens()
    {
        const auto src = makeClick();
        PieceSoundTone tone;
        tone.pitchSemitones = -12;
        const auto out = PieceSoundProcessor::apply(src, tone);
        QVERIFY(std::abs(out.samples.size() - src.samples.size() * 2) <= 2);
    }

    void highBoostRaisesHighBand()
    {
        const auto src = makeClick();
        PieceSoundTone tone;
        tone.highDb = 12;
        const auto out = PieceSoundProcessor::apply(src, tone);
        const double srcRatio = bandPower(src.samples, 10000, 16000) / bandPower(src.samples, 1000, 3000);
        const double outRatio = bandPower(out.samples, 10000, 16000) / bandPower(out.samples, 1000, 3000);
        QVERIFY(outRatio > srcRatio * 4.0);  // +12 dB ≒ ×16 に対して十分な余裕
    }

    void lowCutLowersLowBand()
    {
        const auto src = makeClick();
        PieceSoundTone tone;
        tone.lowDb = -12;
        const auto out = PieceSoundProcessor::apply(src, tone);
        const double srcRatio = bandPower(src.samples, 500, 1500) / bandPower(src.samples, 6000, 8000);
        const double outRatio = bandPower(out.samples, 500, 1500) / bandPower(out.samples, 6000, 8000);
        QVERIFY(outRatio < srcRatio / 4.0);
    }

    void midBoostRaisesMidBand()
    {
        const auto src = makeClick();
        PieceSoundTone tone;
        tone.midDb = 12;
        const auto out = PieceSoundProcessor::apply(src, tone);
        const double srcRatio = bandPower(src.samples, 4500, 5500) / bandPower(src.samples, 12000, 16000);
        const double outRatio = bandPower(out.samples, 4500, 5500) / bandPower(out.samples, 12000, 16000);
        QVERIFY(outRatio > srcRatio * 4.0);
    }

    void peakIsLimitedAfterBoost()
    {
        const auto src = makeClick();
        PieceSoundTone tone;
        tone.lowDb = 12;
        tone.midDb = 12;
        tone.highDb = 12;
        const auto out = PieceSoundProcessor::apply(src, tone);
        QVERIFY(peakOf(out.samples) <= PieceSoundProcessor::kPeakLimit + 1e-5f);
    }

    void toneClampAndDefault()
    {
        PieceSoundTone tone;
        QVERIFY(tone.isDefault());
        tone.pitchSemitones = 40;
        tone.lowDb = -50;
        tone.midDb = 7;
        tone.highDb = 13;
        const PieceSoundTone c = tone.clamped();
        QCOMPARE(c.pitchSemitones, PieceSoundTone::kMaxSemitones);
        QCOMPARE(c.lowDb, -PieceSoundTone::kMaxGainDb);
        QCOMPARE(c.midDb, 7);
        QCOMPARE(c.highDb, PieceSoundTone::kMaxGainDb);
        QVERIFY(!c.isDefault());
        QVERIFY(c != tone);
        QVERIFY(c == c.clamped());
    }
};

QTEST_APPLESS_MAIN(TestPieceSoundProcessor)
#include "tst_piece_sound_processor.moc"
