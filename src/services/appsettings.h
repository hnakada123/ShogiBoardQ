#ifndef APPSETTINGS_H
#define APPSETTINGS_H

/// @file appsettings.h
/// @brief アプリケーション全般設定の永続化
///
/// 言語・UI状態・駒音・メニューウィンドウ・メインウィンドウに関する設定を提供します。
/// 対局画面の外観（駒のセット・配色・見た目）と外観ダイアログの設定は style の AppearanceSettings。

#include <QString>
#include <QStringList>
#include <QSize>
#include "boardsquaresize.h"
#include "piecesoundtone.h"
#include "setting.h"
#include "soundequalizer.h"

namespace AppSettings {

// --- 補助ダイアログ（DialogFontScale）の文字の大きさと大きさ ---
// 文字の大きさの既定値 0 は「ダイアログの元の大きさ」。大きさは保存するダイアログだけ持つ
inline constexpr SettingKey<int> messageBoxFontSize{"DialogAppearance/messageBox/fontSize", 0};
inline constexpr SettingKey<int> bookmarkDialogFontSize{"DialogAppearance/bookmark/fontSize", 0};
inline constexpr SettingKey<QSize> bookmarkDialogSize{"DialogAppearance/bookmark/size", QSize()};
inline constexpr SettingKey<int> dockLayoutNameDialogFontSize{"DialogAppearance/dockLayoutName/fontSize", 0};
inline constexpr SettingKey<QSize> dockLayoutNameDialogSize{"DialogAppearance/dockLayoutName/size", QSize()};
inline constexpr SettingKey<int> pieceSoundDialogFontSize{"DialogAppearance/pieceSound/fontSize", 0};
inline constexpr SettingKey<QSize> pieceSoundDialogSize{"DialogAppearance/pieceSound/size", QSize()};
inline constexpr SettingKey<int> byoyomiSoundDialogFontSize{"DialogAppearance/byoyomiSound/fontSize", 0};
inline constexpr SettingKey<QSize> byoyomiSoundDialogSize{"DialogAppearance/byoyomiSound/size", QSize()};
inline constexpr SettingKey<int> promotionDialogFontSize{"DialogAppearance/promotion/fontSize", 0};
inline constexpr SettingKey<QSize> promotionDialogSize{"DialogAppearance/promotion/size", QSize()};
inline constexpr SettingKey<int> pvBoardDialogFontSize{"DialogAppearance/pvBoard/fontSize", 0};
inline constexpr SettingKey<int> sfenCollectionDialogFontSize{"DialogAppearance/sfenCollection/fontSize", 0};
inline constexpr SettingKey<int> versionDialogFontSize{"DialogAppearance/version/fontSize", 0};
inline constexpr SettingKey<int> fontSettingsDialogFontSize{"DialogAppearance/fontSettings/fontSize", 0};
inline constexpr SettingKey<int> evaluationChartDialogFontSize{"DialogAppearance/evaluationChart/fontSize", 0};

inline constexpr SettingKey<QSize> versionDialogSize{"SizeRelated/versionDialogSize", QSize(680, 760)};
inline constexpr SettingKey<int> versionDialogDocument{"UI/versionDialogDocument", 0};

// --- 言語 ---

/// 言語コード（デフォルト: "system"）
inline constexpr SettingKey<QString> language{"General/language", "system"};
inline constexpr SettingKey<QString> moveNotation{"General/moveNotation", "auto"};
inline constexpr SettingKey<bool> notationOrigin{"General/notationOrigin", false};

// --- GUI共通フォント ---

/// 空文字列は標準の書体を使用する。
inline constexpr SettingKey<QString> uiFontFamily{"General/uiFontFamily"};

/// フォント設定ダイアログのウィンドウサイズ（デフォルト: 520x300）
inline constexpr SettingKey<QSize> fontSettingsDialogSize{"SizeRelated/fontSettingsDialogSize", QSize(520, 300)};

// --- UI状態 ---

/// ツールバーの表示状態（デフォルト: true）
inline constexpr SettingKey<bool> toolbarVisible{"UI/toolbarVisible", true};

/// 選択した駒の合法な移動先を表示（デフォルト: true）
inline constexpr SettingKey<bool> legalMovesVisible{"UI/legalMovesVisible", true};

/// 駒音（駒を指したときの効果音）の有効/無効（デフォルト: true）
inline constexpr SettingKey<bool> pieceSoundEnabled{"Sound/pieceSoundEnabled", true};

/// 駒音の音量 0〜100 %（デフォルト: 30。範囲外の値は丸める）。標準の駒音（piece_move.wav）は既定の音量で聴くことを前提に調整されている
inline constexpr BoundedSettingKey<int> pieceSoundVolume{"Sound/pieceSoundVolume", 30, 0, 100};

/// 駒音の音質（音の高さ・3バンドEQ。デフォルト: すべて 0。範囲外の値は丸める）
inline const StructSetting<PieceSoundTone> pieceSoundTone{
    {SettingField<PieceSoundTone>::of("Sound/pieceSoundPitch", &PieceSoundTone::pitchSemitones),
     SettingField<PieceSoundTone>::of("Sound/pieceSoundEqLow", &PieceSoundTone::lowDb),
     SettingField<PieceSoundTone>::of("Sound/pieceSoundEqMid", &PieceSoundTone::midDb),
     SettingField<PieceSoundTone>::of("Sound/pieceSoundEqHigh", &PieceSoundTone::highDb)},
    &PieceSoundTone::clamped};

/// 秒読み音声の有効/無効（デフォルト: true）
inline constexpr SettingKey<bool> byoyomiSoundEnabled{"Sound/byoyomiSoundEnabled", true};

/// 秒読み音声の音量 0〜100 %（デフォルト: 50）
inline constexpr BoundedSettingKey<int> byoyomiSoundVolume{"Sound/byoyomiSoundVolume", 50, 0, 100};

/// 秒読み音声のカスタム WAV フォルダ（空なら内蔵の対局時計音を使用）
inline constexpr SettingKey<QString> byoyomiSoundVoiceDir{"Sound/byoyomiSoundVoiceDir"};

/// 秒読み音声の3バンドEQ（内蔵の対局時計音・カスタム音声の両方に掛ける。デフォルト: すべて 0。範囲外の値は丸める）
inline const StructSetting<SoundEqualizer> byoyomiSoundEqualizer{
    {SettingField<SoundEqualizer>::of("Sound/byoyomiSoundEqLow", &SoundEqualizer::lowDb),
     SettingField<SoundEqualizer>::of("Sound/byoyomiSoundEqMid", &SoundEqualizer::midDb),
     SettingField<SoundEqualizer>::of("Sound/byoyomiSoundEqHigh", &SoundEqualizer::highDb)},
    &SoundEqualizer::clamped};

// --- メニューウィンドウ ---

/// メニューウィンドウのお気に入りアクションリスト
inline constexpr SettingKey<QStringList> menuWindowFavorites{"MenuWindow/favorites"};

/// メニューウィンドウのボタンサイズ（デフォルト: 104。48〜120）
inline constexpr BoundedSettingKey<int> menuWindowButtonSize{"MenuWindow/buttonSize", 104, 48, 120};

/// メニューウィンドウのフォントサイズ（デフォルト: 12）
inline constexpr BoundedSettingKey<int> menuWindowFontSize{"MenuWindow/fontSize", 12, 7, 24};

/// メニューウィンドウで最後に選択したタブ
inline constexpr SettingKey<int> menuWindowCurrentTab{"MenuWindow/currentTab", 0};

// --- メインウィンドウ ---

/// メインウィンドウのサイズ（デフォルト: 1100x720）
inline constexpr SettingKey<QSize> mainWindowSize{"SizeRelated/mainWindowSize", QSize(1100, 720)};

/// 本体の盤のマスの大きさ（ピクセル、デフォルト: 50。範囲は BoardSquareSize）。
/// 読み書きは本体の盤の拡大・縮小を受け持つ MainWindowAppearanceController（変わるたびに保存する）
inline constexpr BoundedSettingKey<int> squareSize{"SizeRelated/squareSize", BoardSquareSize::kDefault, BoardSquareSize::kMin,
                                                   BoardSquareSize::kMax};

} // namespace AppSettings

#endif // APPSETTINGS_H
