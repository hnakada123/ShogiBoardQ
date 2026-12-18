/// @file byoyomisoundplayer.cpp
/// @brief 対局時計の秒読み・カウントダウン音声再生サービスの実装

#include "byoyomisoundplayer.h"

#include "byoyomisoundcache.h"
#include "logcategories.h"
#include "shogiclock.h"
#include "soundsettings.h"

#include <QAudio>
#include <QFileInfo>
#include <QSoundEffect>
#include <QUrl>

#include <utility>

namespace {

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
    return ByoyomiSoundCache::synthesizeCue(cue);
}

QString ByoyomiSoundPlayer::resolveCustomWav(const QString& voiceDir, Cue cue, int seconds)
{
    return ByoyomiSoundCache::resolveCustomWav(voiceDir, cue, seconds);
}

QString ByoyomiSoundPlayer::equalizedWavPath(const QString& sourcePath, const SoundEqualizer& eq,
                                             const QString& cacheDir)
{
    return ByoyomiSoundCache::equalizedWavPath(sourcePath, eq, cacheDir);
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
    const int clamped = qBound(SoundSettings::byoyomiSoundVolume.minimum(), percent,
                               SoundSettings::byoyomiSoundVolume.maximum());
    if (m_volume == clamped) return;
    m_volume = clamped;
    SoundSettings::byoyomiSoundVolume.set(clamped);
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

QString ByoyomiSoundPlayer::playablePath(const QString& sourcePath)
{
    if (!ByoyomiSoundCache::isSafeVoiceWavFile(sourcePath)) return {};
    if (m_equalizer.isDefault() || m_unequalizable.contains(sourcePath)) return sourcePath;
    const QString equalized =
        ByoyomiSoundCache::equalizedWavPath(sourcePath, m_equalizer, ByoyomiSoundCache::cacheDirectory());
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
        if (fileName.startsWith(QLatin1String(ByoyomiSoundCache::kEqualizedPrefix))) {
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
        path = ByoyomiSoundCache::resolveCustomWav(m_voiceDir, cue, seconds);
        if (path.isEmpty()) path = ByoyomiSoundCache::builtInWavPath(cue);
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
