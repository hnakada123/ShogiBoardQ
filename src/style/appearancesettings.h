#ifndef APPEARANCESETTINGS_H
#define APPEARANCESETTINGS_H

/// @file appearancesettings.h
/// @brief 対局画面の外観（駒のセット・配色・見た目）と外観ダイアログの設定の永続化
///
/// 外観の値の型（BoardColors・BoardVisuals・PieceStyleCatalog）と同じ style の層に置く。
/// 外観を読み書きするのは BoardAppearance（変更を知らせる）で、ほかの部品はそれを使う。

#include <QSize>
#include <QString>

#include "boardcolors.h"
#include "boardvisuals.h"
#include "piecestylecatalog.h"
#include "setting.h"

namespace AppearanceSettings {

// --- 外観 ---

/// 旧版の外観設定（廃止駒セット・旧数値タブ番号・駒台木目未分離）を現行形式へ移行する（起動時に1回呼ぶ）
void migrateLegacy();

/// 駒画像の種類（PieceStyleCatalog の ID。未設定・未知の値は standard を返す。書き込み副作用なし）
QString pieceStyle();
/// 設定ファイル上の生値（削除直後の選択判定用。カタログ照合・フォールバックを行わない）
QString rawPieceStyle();
void setPieceStyle(const QString& style);

/// 盤面の配色（不正な色は標準色に戻す）
BoardColors boardColors();
void setBoardColors(const BoardColors& colors);
/// 木目・駒の影・駒の大きさ
BoardVisuals boardVisuals();
void setBoardVisuals(const BoardVisuals& visuals);

// --- 外観ダイアログ ---

/// 外観ダイアログの文字の大きさ（0 は元の大きさ）
inline constexpr SettingKey<int> boardColorsDialogFontSize{"DialogAppearance/boardColors/fontSize", 0};
/// 色の選択ダイアログの文字の大きさ（0 は元の大きさ）
inline constexpr SettingKey<int> colorPickerDialogFontSize{"DialogAppearance/colorPicker/fontSize", 0};
/// カスタム駒情報編集ダイアログの文字の大きさ（0 は元の大きさ）
inline constexpr SettingKey<int> customPieceMetadataDialogFontSize{"DialogAppearance/customPieceMetadata/fontSize", 0};
/// 駒制作ダイアログの文字の大きさ（0 は元の大きさ）
inline constexpr SettingKey<int> pieceCreatorDialogFontSize{"DialogAppearance/pieceCreator/fontSize", 0};
/// 「詳細」の中で開いていたタブの番号
inline constexpr SettingKey<int> boardColorDialogTab{"UI/boardColorDialogTab", 5};
/// 外観ダイアログで開いていたタブの id（外観ダイアログが決める。旧版のタブの番号は id に読み替える）
QString appearanceSection();
void setAppearanceSection(const QString& id);
/// 外観ダイアログの駒の絞り込み（PieceStyleCatalog::Family の値。0 は「すべて」。項目の並びは filterFamilies()）
inline constexpr BoundedSettingKey<int> appearancePieceFilter{
    "UI/appearancePieceFilter", 0, 0, static_cast<int>(PieceStyleCatalog::Family::Count) - 1};
inline constexpr SettingKey<QSize> boardColorDialogSize{"SizeRelated/boardColorDialogSize", QSize(1180, 800)};
inline constexpr SettingKey<QSize> boardColorPickerSize{"SizeRelated/boardColorPickerSize", QSize()};
inline constexpr SettingKey<QSize> customPieceMetadataDialogSize{"SizeRelated/customPieceMetadataDialogSize", QSize()};
inline constexpr SettingKey<QSize> pieceCreatorDialogSize{"SizeRelated/pieceCreatorDialogSize", QSize(1120, 760)};
/// 駒制作ダイアログの「画像の駒」で、最後に画像を選んだフォルダ
inline constexpr SettingKey<QString> pieceImageLastDirectory{"PieceCreator/imageLastDirectory"};

} // namespace AppearanceSettings

#endif // APPEARANCESETTINGS_H
