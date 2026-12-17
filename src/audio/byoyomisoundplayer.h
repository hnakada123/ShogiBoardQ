#ifndef BYOYOMISOUNDPLAYER_H
#define BYOYOMISOUNDPLAYER_H

/// @file byoyomisoundplayer.h
/// @brief 対局時計の秒読み・カウントダウン音声再生サービスの定義

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

#include "byoyomisoundcue.h"
#include "piecesoundprocessor.h"
#include "shogitypes.h"

class QSoundEffect;
class ShogiClock;

/**
 * @brief 対局時計（ShogiClock）の残り時間に応じて秒読み音声を再生するサービス
 *
 * 責務:
 * - ShogiClock::timeUpdated / playerTimeOut を受けて、適切な節目の秒数・時間切れで音を鳴らす
 * - 有効/無効・音量・イコライザー・カスタム音声フォルダの保持と AppSettings への永続化
 * - デフォルトでは内蔵の対局時計音（予告・カウント・ラスト5秒・時間切れ）を合成して再生する
 * - カスタム音声フォルダが設定されている場合、"{秒数}.wav" や "timeout.wav" があれば優先再生する
 * - イコライザーが既定値以外のときは、鳴らす WAV（内蔵・カスタムとも）を PieceSoundProcessor で
 *   声向けの帯域（kVoiceBands）で加工してキャッシュに書き出し、それを再生する。加工できない WAV はそのまま鳴らす
 *
 * 無効のあいだは QSoundEffect を生成しないため、オーディオデバイスを開かない。
 */
class ByoyomiSoundPlayer : public QObject
{
    Q_OBJECT

public:
    /// 鳴らす音の種類（値の定義は services の byoyomisoundcue.h。設定ダイアログと共通）
    using Cue = ByoyomiSoundCue;

    /// 重複再生を防ぐための前回通知状態
    struct TickState {
        bool valid = false;
        Turn turn = Turn::Black;
        int sec = -1;
        bool inByoyomi = false;
    };

    /// 1回の更新で鳴らすべき音の判定結果
    struct Decision {
        Cue cue = Cue::None;
        int seconds = 0;
    };

    explicit ByoyomiSoundPlayer(const ShogiClock* clock, QObject* parent = nullptr);

    /// 秒読み音声が有効かどうか
    bool isEnabled() const { return m_enabled; }

    /// 音量（0〜100 %）
    int volume() const { return m_volume; }

    /// カスタム音声フォルダ（空なら内蔵の対局時計音を使用）
    QString voiceDirectory() const { return m_voiceDir; }

    /// イコライザー
    SoundEqualizer equalizer() const { return m_equalizer; }

    /// 残り時間と秒読み状態から鳴らすべき音を判定する（テスト可能な純粋ロジック）
    static Decision evaluateTick(TickState& state, Turn turn, qint64 remainingMs, bool inByoyomi, bool hasByoyomi);

    /// 内蔵の対局時計音の PCM 波形を合成する
    static PieceSoundProcessor::Pcm synthesizeCue(Cue cue);

    /// カスタム音声フォルダ内で該当する WAV ファイルのパスを返す（なければ空）
    static QString resolveCustomWav(const QString& voiceDir, Cue cue, int seconds);

    /// sourcePath の WAV にイコライザーを掛けたファイルを cacheDir に作り、そのパスを返す
    /// （既に作ってあればそれを返す。既定値・読めない・対応外の形式・書けないときは空）。
    /// 名前は元のファイルの場所・大きさ・更新時刻とイコライザーの値で決め、ほかの値で作ったファイルは消す
    static QString equalizedWavPath(const QString& sourcePath, const SoundEqualizer& eq, const QString& cacheDir);

public slots:
    /// 秒読み音声の有効/無効を切り替え、設定に保存する
    void setEnabled(bool enabled);

    /// 音量（0〜100 %）を設定し、設定に保存する
    void setVolume(int percent);

    /// カスタム音声フォルダを設定し、設定に保存する
    void setVoiceDirectory(const QString& directory);

    /// イコライザーを設定し、設定に保存する
    void setEqualizer(const SoundEqualizer& equalizer);

    /// 有効/無効にかかわらず指定の音を再生する（設定ダイアログの試聴用）
    void preview(ByoyomiSoundCue cue);

private slots:
    void onTimeUpdated();
    void onPlayerTimeOut(Turn player);

private:
    QSoundEffect* effectForUrl(const QUrl& url);
    void applyVolumeToAll();
    QString cacheDirectory() const;
    QString builtInWavPath(Cue cue) const;
    QString playablePath(const QString& sourcePath);
    void dropEqualizedEffects();
    void playCue(Cue cue, int seconds);

    const ShogiClock* m_clock = nullptr;
    QHash<QString, QSoundEffect*> m_effects;  ///< URL文字列ごとの効果音キャッシュ（親=this）
    QHash<quint64, QString> m_resolvedPaths;  ///< (Cue, seconds) → 再生用WAVパスの解決キャッシュ
    bool m_enabled;
    int m_volume;
    QString m_voiceDir;
    SoundEqualizer m_equalizer;
    QSet<QString> m_unequalizable;  ///< イコライザーを掛けられなかった WAV（今のイコライザーの値で再び試さない）
    TickState m_state;
};

#endif // BYOYOMISOUNDPLAYER_H
