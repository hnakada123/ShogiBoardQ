/// @file tst_byoyomi_sound.cpp
/// @brief 秒読み音声（判定ロジック・波形合成・カスタムWAV解決・イコライザー・設定ダイアログ）のテスト

#include <QtTest>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>

#include "apppaths.h"
#include "appsettings.h"
#include "soundsettings.h"
#include "byoyomisoundplayer.h"
#include "byoyomisoundsettingsdialog.h"
#include "piecesoundprocessor.h"
#include "settingscommon.h"

class TestByoyomiSound : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_config;

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        QCoreApplication::setApplicationName(QStringLiteral("byoyomisound-test"));
        QCoreApplication::setOrganizationName(QStringLiteral("ShogiBoardQ-tests"));
    }

    void init()
    {
        SettingsCommon::openSettings().clear();
    }

    void evaluateByoyomiCountdown()
    {
        using Cue = ByoyomiSoundPlayer::Cue;
        ByoyomiSoundPlayer::TickState state;

        // 10秒将棋：着手直後の満額10秒では鳴らない
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 10000, true, true).cue, Cue::None);
        // 9秒へ減ったら Tick
        auto d = ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 9000, true, true);
        QCOMPARE(d.cue, Cue::Tick);
        QCOMPARE(d.seconds, 9);
        // 同じ切り上げ秒（8500ms → 9秒）では重複再生しない
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 8500, true, true).cue, Cue::None);
        // 6秒は Tick、5秒〜1秒は Urgent
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 6000, true, true).cue, Cue::Tick);
        d = ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 5000, true, true);
        QCOMPARE(d.cue, Cue::Urgent);
        QCOMPARE(d.seconds, 5);
        d = ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 1000, true, true);
        QCOMPARE(d.cue, Cue::Urgent);
        QCOMPARE(d.seconds, 1);
        // 0秒は timeUpdated では鳴らさない（playerTimeOut で鳴らす）
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 0, true, true).cue, Cue::None);

        // 手番交代直後の満額30秒では鳴らない → 20秒・10秒で Notice
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::White, 30000, true, true).cue, Cue::None);
        d = ByoyomiSoundPlayer::evaluateTick(state, Turn::White, 20000, true, true);
        QCOMPARE(d.cue, Cue::Notice);
        QCOMPARE(d.seconds, 20);
        d = ByoyomiSoundPlayer::evaluateTick(state, Turn::White, 10000, true, true);
        QCOMPARE(d.cue, Cue::Notice);
        QCOMPARE(d.seconds, 10);
    }

    void evaluateMainTimeToByoyomiTransition()
    {
        using Cue = ByoyomiSoundPlayer::Cue;
        ByoyomiSoundPlayer::TickState state;

        // 秒読みありの持ち時間消費中：30・20・10秒のみ予告音、9〜1秒は鳴らさない
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 31000, false, true).cue, Cue::None);
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 30000, false, true).cue, Cue::Notice);
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 10000, false, true).cue, Cue::Notice);
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 5000, false, true).cue, Cue::None);
        // 秒読みに入った瞬間は Notice
        const auto d = ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 30000, true, true);
        QCOMPARE(d.cue, Cue::Notice);
        QCOMPARE(d.seconds, 30);
    }

    void evaluateSuddenDeathCountdown()
    {
        using Cue = ByoyomiSoundPlayer::Cue;
        ByoyomiSoundPlayer::TickState state;

        // 切れ負け（hasByoyomi = false）：30/20/10秒 Notice、9..6秒 Tick、5..1秒 Urgent
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 31000, false, false).cue, Cue::None);
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 30000, false, false).cue, Cue::Notice);
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 8000, false, false).cue, Cue::Tick);
        QCOMPARE(ByoyomiSoundPlayer::evaluateTick(state, Turn::Black, 3000, false, false).cue, Cue::Urgent);
    }

    void synthesizeBuiltInCues()
    {
        using Cue = ByoyomiSoundPlayer::Cue;
        for (const Cue cue : {Cue::Notice, Cue::Tick, Cue::Urgent, Cue::Timeout}) {
            const PieceSoundProcessor::Pcm pcm = ByoyomiSoundPlayer::synthesizeCue(cue);
            QVERIFY(pcm.isValid());
            QCOMPARE(pcm.sampleRate, 44100);
            const QByteArray wav = PieceSoundProcessor::encodeWav(pcm);
            const PieceSoundProcessor::Pcm decoded = PieceSoundProcessor::decodeWav(wav);
            QVERIFY(decoded.isValid());
            QCOMPARE(decoded.samples.size(), pcm.samples.size());
        }
    }

    void resolveCustomWavFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto touch = [&dir](const QString& name) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("RIFF");
        };
        touch(QStringLiteral("10.wav"));
        touch(QStringLiteral("05.wav"));
        touch(QStringLiteral("timeout.wav"));

        QCOMPARE(ByoyomiSoundPlayer::resolveCustomWav(dir.path(), ByoyomiSoundPlayer::Cue::Notice, 10),
                 dir.filePath(QStringLiteral("10.wav")));
        QCOMPARE(ByoyomiSoundPlayer::resolveCustomWav(dir.path(), ByoyomiSoundPlayer::Cue::Urgent, 5),
                 dir.filePath(QStringLiteral("05.wav")));
        QCOMPARE(ByoyomiSoundPlayer::resolveCustomWav(dir.path(), ByoyomiSoundPlayer::Cue::Timeout, 0),
                 dir.filePath(QStringLiteral("timeout.wav")));
        QVERIFY(ByoyomiSoundPlayer::resolveCustomWav(dir.path(), ByoyomiSoundPlayer::Cue::Tick, 7).isEmpty());

#ifdef Q_OS_UNIX
        // シンボリックリンクは通常ファイルとして受理しない（監査 2026-12-10 M21）
        const QString linkPath = dir.filePath(QStringLiteral("09.wav"));
        QVERIFY(QFile::link(dir.filePath(QStringLiteral("10.wav")), linkPath));
        QVERIFY(ByoyomiSoundPlayer::resolveCustomWav(dir.path(), ByoyomiSoundPlayer::Cue::Tick, 9).isEmpty());
#endif
    }

    void settingsDialogEmitsAndRestoresOnCancel()
    {
        ByoyomiSoundSettingsDialog dialog(60, SoundEqualizer{}, QStringLiteral("/tmp/custom-voice"));
        QSignalSpy volumes(&dialog, &ByoyomiSoundSettingsDialog::volumeChanged);
        QSignalSpy dirs(&dialog, &ByoyomiSoundSettingsDialog::voiceDirectoryChanged);

        auto* slider = dialog.findChild<QSlider*>(QStringLiteral("byoyomiSoundVolume"));
        auto* edit = dialog.findChild<QLineEdit*>(QStringLiteral("byoyomiVoiceDir"));
        QVERIFY(slider && edit);

        slider->setValue(80);
        QCOMPARE(volumes.count(), 1);
        QCOMPARE(volumes.last().at(0).toInt(), 80);

        dialog.reject();
        QCOMPARE(volumes.last().at(0).toInt(), 60);
        QCOMPARE(dirs.last().at(0).toString(), QStringLiteral("/tmp/custom-voice"));
    }

    /// イコライザーを変えるとすぐに知らせて「カウント」の試聴を頼み、キャンセルでは開いたときの値を知らせる
    void settingsDialogEqualizer()
    {
        SoundEqualizer opening;
        opening.midDb = 3;
        ByoyomiSoundSettingsDialog dialog(60, opening, QString());
        QSignalSpy equalizers(&dialog, &ByoyomiSoundSettingsDialog::equalizerChanged);
        QSignalSpy previews(&dialog, &ByoyomiSoundSettingsDialog::previewRequested);

        auto* low = dialog.findChild<QSlider*>(QStringLiteral("byoyomiSoundLow"));
        auto* mid = dialog.findChild<QSlider*>(QStringLiteral("byoyomiSoundMid"));
        auto* highInput = dialog.findChild<QSpinBox*>(QStringLiteral("byoyomiSoundHighValue"));
        auto* volumeInput = dialog.findChild<QSpinBox*>(QStringLiteral("byoyomiSoundVolumeValue"));
        QVERIFY(low && mid && highInput && volumeInput);
        QCOMPARE(mid->value(), 3);
        QCOMPARE(volumeInput->value(), 60);
        QCOMPARE(equalizers.count() + previews.count(), 0);

        low->setValue(-6);
        QCOMPARE(equalizers.count(), 1);
        QCOMPARE(qvariant_cast<SoundEqualizer>(equalizers.last().at(0)).lowDb, -6);
        QCOMPARE(previews.count(), 1);
        QCOMPARE(qvariant_cast<ByoyomiSoundCue>(previews.last().at(0)), ByoyomiSoundCue::Tick);

        highInput->setValue(SoundEqualizer::kMaxGainDb);
        const auto changed = qvariant_cast<SoundEqualizer>(equalizers.last().at(0));
        QCOMPARE(changed.lowDb, -6);
        QCOMPARE(changed.midDb, 3);
        QCOMPARE(changed.highDb, SoundEqualizer::kMaxGainDb);

        // 音量の欄とスライダーは同じ値を示し、音量を変えても試聴を頼む
        volumeInput->setValue(75);
        QCOMPARE(dialog.findChild<QSlider*>(QStringLiteral("byoyomiSoundVolume"))->value(), 75);
        QCOMPARE(previews.count(), 3);

        dialog.reject();
        QVERIFY(qvariant_cast<SoundEqualizer>(equalizers.last().at(0)) == opening);
    }

    void settingsDialogRestoresDefaults()
    {
        SoundEqualizer opening;
        opening.lowDb = 9;
        ByoyomiSoundSettingsDialog dialog(70, opening, QStringLiteral("/tmp/custom-voice"));
        QSignalSpy equalizers(&dialog, &ByoyomiSoundSettingsDialog::equalizerChanged);
        QSignalSpy volumes(&dialog, &ByoyomiSoundSettingsDialog::volumeChanged);
        auto* defaults = [&dialog]() -> QPushButton* {
            for (auto* button : dialog.findChildren<QPushButton*>()) {
                if (button->text() == QStringLiteral("既定に戻す")) return button;
            }
            return nullptr;
        }();
        QVERIFY(defaults);
        defaults->click();
        QVERIFY(qvariant_cast<SoundEqualizer>(equalizers.last().at(0)).isDefault());
        QCOMPARE(volumes.last().at(0).toInt(), SoundSettings::byoyomiSoundVolume.defaultValue());
        QCOMPARE(dialog.findChild<QSlider*>(QStringLiteral("byoyomiSoundLow"))->value(), 0);
    }

    /// 内蔵の音もカスタム音声も同じく、イコライザーを掛けたファイルをキャッシュに作って使い回し、
    /// 値を変えたら前の値のファイルを消す
    void equalizedWavIsCachedPerSetting()
    {
        QTemporaryDir voice;
        QTemporaryDir cache;
        QVERIFY(voice.isValid() && cache.isValid());
        // カスタム音声（内蔵の「カウント」の音を書いたもの）
        const PieceSoundProcessor::Pcm tick = ByoyomiSoundPlayer::synthesizeCue(ByoyomiSoundPlayer::Cue::Tick);
        const QString source = voice.filePath(QStringLiteral("7.wav"));
        {
            QFile f(source);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(PieceSoundProcessor::encodeWav(tick));
        }

        QVERIFY(ByoyomiSoundPlayer::equalizedWavPath(source, SoundEqualizer{}, cache.path()).isEmpty());

        SoundEqualizer eq;
        eq.highDb = 6;
        const QString first = ByoyomiSoundPlayer::equalizedWavPath(source, eq, cache.path());
        QVERIFY(!first.isEmpty());
        QVERIFY(first.startsWith(cache.path()));
        {
            // 閉じてから次の値で加工する（Windows では開いているファイルを消せない）
            QFile out(first);
            QVERIFY(out.open(QIODevice::ReadOnly));
            const auto processed = PieceSoundProcessor::decodeWav(out.readAll());
            QVERIFY(processed.isValid());
            QCOMPARE(processed.samples.size(), tick.samples.size());
            QVERIFY(processed.samples != tick.samples);
        }
        QCOMPARE(ByoyomiSoundPlayer::equalizedWavPath(source, eq, cache.path()), first);

        eq.highDb = -6;
        const QString second = ByoyomiSoundPlayer::equalizedWavPath(source, eq, cache.path());
        QVERIFY(!second.isEmpty());
        QVERIFY(second != first);
        QVERIFY(!QFile::exists(first));

        // WAV でないファイルは加工しない（再生する側は元のファイルをそのまま鳴らす）
        const QString broken = voice.filePath(QStringLiteral("8.wav"));
        {
            QFile f(broken);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("RIFF");
        }
        QVERIFY(ByoyomiSoundPlayer::equalizedWavPath(broken, eq, cache.path()).isEmpty());
    }

    /// 鳴らすとき、カスタム音声も内蔵の音もイコライザーを掛けたファイルを使う（加工したファイルはキャッシュに置く）
    void playerPlaysEqualizedFiles()
    {
        QTemporaryDir cache;
        QTemporaryDir voice;
        QVERIFY(cache.isValid() && voice.isValid());
        qputenv("SHOGIBOARDQ_CACHE_HOME", cache.path().toUtf8());
        {
            QFile f(voice.filePath(QStringLiteral("7.wav")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(PieceSoundProcessor::encodeWav(ByoyomiSoundPlayer::synthesizeCue(ByoyomiSoundPlayer::Cue::Tick)));
        }
        const QDir soundCache(AppPaths::cacheDirectory() + QStringLiteral("/byoyomi-sound"));
        const auto equalizedFiles = [&soundCache]() {
            return soundCache.entryList({QStringLiteral("eq_*.wav")}, QDir::Files);
        };

        ByoyomiSoundPlayer player(nullptr);
        player.setVoiceDirectory(voice.path());
        player.preview(ByoyomiSoundCue::Tick);  // イコライザーが既定値なら加工しない
        QVERIFY(equalizedFiles().isEmpty());

        SoundEqualizer eq;
        eq.lowDb = -3;
        player.setEqualizer(eq);
        player.preview(ByoyomiSoundCue::Tick);     // カスタム音声の 7.wav
        player.preview(ByoyomiSoundCue::Timeout);  // timeout.wav が無いので内蔵の音
        QCOMPARE(equalizedFiles().size(), 2);

        // 効果音は別のスレッドでファイルを読む。Windows では読み終えるまでファイルを消せないので、
        // 読み終えてから値を変える（ほかの OS では名前を変えられるのですぐに抜ける）
        const auto released = [&soundCache](const QString& name) {
            const QString path = soundCache.filePath(name);
            const QString probe = path + QStringLiteral(".probe");
            return QFile::rename(path, probe) && QFile::rename(probe, path);
        };
        const QStringList loaded = equalizedFiles();
        for (const QString& name : loaded) {
            QTRY_VERIFY(released(name));
        }

        eq.lowDb = 3;
        player.setEqualizer(eq);
        player.preview(ByoyomiSoundCue::Tick);
        const QStringList after = equalizedFiles();
        QCOMPARE(after.size(), 1);
        QVERIFY(after.first().endsWith(QStringLiteral("_l3_m0_h0.wav")));
        qunsetenv("SHOGIBOARDQ_CACHE_HOME");
    }

    void playerStoresEqualizer()
    {
        ByoyomiSoundPlayer player(nullptr);
        QVERIFY(player.equalizer().isDefault());
        SoundEqualizer eq;
        eq.lowDb = 3;
        eq.midDb = -6;
        eq.highDb = 40;
        player.setEqualizer(eq);
        QCOMPARE(player.equalizer().highDb, SoundEqualizer::kMaxGainDb);
        const SoundEqualizer stored = SoundSettings::byoyomiSoundEqualizer();
        QCOMPARE(stored.lowDb, 3);
        QCOMPARE(stored.midDb, -6);
        QCOMPARE(stored.highDb, SoundEqualizer::kMaxGainDb);

        ByoyomiSoundPlayer reloaded(nullptr);
        QVERIFY(reloaded.equalizer() == stored);
    }
};

QTEST_MAIN(TestByoyomiSound)
#include "tst_byoyomi_sound.moc"
