# ボタン配色仕様

## 概要

アプリケーション全体のボタンとラベルに一貫した見た目を付けるため、部品に「役割」（`AppTheme::Role`）を付け、役割ごとの見た目をアプリ全体のスタイルシート1つで決めている。色の値（カラートークン）・役割・スタイルシートはすべて `src/style/apptheme.{h,cpp}` の `AppTheme` 名前空間に集約されている（以前の `src/style/buttonstyles.h` の `ButtonStyles` は 2026-12-06 にこれへ置き換えた）。

## 設計方針

- **役割で指定する**: 部品には `AppTheme::setRole(widget, AppTheme::Role::PrimaryAction)` のように役割だけを付け、色の文字列を書かない。役割は Qt の動的プロパティ `sbqRole`（`AppTheme::kRoleProperty`）に入り、全体のスタイルシートが `QPushButton[sbqRole="primary"]` のようなセレクタで見た目を決める
- **一箇所管理**: 色は `AppTheme::Colors` のトークン（`kPrimaryBg` など）だけに書き、スタイルシートは `AppTheme::styleSheet()` が1度だけ組み立てる。`main.cpp` が `AppTheme::apply(&app)` で `QApplication` に1回入れる（単体テストでは `setRole()` が `ensureApplied()` で自動で入れる）
- **QPushButton / QToolButton 両対応**: ボタンの役割はどちらのセレクタにも書く
- **全状態カバー**: normal / hover / pressed / focus / disabled を定義し、切り替えのあるボタンは checked も定義する
- **役割の付け替え**: `setRole()` は同じ役割なら何もせず、表示済みの部品なら unpolish・polish で見た目を付け直す。`Role::None` で役割を外す

## ボタンの役割一覧

### PrimaryAction（`primary`）— 主操作（青）

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | `#1976d2` | `#ffffff` | `#1565c0` |
| Hover | `#1e88e5` | — | — |
| Pressed | `#1565c0` | — | — |
| Focus | — | — | `#0d47a1` |
| Disabled | `#b0bec5` | `#eceff1` | `#90a4ae` |

`padding: 5px 12px`。**用途**: 開始・適用・登録・選択などの主操作（検討タブの開始/中止、コメントの更新、棋譜解析・詰み探索・詰将棋生成の開始、棋譜の貼り付けの取り込み、局面集の選択、エンジン登録、P2P対局の招待など）。ダイアログの決定ボタン（`QDialogButtonBox` の `AcceptRole`）は `DialogUtils::standardizeDialog()` がこの役割にする

### SecondaryAction（`secondary`）— 補助操作（淡いグレー）

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | `#f7f8fa` | `#344351` | `#cbd3dc` |
| Hover | `#edf2f7` | — | — |
| Pressed | `#dce7f1` | — | — |
| Focus | — | — | `#52799c` |
| Disabled | `#f3f4f5` | `#919ba5` | `#e0e5eb` |

`padding: 5px 12px`。**用途**: 閉じる・キャンセル・設定・先後入れ替え・対局開始ダイアログの「設定のみ保存」などの補助操作、読み筋盤・局面集の盤の操作（`BoardViewerWidget` の拡大/縮小・回転・局面送り）。ダイアログの中の役割のないボタンは `DialogUtils::standardizeDialog()` がこの役割にする

### DangerAction（`danger`）— 中止・注意（ライトオレンジ）

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | `#fff3e0` | `#4e342e` | `#ffcc80` |
| Hover | `#ffe0b2` | — | — |
| Pressed / Checked | `#ffcc80` | — | — |
| Focus | — | — | `#e65100` |
| Disabled | `#f5f5f5` | `#9e9e9e` | `#e0e0e0` |

`padding: 4px 12px`。**用途**: 棋譜解析の中止（`KifuAnalysisControlBar`）、通信対局の待機のキャンセル（`CsaWaitingDialog`）、詰将棋生成の停止、P2P対局の退出（`P2pGamePanel`）

### PanelTool 系 — ドック・パネルの補助ツール（淡いグレー）

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | `#f7f8fa` | `#46515c` | `#d8dee5` |
| Hover | `#edf2f7` | — | — |
| Pressed | `#dce7f1` | — | — |
| Checked | `#e7f0f8` | `#243b53` | `#52799c` |
| Focus | — | — | `#52799c` |
| Disabled | `#f3f4f5` | `#a6aeb6` | `#e6eaee` |

色は共通で、余白だけが違う。

| 役割 | プロパティ値 | 余白 | 用途 |
|------|--------------|------|------|
| `PanelTool` | `panelTool` | `0px` | A-/A+（`FontSizeControl`）、パネルの小さなボタン（`PanelButton::setup()` の既定。局面送りの `StepButtons`、元に戻す〜貼り付けの `EditActions` など） |
| `PanelToolBar` | `panelToolBar` | `0px` | ツールバーの入れ物に付け、中のボタンすべてに同じ見た目を付ける（通信ログの `LogPanel`） |
| `PanelToolPadded` | `panelToolPadded` | `3px 8px` | 文字付きの補助ボタン（定跡ウィンドウのファイル操作、検討タブの「エンジン設定」） |
| `PanelToolCompact` | `panelToolCompact` | `4px 6px` | 文字付きの小さな補助ボタン（定跡ウィンドウ） |
| `PanelToolMenu` | `panelToolMenu` | `3px 8px` | メニューの矢印を出さない文字付きの補助ボタン（定跡ウィンドウの「マージ」） |
| `CollapsibleToggle` | `collapsibleToggle` | `10px 14px`（左寄せ・太字） | 折りたたみグループの見出し（`CollapsibleGroupBox`） |

A-/A+ の見た目・大きさはパネル・ダイアログで決めず、`FontSizeControl` と `PanelButton` が決める。

### OptionToggle（`optionToggle`）— オン/オフの切り替え（青）

| 状態 | 背景 | 文字色 | ボーダー |
|------|------|--------|----------|
| Normal | グラデーション `#f8fbfe`〜`#e8f2fc` | `#1a5276` | `#a8c8e8` |
| Hover | グラデーション `#e8f2fc`〜`#d4e9f7` | — | — |
| Checked | グラデーション `#4a9eff`〜`#2d7dd2` | `#ffffff`（太字） | なし |
| Focus | — | — | `#52799c` |

**用途**: エンジン設定ダイアログのチェック型オプションのオン/オフ（`EngineSettingsOptionHandler`）

### MenuMain（`menuMain`）— メニューウィンドウのボタン

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | `#fafbfd` | `#344351` | `#d5dde5`（角丸 6px） |
| Hover | `#eef4f9` | — | `#9bb5cb` |
| Pressed | `#e0ebf4` | — | — |
| Checked | `#e0edf7` | — | `#6b92b5` |
| Focus | — | — | `#6b92b5` |
| Disabled | `#f4f6f8` | `#929eaa` | `#e2e7ec` |

**用途**: メニューウィンドウ（`MenuWindow`）の各ボタン（`MenuButtonWidget` のメインボタン）。ボタンの中の文字は `MenuText`（無効時 `#929eaa`）、チェックの印は `MenuChecked`（`#245d87` の太字）

### MenuAdd（`menuAdd`）— 追加（緑丸）

| 状態 | 背景色 | 文字色 |
|------|--------|--------|
| Normal | `#4caf50` | `#ffffff` |
| Hover | `#43a047` | — |
| Disabled | `#c8e6c9` | `#a5d6a7` |

**用途**: メニューウィンドウのカスタマイズの「+」ボタン

### MenuRemove（`menuRemove`）— 削除（赤丸）

| 状態 | 背景色 | 文字色 |
|------|--------|--------|
| Normal | `#f44336` | `#ffffff` |
| Hover | `#e53935` | — |
| Disabled | `#ffcdd2` | `#ef9a9a` |

**用途**: メニューウィンドウのカスタマイズの「×」ボタン

### ChoiceChip（`choiceChip`）— 値をまとめて入れる丸いボタン（白）

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | `palette(base)` | `#344351` | `#cbd3dc` |
| Hover | `#eef4f9` | — | `#9bb5cb` |
| Pressed | `#dce7f1` | — | — |
| Focus | — | — | `#52799c` |
| Disabled | `#f3f4f5` | `#919ba5` | `#e0e5eb` |

角丸 14px・`padding: 3px 12px`。**用途**: 対局開始ダイアログの持ち時間の「よく使う設定」（`TimeControlPanel`）

### LinkAction（`linkAction`）— 目立たせない補助操作（枠のない青い文字）

| 状態 | 背景色 | 文字色 | ボーダー |
|------|--------|--------|----------|
| Normal | 透明 | `#0066cc` | 透明 |
| Hover | `#edf2f7` | — | — |
| Pressed | `#dce7f1` | — | — |
| Focus | — | — | `#52799c` |
| Disabled | — | `#919ba5` | — |

`padding: 5px 8px`。**用途**: 対局開始ダイアログの「初期設定に戻す」（欄を戻すだけで、保存は「対局開始」か「設定のみ保存」）

## ラベルの役割

ラベル（`QLabel`）にも同じ仕組みで役割を付ける。

| 役割 | プロパティ値 | 見た目 |
|------|--------------|--------|
| `InfoBanner` | `infoBanner` | 背景 `#e7f0f8`・文字 `#243b53`・角丸 4px・`padding: 10px`（ダイアログの中の案内。棋譜解析・詰み探索のダイアログ、対局開始ダイアログの「この条件で始めます」） |
| `MutedText` | `muted` | `#596773`（補助・説明） |
| `BoldText` | `bold` | 太字 |
| `AccentText` / `AccentBoldText` | `accent` / `accentBold` | `#0066cc`（強調。太字あり） |
| `WarningText` / `WarningBoldText` | `warning` / `warningBold` | `#cc6600`（注意。未保存など） |
| `SuccessBoldText` | `successBold` | `#1b7a3d` の太字（正常・読み込み済み） |
| `ErrorText` / `ErrorBoldText` | `error` / `errorBold` | `#b71c1c`（エラー。コメント欄の「修正中」など） |
| `MenuText` / `MenuChecked` | `menuText` / `menuChecked` | メニューウィンドウのボタンの文字とチェックの印 |
| `HumanPill` / `EnginePill` | `humanPill` / `enginePill` | 角丸 8px・`padding: 1px 8px` の札。人間は背景 `#e7f0f8`・文字 `#245d87`、エンジンは背景 `#fff3e0`・文字 `#4e342e`（対局開始ダイアログの対局者のカード） |

## QDialogButtonBox の既定のスタイル

全体のスタイルシートは、役割を付けていない `QDialogButtonBox` のボタンにも見た目を付ける:

- **通常ボタン**: `SecondaryAction` と同じ色
- **デフォルトボタン** (`:default`): `PrimaryAction` と同じ色

さらに `DialogUtils::standardizeDialog()`（`AppDialog` と `DialogFontScale::install()` が呼ぶ。メッセージボックスには呼ばない）が、ダイアログの役割のないボタンを `SecondaryAction` に、`QDialogButtonBox` の `AcceptRole` のボタンを `PrimaryAction` にする。

## 表の中のボタンと表の配色

定跡ウィンドウの表の「着手」「編集」「削除」、読み筋の表（思考の表・棋譜解析の結果の表）の「盤面」、定跡に登録するダイアログの「登録」、詰将棋生成の結果の表の盤の列は、ボタンの部品を置かずに、セルを `TableButtonDelegate`（`src/widgets/tablebuttondelegate.h`）が控えめなボタンとして描く（背景 `#f7f8fa`・枠 `#ccd4dc`。マウスが乗った・選んだ行は表の選択の色 `TableStyles::selectionBackground()`・`selectionAccent()`）。表の見出し・選択の色は `TableStyles`（`src/style/tablestyles.h`）にまとめている。

## 特殊なボタン

### 盤の「編集終了」ボタン

局面編集の間だけ盤面上に出す特殊ボタン（`BoardChromeWidget::setEditExitButtonVisible()`。押すと `editExitRequested`）。役割を使わず、`boardchromewidget.cpp` の `editExitButtonStyleSheet()` で青系のグラデーション（`#2a86de`〜`#1a6fc6`。主操作と同じ系統）と影を付ける。

### 駒箱の先後切り替え

局面編集の駒箱の「先手」「後手」（`pieceBoxBlackButton`・`pieceBoxWhiteButton`）は、盤の見た目に合わせてパレットの色（`palette(button)`・選んだ側は `palette(highlight)`）で描く。

### 役割を使わないその他のボタン

棋譜欄の分岐候補欄の開閉（`RecordPane` の `m_branchToggle`）、定跡ウィンドウの「定跡を外れた手」の表示（`m_deviationButton`）は、表の見出しや文字のリンクに合わせた見た目のため、その部品だけのスタイルシートを持つ。

## 使用方法

```cpp
#include "apptheme.h"

// ボタンに役割を付ける（表示した後に替えてもよい。枠の幅と、A-/A+ で替えた文字の大きさはそのまま）
AppTheme::setRole(myButton, AppTheme::Role::PrimaryAction);

// パネルの小さなボタンは PanelButton で整える（役割は PanelTool）
PanelButton::setup(toolButton);

// ローカルにスタイル文字列を定義しないこと（非推奨）
// myButton->setStyleSheet(QStringLiteral("QPushButton { background-color: #1976d2; ... }"));
```

色を変えるときは `AppTheme::Colors` のトークンを直し、役割を足すときは `AppTheme::Role` と `apptheme.cpp` の `kRoleTable`・スタイルシートに1つずつ足す。

## 配色の視覚的サマリー

```
青           (#1976d2)  → 主操作（開始/適用/登録/選択）、ダイアログの決定
淡いグレー   (#f7f8fa)  → 補助操作（閉じる/キャンセル/設定）、パネルの補助ツール（A-/A+・局面送り）
淡い青       (#e7f0f8)  → パネルの補助ツールの選択中、案内バナー、表の選択
ライトオレンジ (#fff3e0) → 中止/キャンセル/既定に戻す
青グラデーション         → エンジン設定のオン（optionToggle）、盤の「編集終了」
緑・赤の丸   (#4caf50 / #f44336) → メニューのカスタマイズの「+」「×」
```
