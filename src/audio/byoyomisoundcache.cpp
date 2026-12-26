/// @file byoyomisoundcache.cpp
/// @brief 秒読み音声の波形合成・カスタム WAV 解決・イコライザー加工キャッシュの実装

#include "byoyomisoundcache.h"

#include "apppaths.h"
#include "boundedfile.h"
#include "logcategories.h"
#include "privatefileio.h"

#include <QByteArrayView>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <cmath>
#include <utility>

namespace {

constexpr int kSampleRate = 44100;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr char kCacheSubdir[] = "byoyomi-sound";
/// イコライザーを掛けるカスタム音声の大きさの上限（44.1 kHz ステレオ 16bit で約1分半）
constexpr qint64 kMaxVoiceWavBytes = 16LL * 1024 * 1024;
/// イコライザー加工キャッシュの最大ファイル数
constexpr qsizetype kMaxEqualizedCacheFiles = 64;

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

QString cueFileName(ByoyomiSoundCue cue)
{
    switch (cue) {
    case ByoyomiSoundCue::Notice:  return QStringLiteral("notice_v1.wav");
    case ByoyomiSoundCue::Tick:    return QStringLiteral("tick_v1.wav");
    case ByoyomiSoundCue::Urgent:  return QStringLiteral("urgent_v1.wav");
    case ByoyomiSoundCue::Timeout: return QStringLiteral("timeout_v1.wav");
    case ByoyomiSoundCue::None:    return QString();
    }
    return QString();
}

} // namespace

bool ByoyomiSoundCache::isSafeVoiceWavFile(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
    const qint64 sz = info.size();
    return sz >= 0 && sz <= kMaxVoiceWavBytes;
}

PieceSoundProcessor::Pcm ByoyomiSoundCache::synthesizeCue(ByoyomiSoundCue cue)
{
    PieceSoundProcessor::Pcm pcm;
    pcm.sampleRate = kSampleRate;

    switch (cue) {
    case ByoyomiSoundCue::Notice: {
        // 柔らかな2音チャイム（A5 -> C#6）
        pcm.samples.fill(0.0f, static_cast<int>(0.22 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.11, 880.0, 0.42, 16.0, 0.18);
        addTone(pcm.samples, 0.075, 0.14, 1108.73, 0.45, 14.0, 0.15);
        break;
    }
    case ByoyomiSoundCue::Tick: {
        // 澄んだ短音（E5）
        pcm.samples.fill(0.0f, static_cast<int>(0.10 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.095, 659.25, 0.45, 24.0, 0.22);
        break;
    }
    case ByoyomiSoundCue::Urgent: {
        // 明瞭な高めのカウント音（A5）
        pcm.samples.fill(0.0f, static_cast<int>(0.11 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.105, 880.0, 0.55, 20.0, 0.28);
        break;
    }
    case ByoyomiSoundCue::Timeout: {
        // 低めの2連ブザー音（A4 x 2）
        pcm.samples.fill(0.0f, static_cast<int>(0.36 * kSampleRate));
        addTone(pcm.samples, 0.00, 0.14, 440.0, 0.52, 8.0, 0.35);
        addTone(pcm.samples, 0.17, 0.18, 440.0, 0.52, 7.0, 0.35);
        break;
    }
    case ByoyomiSoundCue::None:
        break;
    }
    return pcm;
}

QString ByoyomiSoundCache::resolveCustomWav(const QString& voiceDir, ByoyomiSoundCue cue, int seconds)
{
    if (voiceDir.isEmpty()) return {};
    const QDir dir(voiceDir);
    if (!dir.exists()) return {};

    QStringList candidates;
    if (cue == ByoyomiSoundCue::Timeout) {
        candidates << QStringLiteral("timeout.wav") << QStringLiteral("timeup.wav");
    } else if (seconds > 0) {
        candidates << QStringLiteral("%1.wav").arg(seconds)
                   << QStringLiteral("%1.wav").arg(seconds, 2, 10, QLatin1Char('0'));
    }
    for (const QString& name : std::as_const(candidates)) {
        const QString path = dir.filePath(name);
        if (isSafeVoiceWavFile(path)) return path;
    }
    return {};
}

QString ByoyomiSoundCache::cacheDirectory()
{
    const QString cacheRoot = AppPaths::cacheDirectory();
    if (cacheRoot.isEmpty()) return {};
    const QString path = cacheRoot + QLatin1Char('/') + QLatin1String(kCacheSubdir);
    if (!AppPaths::ensurePrivateDirectory(path)) return {};
    return path;
}

QString ByoyomiSoundCache::builtInWavPath(ByoyomiSoundCue cue)
{
    const QString name = cueFileName(cue);
    if (name.isEmpty()) return {};
    const QString cacheDir = cacheDirectory();
    if (cacheDir.isEmpty()) return {};
    const QString path = QDir(cacheDir).absoluteFilePath(name);
    const QFileInfo existing(path);
    if (existing.isSymLink()) {
        qCWarning(lcUi) << "ByoyomiSoundCache: refusing symbolic link" << path;
        return {};
    }
    if (existing.isFile()) return path;

    const PieceSoundProcessor::Pcm pcm = synthesizeCue(cue);
    if (!pcm.isValid()) return {};
    if (!PrivateFileIO::writeOwnerOnlyAtomic(path, PieceSoundProcessor::encodeWav(pcm))) {
        qCWarning(lcUi) << "ByoyomiSoundCache: cannot write" << path;
        return {};
    }
    return path;
}

QString ByoyomiSoundCache::equalizedWavPath(const QString& sourcePath, const SoundEqualizer& eqIn,
                                            const QString& cacheDir)
{
    const SoundEqualizer eq = eqIn.clamped();
    if (sourcePath.isEmpty() || cacheDir.isEmpty() || eq.isDefault()) return {};

    // 名前は元のファイルとイコライザーの値で決める（QSoundEffect は URL ごとに波形を覚えるので、
    // 中身と URL を1対1にする。差し替えた元のファイルは大きさか更新時刻が変わって別の名前になる）
    const QFileInfo source(sourcePath);
    if (!isSafeVoiceWavFile(sourcePath)) {
        qCWarning(lcUi) << "ByoyomiSoundCache: refusing unsafe voice file" << sourcePath;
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
        qCWarning(lcUi) << "ByoyomiSoundCache: refusing symbolic link" << path;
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
        qCWarning(lcUi) << "ByoyomiSoundCache: cannot equalize," << BoundedFile::describe(read, sourcePath, kMaxVoiceWavBytes);
        return {};
    }
    const PieceSoundProcessor::Pcm pcm = PieceSoundProcessor::decodeWav(bytes);
    if (!pcm.isValid()) {
        qCWarning(lcUi) << "ByoyomiSoundCache: cannot equalize, unsupported WAV format:" << sourcePath;
        return {};
    }
    const PieceSoundProcessor::Pcm processed =
        PieceSoundProcessor::equalize(pcm, eq, PieceSoundProcessor::kVoiceBands);
    if (!PrivateFileIO::writeOwnerOnlyAtomic(path, PieceSoundProcessor::encodeWav(processed))) {
        qCWarning(lcUi) << "ByoyomiSoundCache: cannot write" << path;
        return {};
    }
    return path;
}
