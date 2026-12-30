#ifndef APPSETTINGS_H
#define APPSETTINGS_H

/// @file appsettings.h
/// @brief アプリケーション全般設定の永続化
///
/// 言語・UI状態・メニューウィンドウ・メインウィンドウに関する設定を提供します。
/// 対局画面の外観（駒のセット・配色・見た目）と外観ダイアログの設定は style の AppearanceSettings、
/// 駒音・秒読み音声の設定は audio/config の SoundSettings。

#include <QString>
#include <QStringList>
#include <QSize>
#include "boardsquaresize.h"
#include "setting.h"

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

// --- 画面の配色 ---

/// 画面の配色（"system" は OS に合わせる、"light"、"dark"。起動時に反映する）
inline constexpr SettingKey<QString> colorScheme{"General/colorScheme", "system"};

// --- GUI共通フォント ---

/// 空文字列は標準の書体を使用する。
inline constexpr SettingKey<QString> uiFontFamily{"General/uiFontFamily"};

/// フォント設定ダイアログのウィンドウサイズ（デフォルト: 520x300）
inline constexpr SettingKey<QSize> fontSettingsDialogSize{"SizeRelated/fontSettingsDialogSize", QSize(520, 300)};
/// キーボードショートカット一覧のウィンドウサイズ（デフォルト: 460x560）
inline constexpr SettingKey<QSize> shortcutListDialogSize{"SizeRelated/shortcutListDialogSize", QSize(460, 560)};
/// キーボードショートカット一覧の文字の大きさ（0 はダイアログの元の大きさ）
inline constexpr SettingKey<int> shortcutListDialogFontSize{"DialogAppearance/shortcutList/fontSize", 0};

// --- UI状態 ---

/// ツールバーの表示状態（デフォルト: true）
inline constexpr SettingKey<bool> toolbarVisible{"UI/toolbarVisible", true};

/// 選択した駒の合法な移動先を表示（デフォルト: true）
inline constexpr SettingKey<bool> legalMovesVisible{"UI/legalMovesVisible", true};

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
