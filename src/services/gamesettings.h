#ifndef GAMESETTINGS_H
#define GAMESETTINGS_H

/// @file gamesettings.h
/// @brief 対局・棋譜設定の永続化
///
/// 棋譜ファイルI/O・棋譜欄・対局開始・棋譜貼り付け・局面集・持将棋に関する設定を提供します。

#include <QString>
#include <QStringList>
#include <QSize>
#include "boardsquaresize.h"
#include "handicaps.h"
#include "setting.h"
#include "timecontrol.h"

namespace GameSettings {

// --- 棋譜ファイルI/O ---

/// 最後に開いた棋譜ファイルのディレクトリ
inline constexpr SettingKey<QString> lastKifuDirectory{"General/lastKifuDirectory"};

/// 最後に保存した棋譜ファイルのディレクトリ
inline constexpr SettingKey<QString> lastKifuSaveDirectory{"General/lastKifuSaveDirectory"};

// --- 棋譜欄 ---

/// 棋譜欄・分岐候補欄のフォントサイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> kifuPaneFontSize{"FontSize/kifuPane", 10, 8, 24};

/// 棋譜欄の消費時間列の表示状態（デフォルト: true）
inline constexpr SettingKey<bool> kifuTimeColumnVisible{"RecordPane/timeColumnVisible", true};

/// 棋譜欄のしおり列の表示状態（デフォルト: true）
inline constexpr SettingKey<bool> kifuBookmarkColumnVisible{"RecordPane/bookmarkColumnVisible", true};

/// 棋譜欄のコメント列の表示状態（デフォルト: true）
inline constexpr SettingKey<bool> kifuCommentColumnVisible{"RecordPane/commentColumnVisible", true};

/// 分岐候補欄の開閉状態（デフォルト: 展開）
inline constexpr SettingKey<bool> kifuBranchExpanded{"RecordPane/branchExpanded", true};

// --- メインタブ（コメント・対局情報） ---

/// 棋譜コメントタブのフォントサイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> commentFontSize{"FontSize/comment", 10, 8, 24};

/// 対局情報タブのフォントサイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> gameInfoFontSize{"FontSize/gameInfo", 10, 8, 24};

/// 対局情報の表の列幅（項目名の列だけ。0 は内容に合わせる。旧キーからの移行は起動時の SettingsMigrator が行う）
ListSetting<int> gameInfoColumnWidths();

// --- 対局開始 ---

/// 対局開始ダイアログのウィンドウサイズ（デフォルト: 1000x670）
inline constexpr SettingKey<QSize> startGameDialogSize{"SizeRelated/startGameDialogSize", QSize(1000, 670)};

/// 対局開始ダイアログのフォントサイズ（デフォルト: 9）
inline constexpr SettingKey<int> startGameDialogFontSize{"FontSize/startGameDialog", 9};

/// 段級位を選んだエンジンとの勝敗（古い順。強さのプリセットIDに、勝ちなら + 、負けなら - を付けたもの。StrengthAdvisor）
inline const ListSetting<QString> strengthResults{"StrengthAdvisor", "result"};

// --- 対局開始ダイアログの対局条件（前回の条件を次の対局で復元する） ---

namespace StartGame {

/// 対局者ごとの項目。1 は先手／下手、2 は後手／上手
struct Player {
    Setting<bool> isHuman;
    Setting<bool> isEngine;          ///< isHuman の反対。旧版との互換のため保存だけする
    Setting<QString> humanName;      ///< 未保存なら読む側で翻訳した「You」を補う（既定の名前は保存しない）
    Setting<int> engineNumber;       ///< 以前の版の登録一覧の番号（名前が無いときだけ読む）
    Setting<QString> engineName;     ///< エンジンの名前（id name）
    Setting<QString> enginePath;     ///< 以前の版の実行ファイルのパス（名前が無いときだけ読む）
    Setting<int> basicTimeHour;
    Setting<int> basicTimeMinutes;
    Setting<int> byoyomiSec;
    Setting<int> addEachMoveSec;
    Setting<QString> strengthPreset; ///< 段級位プリセットID（空=エンジン設定に従う、"max"=全力、"6d".."15k"）

    /// 持ち時間・秒読み・加算（時間・分・秒の項目に保存した値をミリ秒にする）
    TimeControlSide time() const;
    /// 時間を時間・分・秒の項目に保存する（秒未満は切り捨てる）
    void setTime(const TimeControlSide& time) const;
    /// 未保存のときの時間
    TimeControlSide defaultTime() const;
};

/// 対局者 number（'1' か '2'）の項目（キーは "GameSettings/<項目><番号>"）。human は人間が指すかの既定値。
/// 時間の既定値は10分＋秒読み30秒（後手の既定がエンジンなので、時間無制限では初回に対局を始められない）
inline Player playerSettings(char number, bool human)
{
    const auto key = [number](const char* name) { return QByteArray("GameSettings/") + name + number; };
    return {{key("isHuman"), human}, {key("isEngine"), !human},
            {key("humanName"), QString()}, {key("engineNumber"), 0},
            {key("engineName"), QString()}, {key("enginePath"), QString()},
            {key("basicTimeHour"), 0}, {key("basicTimeMinutes"), 10},
            {key("byoyomiSec"), 30}, {key("addEachMoveSec"), 0},
            {key("strengthPreset"), QString()}};
}

inline const Player player1 = playerSettings('1', true);
inline const Player player2 = playerSettings('2', false);

/// 後手／上手の持ち時間を先手と別に設定するか
inline constexpr SettingKey<bool> separateSecondPlayerTime{"GameSettings/isGroupBoxSecondPlayerTimeSettingsChecked", false};

/// 開始局面の手合割の名前（Handicaps の名前。空なら現在の局面。デフォルト: 平手）。読み書きは startingPosition()
inline constexpr SettingKey<QString> startingPositionName{"GameSettings/startingPositionName", "平手"};
/// 以前の版の開始局面の番号（0=現在の局面、1..14=以前の一覧の並び）。読むだけで、保存すると消す
inline constexpr SettingKey<int> startingPositionNumber{"GameSettings/startingPositionNumber", 1};

/// 保存した開始局面の手合割（nullptr は現在の局面。知らない名前は平手）。
/// 以前の版が番号で保存していれば、以前の一覧の並びで読む
const Handicaps::Handicap* startingPosition();
/// 開始局面を手合割の名前で保存する（nullptr は現在の局面。以前の版の番号は消す）
void setStartingPosition(const Handicaps::Handicap* handicap);

/// 最大手数（デフォルト: 1000）
inline constexpr SettingKey<int> maxMoves{"GameSettings/maxMoves", 1000};

/// 連続対局数（エンジン同士のとき。デフォルト: 1）
inline constexpr SettingKey<int> consecutiveGames{"GameSettings/consecutiveGames", 1};

/// 人間を手前に表示するか（デフォルト: true）
inline constexpr SettingKey<bool> showHumanInFront{"GameSettings/isShowHumanInFront", true};

/// 人間とエンジンの対局中は、形勢（評価値グラフ）と読み（思考・矢印）を隠すか（デフォルト: false）
inline constexpr SettingKey<bool> hideThinking{"GameSettings/hideThinking", false};

/// 終局時に棋譜を自動保存するか（デフォルト: true）
inline constexpr SettingKey<bool> autoSaveKifu{"GameSettings/isAutoSaveKifu", true};

/// 自動保存先。未保存なら読む側で defaultKifuSaveDir() を補う
inline constexpr SettingKey<QString> kifuSaveDir{"GameSettings/kifuSaveDir"};
/// 自動保存先の既定（ドキュメントフォルダの中の ShogiBoardQ。初めて保存するときに作る）
QString defaultKifuSaveDir();

/// 時間切れを負けにするか（デフォルト: true）
inline constexpr SettingKey<bool> loseOnTimeout{"GameSettings/isLoseOnTimeout", true};

/// 連続対局で1局ごとに手番を入れ替えるか（デフォルト: false）
inline constexpr SettingKey<bool> switchTurnEachGame{"GameSettings/isSwitchTurnEachGame", false};

/// 持将棋ルール（対局ダイアログのコンボの位置。0 = なし・1 = 24点法・2 = 27点法。デフォルト: 0 = なし）。
/// 対局ダイアログだけが読み書きし、対局は MatchStartOptions::jishogiRule で受け取る
inline constexpr SettingKey<int> jishogiRule{"GameSettings/jishogiRule", 0};

} // namespace StartGame

// --- 棋譜貼り付け ---

/// 棋譜貼り付けダイアログのウィンドウサイズ（デフォルト: 600x500）
inline constexpr SettingKey<QSize> kifuPasteDialogSize{"SizeRelated/kifuPasteDialogSize", QSize(600, 500)};

/// 棋譜貼り付けダイアログのフォントサイズ（デフォルト: 10）
inline constexpr SettingKey<int> kifuPasteDialogFontSize{"FontSize/kifuPasteDialog", 10};

/// 「最近開いた棋譜」のファイル（新しい順。件数の上限は RecentKifuController::kLimit）
inline constexpr SettingKey<QStringList> recentKifuFiles{"KifuFile/recentFiles"};

// --- 局面集 ---

/// 局面集ビューアの最近使ったファイルリスト（最大5件）
inline constexpr SettingKey<QStringList> sfenCollectionRecentFiles{"SfenCollection/recentFiles"};

/// 局面集ビューアの将棋盤マスサイズ（デフォルト: 50。範囲は BoardSquareSize）
inline constexpr BoundedSettingKey<int> sfenCollectionSquareSize{"SfenCollection/squareSize", BoardSquareSize::kDefault,
                                                                 BoardSquareSize::kMin, BoardSquareSize::kMax};

/// 局面集ビューアの最後に開いたディレクトリ
inline constexpr SettingKey<QString> sfenCollectionLastDirectory{"SfenCollection/lastDirectory"};

// --- 持将棋 ---

/// 持将棋の点数ダイアログのフォントサイズ（デフォルト: 10）
inline constexpr SettingKey<int> jishogiScoreFontSize{"FontSize/jishogiScore", 10};

/// 持将棋の点数ダイアログの最小の大きさ
inline constexpr QSize kJishogiScoreDialogMinimumSize{480, 360};

/// 持将棋の点数ダイアログのウィンドウサイズ（デフォルト: 660x640。最小サイズ未満の旧保存は起動時の SettingsMigrator が除去する）
inline constexpr SettingKey<QSize> jishogiScoreDialogSize{"JishogiScore/dialogSize", QSize(660, 640)};

// --- 棋譜ライブラリ・個人戦績 ---

/// 棋譜ライブラリダイアログのウィンドウサイズ（デフォルト: 1040x680）
inline constexpr SettingKey<QSize> kifuLibraryDialogSize{"KifuLibrary/dialogSize", QSize(1040, 680)};

/// 棋譜ライブラリダイアログのフォントサイズ（デフォルト: 0 = ダイアログ既定pt基準）
inline constexpr SettingKey<int> kifuLibraryDialogFontSize{"FontSize/kifuLibraryDialog", 0};

/// 棋譜ライブラリに登録したスキャン対象フォルダ一覧（追加・解除したときだけ保存する）。読むのは kifuLibraryFolderList()
inline constexpr SettingKey<QStringList> kifuLibraryFolders{"KifuLibrary/folders"};
/// 棋譜ライブラリの対象フォルダ。一度も追加・解除していなければ、対局の自動保存先（フォルダがあるとき）
QStringList kifuLibraryFolderList();

/// 個人戦績集計の対象対局者名（カンマ区切り。空なら対局開始ダイアログの自分の名前）
inline constexpr SettingKey<QString> kifuLibraryPlayerNames{"KifuLibrary/playerNames"};

/// 棋譜ライブラリ一覧表の列幅
inline ListSetting<int> kifuLibraryColumnWidths()
{
    return ListSetting<int>(QStringLiteral("KifuLibrary/columnWidths"), "width");
}

} // namespace GameSettings

#endif // GAMESETTINGS_H
