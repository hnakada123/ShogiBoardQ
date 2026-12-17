/// @file byoyomisoundplayer.cpp
/// @brief 対局時計の秒読み・カウントダウン音声再生サービスの実装

#include "byoyomisoundplayer.h"

#include "apppaths.h"
#include "boundedfile.h"
#include "logcategories.h"
#include "privatefileio.h"
#include "shogiclock.h"
#include "soundsettings.h"

#include <QAudio>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSoundEffect>
#include <QUrl>

#include <cmath>

namespace {
constexpr int kSampleRate = 44100;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr char kCacheSubdir[] = "byoyomi-sound";
/// イコライザーを掛けたファイルの名前の頭（内蔵の音のキャッシュと分ける）
constexpr char kEqualizedPrefix[] = "eq_";
/// イコライザーを掛けるカスタム音声の大きさの上限（44.1 kHz ステレオ 16bit で約1分半）
constexpr qint64 kMaxVoiceWavBytes = 16LL * 1024 * 1024;
/// イコライザー加工キャッシュの最大ファイル数
constexpr qsizetype kMaxEqualizedCacheFiles = 64;

bool isSafeVoiceWavFile(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
    const qint64 sz = info.size();
    return sz >= 0 && sz <= kMaxVoiceWavBytes;
}

/// 滑らかな立ち上がりと指数減衰を持つ単音を加算する
void addTone(QVector<float>& samples, double startSec, double durationSec, double freqHz, double amplitude,
             double decayRate, double harmonicRatio = 0.2)
{
    const int startSample = qMax(0, static_cast<int>(startSec * kSampleRate));
    const int count = static_cast<int>(durationSec * kSampleRate);
    const int endSample = qMin(static_cast<int>(samples.size()), startSample + count);
    const double attackSamples = qMax(1.0, 0.004 * kSampleRate);
    const double releaseSamples = qMax(1.0, 0.010 * kSampleRate);

    for (int i = startSample; i < endSample; ++i) {
        const int local = i - startSample;
        const double t = static_cast<double>(local) / kSampleRate;
        double env = std::exp(-decayRate * t);
        if (local < attackSamples) {
            env *= static_cast<double>(local) / attackSamples;
        }
        const int remain = endSample - 1 - i;
        if (remain < releaseSamples) {
            env *= static_cast<double>(remain) / releaseSamples;
        }
        const double wave = std::sin(kTwoPi * freqHz * t)
            + harmonicRatio * std::sin(kTwoPi * freqHz * 2.0 * t);
        samples[i] = static_cast<float>(qBound(-0.95, static_cast<double>(samples[i]) + amplitude * env * wave, 0.95));
    }
}

QString cueFileName(ByoyomiSoundPlayer::Cue cue)
{
    switch (cue) {
    case ByoyomiSoundPlayer::Cue::Notice:  return QStringLiteral("notice_v1.wav");
    case ByoyomiSoundPlayer::Cue::Tick:    return QStringLiteral("tick_v1.wav");
    case ByoyomiSoundPlayer::Cue::Urgent:  return QStringLiteral("urgent_v1.wav");
    case ByoyomiSoundPlayer::Cue::Timeout: return QStringLiteral("timeout_v1.wav");
    case ByoyomiSoundPlayer::Cue::None:    return QString();
    }
    return QString();
}

int previewSecondsFor(ByoyomiSoundPlayer::Cue cue)
{
    switch (cue) {
    case ByoyomiSoundPlayer::Cue::Notice:  return 10;
    case ByoyomiSoundPlayer::Cue::Tick:    return 7;
    case ByoyomiSoundPlayer::Cue::Urgent:  return 3;
    case ByoyomiSoundPlayer::Cue::Timeout: return 0;
    case ByoyomiSoundPlayer::Cue::None:    return 0;
    }
    return 0;
}
} // namespace

ByoyomiSoundPlayer::ByoyomiSoundPlayer(const ShogiClock* clock, QObject* parent)
    : QObject(parent)
    , m_clock(clock)
    , m_enabled(SoundSettings::byoyomiSoundEnabled())
    , m_volume(SoundSettings::byoyomiSoundVolume())
    , m_voiceDir(SoundSettings::byoyomiSoundVoiceDir())
    , m_equalizer(SoundSettings::byoyomiSoundEqualizer())
{
    if (m_clock) {
        connect(m_clock, &ShogiClock::timeUpdated, this, &ByoyomiSoundPlayer::onTimeUpdated);
        connect(m_clock, &ShogiClock::playerTimeOut, this, &ByoyomiSoundPlayer::onPlayerTimeOut);
    }
}

ByoyomiSoundPlayer::Decision ByoyomiSoundPlayer::evaluateTick(TickState& state, Turn turn, qint64 remainingMs,
                                                              bool inByoyomi, bool hasByoyomi)
{
    const int sec = remainingMs <= 0 ? 0 : static_cast<int>((remainingMs + 999) / 1000);
    const bool sameTurn = state.valid && state.turn == turn;
    const bool enteredByoyomi = sameTurn && !state.inByoyomi && inByoyomi;
    const bool decreased = sameTurn && state.inByoyomi == inByoyomi && sec < state.sec;

    state.valid = true;
    state.turn = turn;
    state.sec = sec;
    state.inByoyomi = inByoyomi;

    if (sec <= 0) return {};

    // 持ち時間から秒読みに入った瞬間は予告音を鳴らす
    if (enteredByoyomi) {
        return {Cue::Notice, sec};
    }

    // 同じ手番で秒数が減ったときだけカウント音を鳴らす（着手直後の満額秒数での誤鳴動を防ぐ）
    if (!decreased) return {};

    // 秒読み付きの持ち時間消費中は、節目の予告音のみ鳴らす
    if (hasByoyomi && !inByoyomi) {
        if (sec == 30 || sec == 20 || sec == 10) return {Cue::Notice, sec};
        return {};
    }

    // 秒読み中、または切れ負け・フィッシャーの終盤カウントダウン
    if (sec == 30 || sec == 20 || sec == 10) return {Cue::Notice, sec};
    if (sec >= 6 && sec <= 9) return {Cue::Tick, sec};
    if (sec >= 1 && sec <= 5) return {Cue::Urgent, sec};
    return {};
}

PieceSoundProcessor::Pcm ByoyomiSoundPlayer::synthesizeCue(Cue cue)
{
    PieceSoundProcessor::Pcm pcm;
    pcm.sampleRate = kSampleRate;

    switch (cue) {
    case Cue::Notice: {
        // 柔らかな2音チャイム（A5 -> C#6）
        pcm.samples.fill(0.0f, static_cast<int>(0.22 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.11, 880.0, 0.42, 16.0, 0.18);
        addTone(pcm.samples, 0.075, 0.14, 1108.73, 0.45, 14.0, 0.15);
        break;
    }
    case Cue::Tick: {
        // 澄んだ短音（E5）
        pcm.samples.fill(0.0f, static_cast<int>(0.10 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.095, 659.25, 0.45, 24.0, 0.22);
        break;
    }
    case Cue::Urgent: {
        // 明瞭な高めのカウント音（A5）
        pcm.samples.fill(0.0f, static_cast<int>(0.11 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.105, 880.0, 0.55, 20.0, 0.28);
        break;
    }
    case Cue::Timeout: {
        // 低めの2連ブザー音（A4 x 2）
        pcm.samples.fill(0.0f, static_cast<int>(0.36 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.14, 440.0, 0.52, 8.0, 0.35);
        addTone(pcm.samples, 0.17, 0.18, 440.0, 0.52, 7.0, 0.35);
        break;
    }
    case Cue::None:
        break;
    }
    return pcm;
}

QString ByoyomiSoundPlayer::resolveCustomWav(const QString& voiceDir, Cue cue, int seconds)
{
    if (voiceDir.isEmpty()) return {};
    const QDir dir(voiceDir);
    if (!dir.exists()) return {};

    QStringList candidates;
    if (cue == Cue::Timeout) {
        candidates << QStringLiteral("timeout.wav") << QStringLiteral("timeup.wav");
    } else if (seconds > 0) {
        candidates << QStringLiteral("%1.wav").arg(seconds)
                   << QStringLiteral("%1.wav").arg(seconds, 2, 10, QLatin1Char('0'));
    }
    for (const QString& name : candidates) {
        const QString path = dir.filePath(name);
        if (isSafeVoiceWavFile(path)) return path;
    }
    return {};
}

void ByoyomiSoundPlayer::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    SoundSettings::byoyomiSoundEnabled.set(enabled);
    if (!enabled) m_state = TickState{};
}

void ByoyomiSoundPlayer::setVolume(int percent)
{
    SoundSettings::byoyomiSoundVolume.set(percent);
    const int clamped = SoundSettings::byoyomiSoundVolume();
    if (m_volume == clamped) return;
    m_volume = clamped;
    applyVolumeToAll();
}

void ByoyomiSoundPlayer::setVoiceDirectory(const QString& directory)
{
    const QString trimmed = directory.trimmed();
    if (m_voiceDir == trimmed) return;
    m_voiceDir = trimmed;
    SoundSettings::byoyomiSoundVoiceDir.set(trimmed);
    m_unequalizable.clear();
    m_resolvedPaths.clear();
}

void ByoyomiSoundPlayer::setEqualizer(const SoundEqualizer& equalizer)
{
    const SoundEqualizer clamped = equalizer.clamped();
    if (m_equalizer == clamped) return;
    m_equalizer = clamped;
    SoundSettings::byoyomiSoundEqualizer.set(clamped);
    m_unequalizable.clear();
    m_resolvedPaths.clear();
    // 前の値で加工したファイルの効果音は使わない（ファイルは次に加工するときに消す）
    dropEqualizedEffects();
}

void ByoyomiSoundPlayer::preview(Cue cue)
{
    if (cue == Cue::None) return;
    playCue(cue, previewSecondsFor(cue));
}

void ByoyomiSoundPlayer::onTimeUpdated()
{
    if (!m_clock) return;
    if (!m_clock->isRunning() || m_clock->isUnlimited() || m_clock->isGameOver()) {
        m_state = TickState{};
        return;
    }
    const Turn turn = m_clock->currentPlayer();
    const Decision decision = evaluateTick(m_state, turn, m_clock->remainingMs(turn),
                                           m_clock->byoyomiApplied(turn), m_clock->hasByoyomi(turn));
    if (!m_enabled || decision.cue == Cue::None) return;
    playCue(decision.cue, decision.seconds);
}

void ByoyomiSoundPlayer::onPlayerTimeOut(Turn /*player*/)
{
    m_state = TickState{};
    if (!m_enabled) return;
    playCue(Cue::Timeout, 0);
}

QSoundEffect* ByoyomiSoundPlayer::effectForUrl(const QUrl& url)
{
    const QString key = url.toString();
    if (auto* existing = m_effects.value(key, nullptr)) return existing;

    // 同じ URL の効果音を使い回す（キャッシュ数が膨らみすぎないよう上限を設ける）
    if (m_effects.size() >= 32) {
        qDeleteAll(m_effects);
        m_effects.clear();
    }
    auto* effect = new QSoundEffect(this);
    const float perceived = static_cast<float>(m_volume) / static_cast<float>(SoundSettings::byoyomiSoundVolume.maximum());
    const float linear = QtAudio::convertVolume(perceived, QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale);
    effect->setVolume(linear);
    effect->setSource(url);
    m_effects.insert(key, effect);
    return effect;
}

void ByoyomiSoundPlayer::applyVolumeToAll()
{
    const float perceived = static_cast<float>(m_volume) / static_cast<float>(SoundSettings::byoyomiSoundVolume.maximum());
    const float linear = QtAudio::convertVolume(perceived, QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale);
    for (QSoundEffect* effect : std::as_const(m_effects)) {
        if (effect) effect->setVolume(linear);
    }
}

QString ByoyomiSoundPlayer::cacheDirectory() const
{
    const QString cacheRoot = AppPaths::cacheDirectory();
    if (cacheRoot.isEmpty()) return {};
    const QString path = cacheRoot + QLatin1Char('/') + QLatin1String(kCacheSubdir);
    if (!AppPaths::ensurePrivateDirectory(path)) return {};
    return path;
}

QString ByoyomiSoundPlayer::builtInWavPath(Cue cue) const
{
    const QString name = cueFileName(cue);
    if (name.isEmpty()) return {};
    const QString cacheDir = cacheDirectory();
    if (cacheDir.isEmpty()) return {};
    const QString path = QDir(cacheDir).absoluteFilePath(name);
    const QFileInfo existing(path);
    if (existing.isSymLink()) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: refusing symbolic link" << path;
        return {};
    }
    if (existing.isFile()) return path;

    const PieceSoundProcessor::Pcm pcm = synthesizeCue(cue);
    if (!pcm.isValid()) return {};
    if (!PrivateFileIO::writeOwnerOnlyAtomic(path, PieceSoundProcessor::encodeWav(pcm))) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: cannot write" << path;
        return {};
    }
    return path;
}

QString ByoyomiSoundPlayer::equalizedWavPath(const QString& sourcePath, const SoundEqualizer& eqIn,
                                             const QString& cacheDir)
{
    const SoundEqualizer eq = eqIn.clamped();
    if (sourcePath.isEmpty() || cacheDir.isEmpty() || eq.isDefault()) return {};

    // 名前は元のファイルとイコライザーの値で決める（QSoundEffect は URL ごとに波形を覚えるので、
    // 中身と URL を1対1にする。差し替えた元のファイルは大きさか更新時刻が変わって別の名前になる）
    const QFileInfo source(sourcePath);
    if (!isSafeVoiceWavFile(sourcePath)) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: refusing unsafe voice file" << sourcePath;
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(source.absoluteFilePath().toUtf8());
    hash.addData(QByteArrayView("\0", 1));
    hash.addData(QByteArray::number(source.size()));
    hash.addData(QByteArrayView("\0", 1));
    hash.addData(QByteArray::number(source.lastModified().toMSecsSinceEpoch()));
    const QString suffix = QStringLiteral("_l%1_m%2_h%3.wav").arg(eq.lowDb).arg(eq.midDb).arg(eq.highDb);
    const QString fileName = QLatin1String(kEqualizedPrefix) + QString::fromLatin1(hash.result().toHex().left(16)) + suffix;
    const QDir dir(cacheDir);
    const QString path = dir.absoluteFilePath(fileName);
    const QFileInfo existing(path);
    if (existing.isSymLink()) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: refusing symbolic link" << path;
        return {};
    }
    if (existing.isFile()) return path;

    // ほかのイコライザーの値で作ったファイルを片付け、同一設定でもキャッシュ総数を上限内に抑える
    const QStringList stale = dir.entryList({QLatin1String(kEqualizedPrefix) + QStringLiteral("*.wav")},
                                            QDir::Files, QDir::Time);
    QStringList keptSameSuffix;
    for (const QString& name : stale) {
        if (!name.endsWith(suffix)) {
            QFile::remove(dir.absoluteFilePath(name));
        } else {
            keptSameSuffix.append(name);
        }
    }
    for (qsizetype i = kMaxEqualizedCacheFiles - 1; i < keptSameSuffix.size(); ++i) {
        QFile::remove(dir.absoluteFilePath(keptSameSuffix.at(i)));
    }

    QByteArray bytes;
    const BoundedFile::Result read = BoundedFile::read(sourcePath, kMaxVoiceWavBytes, bytes);
    if (read != BoundedFile::Result::Ok) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: cannot equalize," << BoundedFile::describe(read, sourcePath, kMaxVoiceWavBytes);
        return {};
    }
    const PieceSoundProcessor::Pcm pcm = PieceSoundProcessor::decodeWav(bytes);
    if (!pcm.isValid()) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: cannot equalize, unsupported WAV format:" << sourcePath;
        return {};
    }
    const PieceSoundProcessor::Pcm processed =
        PieceSoundProcessor::equalize(pcm, eq, PieceSoundProcessor::kVoiceBands);
    if (!PrivateFileIO::writeOwnerOnlyAtomic(path, PieceSoundProcessor::encodeWav(processed))) {
        qCWarning(lcUi) << "ByoyomiSoundPlayer: cannot write" << path;
        return {};
    }
    return path;
}

QString ByoyomiSoundPlayer::playablePath(const QString& sourcePath)
{
    if (!isSafeVoiceWavFile(sourcePath)) return {};
    if (m_equalizer.isDefault() || m_unequalizable.contains(sourcePath)) return sourcePath;
    const QString equalized = equalizedWavPath(sourcePath, m_equalizer, cacheDirectory());
    if (equalized.isEmpty()) {
        // 安全性検査（シンボリックリンク・サイズ上限等）は上で確認済み。非対応 WAV のみそのまま鳴らす
        m_unequalizable.insert(sourcePath);
        return sourcePath;
    }
    return equalized;
}

void ByoyomiSoundPlayer::dropEqualizedEffects()
{
    QList<QSoundEffect*> dropped;
    for (auto it = m_effects.begin(); it != m_effects.end();) {
        const QString fileName = QFileInfo(QUrl(it.key()).toLocalFile()).fileName();
        if (fileName.startsWith(QLatin1String(kEqualizedPrefix))) {
            dropped.append(it.value());
            it = m_effects.erase(it);
        } else {
            ++it;
        }
    }
    // すぐに消してファイルを手放す。後で消す（deleteLater）と、直後に新しい値で加工するときに前のファイルを
    // 持ったままになり、Windows では開いているファイルを消せずにキャッシュに残る
    qDeleteAll(dropped);
}

void ByoyomiSoundPlayer::playCue(Cue cue, int seconds)
{
    const quint64 cacheKey = (static_cast<quint64>(static_cast<int>(cue)) << 32)
        | static_cast<quint32>(qMax(0, seconds));
    QString path;
    if (const auto it = m_resolvedPaths.constFind(cacheKey); it != m_resolvedPaths.cend()) {
        path = *it;
    } else {
        path = resolveCustomWav(m_voiceDir, cue, seconds);
        if (path.isEmpty()) path = builtInWavPath(cue);
        if (path.isEmpty()) return;
        path = playablePath(path);
        if (path.isEmpty()) return;
        m_resolvedPaths.insert(cacheKey, path);
    }

    QSoundEffect* effect = effectForUrl(QUrl::fromLocalFile(path));
    if (effect->status() == QSoundEffect::Error) {
        m_resolvedPaths.remove(cacheKey);
        qCWarning(lcUi) << "ByoyomiSoundPlayer: sound failed to load:" << effect->source();
        return;
    }
    effect->play();
}
