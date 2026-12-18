#ifndef BYOYOMISOUNDCACHE_H
#define BYOYOMISOUNDCACHE_H

/// @file byoyomisoundcache.h
/// @brief 秒読み音声の波形合成・カスタム WAV 解決・イコライザー加工キャッシュ（Qt6::Multimedia 非依存）

#include <QString>

#include "byoyomisoundcue.h"
#include "piecesoundprocessor.h"
#include "soundequalizer.h"

/**
 * @brief 秒読み音声の WAV 生成・探索・イコライザー加工キャッシュを担う純粋キャッシュ層
 *
 * 音声再生（QSoundEffect / Qt6::Multimedia）から切り離されており、内蔵対局時計音の PCM 合成、
 * カスタム音声フォルダの安全解決、イコライザー適用済み WAV のキャッシュ管理を行う。
 */
class ByoyomiSoundCache
{
public:
    /// イコライザーを掛けたキャッシュファイル名の接頭辞（内蔵音のキャッシュと分ける）
    static constexpr char kEqualizedPrefix[] = "eq_";

    /// カスタム音声 WAV ファイルが安全に読み込み可能か検証する（シンボリックリンク・サイズ上限を拒否）
    static bool isSafeVoiceWavFile(const QString& path);

    /// 内蔵の対局時計音の PCM 波形を合成する
    static PieceSoundProcessor::Pcm synthesizeCue(ByoyomiSoundCue cue);

    /// カスタム音声フォルダ内で該当する WAV ファイルのパスを返す（なければ空）
    static QString resolveCustomWav(const QString& voiceDir, ByoyomiSoundCue cue, int seconds);

    /// 秒読み音声キャッシュディレクトリのパスを返す（作成失敗時は空）
    static QString cacheDirectory();

    /// 内蔵の対局時計音 WAV のキャッシュパスを返す（未生成なら合成して書き出す）
    static QString builtInWavPath(ByoyomiSoundCue cue);

    /// sourcePath の WAV にイコライザーを掛けたファイルを cacheDir に作り、そのパスを返す
    /// （既に作ってあればそれを返す。既定値・読めない・対応外の形式・書けないときは空）。
    /// 名前は元のファイルの場所・大きさ・更新時刻とイコライザーの値で決め、ほかの値で作ったファイルは消す
    static QString equalizedWavPath(const QString& sourcePath, const SoundEqualizer& eq, const QString& cacheDir);
};

#endif // BYOYOMISOUNDCACHE_H
