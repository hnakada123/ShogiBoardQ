# 駒画像の外出し・カスタム駒パック公開仕様・アプリ内駒制作機能の設計

本ドキュメントは、ShogiBoardQ における駒画像のバイナリ外出し、外部画像ツールで制作できる公開カスタム駒パック仕様（v1）、およびアプリ内でオリジナル駒を制作する機能の設計仕様と段階的実装計画を定める。

---

## 1. 背景と設計方針

### 1.1 課題
- 駒セット（40種類 × 30枚 = 1,200個の SVG、生データ約 22.5 MiB）をすべて `resources/shogiboardq.qrc` に埋め込んでいたため、実行ファイル（`ShogiBoardQ` / `shogiboardq-cli` / テスト）が肥大化し、ビルド時の中間生成（126 MB の `qrc_shogiboardq.cpp`）やコンパイル負荷が大きくなっていた。
- 今後、公式の駒バリエーションやユーザー自作の駒を追加する際、バイナリサイズを膨らませずに柔軟に拡張できる基盤が必要である。

### 1.2 基本方針
1. **スコープの集中**: まずは「駒」に集中して外出し・カスタム対応を設計・実装する。将棋盤・背景・駒台・対局者情報は現在プログラム描画（画像 0 バイト）であり、将来テクスチャ画像等が必要になった際に同じ外部アセット基盤を横展開する。
2. **共通フォーマットの統一**: 「公開するカスタム駒パック仕様（v1）」を単一の土台とし、同梱駒の外出し・外部ツール制作駒の読み込み・アプリ内駒制作機能のすべてを同じ読み込み基盤で扱う。
3. **安全なフォールバック**: 標準の駒（`standard`、`wood_straight`、約 364 KB）のみバイナリ内リソース（`: /pieces/`）に残し、外部フォルダ欠損時や破損時でも必ず起動・描画できるようにする。
4. **追加依存なし**: ZIP ライブラリ等の外部依存は増やさず、フォルダ単位での取り込み・書き出し・管理とする。

---

## 2. 駒ソースの3層アーキテクチャ

| 層 | 役割 | 配置場所 | ID 形式 | 権限 |
|---|---|---|---|---|
| 1. 内蔵（`.qrc`） | 標準の駒（フォールバック正本） | `:/pieces/` | `standard` | 読取専用 |
| 2. 同梱外部フォルダ | 公式追加 39 種類のバリエーション | アプリ配布物内の `pieces/<id>/` | `<id>`（例: `torafu_light`） | 読取専用 |
| 3. ユーザー自作フォルダ | 外部制作・アプリ内制作のカスタム駒 | `AppPaths::dataDirectory()/pieces/<pack_id>/` | `custom:<pack_id>` | 読書き可 |

- ユーザー自作駒に `custom:` プレフィックスを付けることで、将来公式の駒 ID が増えても衝突しない。
- `AppearanceSettings::migrateLegacy()` では、公式の廃止済み ID のみを `standard` へ移行し、有効なカスタム駒 ID は維持する。

### 2.1 同梱外部フォルダ（層2）の探索順

`ExecutableDirectory::path()` を `<exeDir>` とし、以下の順で最初に存在するディレクトリを採用する（先頭の既存ディレクトリを優先）：

1. `<exeDir>/../Resources/pieces`（macOS `.app` バンドル。`Contents/MacOS/` への非コード配置を避け `codesign` と両立する）
2. `<exeDir>/pieces`（開発ビルドの `build/pieces`、Windows 配布 ZIP / インストーラ、`shogiboardq-cli`）
3. `<exeDir>/../share/shogiboardq/pieces`（Linux AppImage の `AppDir/usr/share/shogiboardq/pieces`、標準の `cmake --install`）
4. `<exeDir>/../../share/shogiboardq/pieces`（Arch Linux / Ubuntu `.deb` パッケージ：バイナリは `/usr/lib/shogiboardq/`、共有データは `/usr/share/shogiboardq/pieces/`）
5. （テストビルド `SHOGIBOARDQ_TESTING` のみ）`<exeDir>/../pieces`（`build/tests/` から `build/pieces/` を参照）

※単体テスト向けに、探索結果を差し替える明示 API（`PieceStyleCatalog::setBundledPiecesDirectoryOverride()`）を提供する。

- 同梱フォルダが見つからない、または特定の同梱駒フォルダが欠損している場合、存在する同梱駒と `standard` のみをカタログ上有効とし、欠損している駒セットが設定されていた場合は描画時に `standard` へフォールバックする。

---

## 3. 公開カスタム駒パック仕様（v1）

外部の画像作成ツール（Inkscape・Illustrator・GIMP・Photoshop・画像生成ツール等）で作成した駒セットを、そのまま ShogiBoardQ で読み込んで利用できる公開仕様を以下のように定める。

### 3.1 パック構造
- 1 駒セット = 1 フォルダ（フォルダ名を既定の `<pack_id>` とする。英数字・`-`・`_` 等、安全なファイル名文字に正規化）。
- パックの受け渡し・管理はフォルダ単位で行う（「フォルダを取り込む」「駒フォルダを開く」「フォルダへ書き出す」）。

### 3.2 駒識別子（15種）
| 識別子 | 駒 | 必須/任意 |
|---|---|---|
| `ou` | 王将 | 必須 |
| `gyoku` | 玉将 | 任意（省略時は `ou` で自動代用） |
| `hi` | 飛車 | 必須 |
| `kaku` | 角行 | 必須 |
| `kin` | 金将 | 必須 |
| `gin` | 銀将 | 必須 |
| `kei` | 桂馬 | 必須 |
| `kyou` | 香車 | 必須 |
| `fu` | 歩兵 | 必須 |
| `ryuu` | 龍王 | 必須 |
| `uma` | 龍馬 | 必須 |
| `narigin` | 成銀（全） | 必須 |
| `narikei` | 成桂（圭） | 必須 |
| `narikyou` | 成香（杏） | 必須 |
| `to` | と金 | 必須 |

### 3.3 ファイル名規則と先手・後手の扱い
- **対応拡張子と優先順**: `.svg`（推奨） > `.png`（透過 PNG） > `.webp`
- **推奨命名（公開仕様の標準）**:
  - **簡易モード（14〜15枚）**: 先手向きのみ配置する。
    - `<piece>.<ext>`（例: `ou.png`, `fu.svg`）または `sente_<piece>.<ext>`
    - 後手用画像が無い場合、ShogiBoardQ が描画時に先手用画像を自動で **180° 回転**して使用する。
  - **完全モード（30枚）**: 先手・後手を個別に配置する（光源・グラデーションの向きを上下統一したい場合）。
    - `sente_<piece>.<ext>` / `gote_<piece>.<ext>`
- **互換命名**:
  - 既存同梱駒の命名（`Sente_<piece>45.svg` / `Gote_<piece>45.svg`）も同一ローダーで解決する。
- **解決優先順**:
  - 先手表示時: `sente_<piece>` → `Sente_<piece>45` → `<piece>`（それぞれ `.svg` → `.png` → `.webp`）
  - 後手表示時: `gote_<piece>` → `Gote_<piece>45` → （無ければ先手表示の解決結果を 180° 回転）
  - `gyoku` が上記で見つからない場合は `ou` の解決結果へフォールバックする。

### 3.4 キャンバス・描画ガイドライン
- **正方形（1:1）**、背景透過。
- **ラスター推奨解像度**: 360×360 px〜512×512 px（最大升目 150px・駒 112%・HiDPI 2x 環境でも鮮明かつ高速）。
- **影の扱い**: 駒画像自体にドロップシャドウを描き込まないことを推奨する（[PiecePainter](../../src/views/render/piecepainter.cpp) が透過輪郭から共通の影を自動生成するため）。
- **寸法バランス**: 王＞飛角＞金銀＞桂＞香＞歩の比率を保ちやすいよう、標準五角形のガイドライン入りテンプレート（SVG / PNG）をアプリから書き出せるようにする。

### 3.5 `manifest.json`（任意）
フォルダ直下に `manifest.json` が無い場合はフォルダ名を表示名として扱う。存在する場合は UTF-8 JSON として以下を読み込む：

```json
{
  "schemaVersion": 1,
  "name": "自作の楷書二字駒",
  "author": "制作者名",
  "license": "CC-BY-4.0",
  "description": "駒セットの説明（任意）",
  "generator": {
    "version": 1
  }
}
```

- `name`, `author`, `license`, `description` は外観ダイアログのツールチップ・選択中サマリーに表示する。
- `generator` オブジェクトが含まれる場合は「アプリ内制作の駒」とみなし、駒制作ダイアログでの再編集・複製に対応する。外部制作の駒（`generator` なし）はメタデータ編集・書き出し・削除のみを提供する。

### 3.6 検証ルールとセキュリティ制約
外部制作ファイルを受け入れるため、[boundedfile.h](../../src/common/boundedfile.h) と同じ方針で以下のガードを適用する：

- **有効パック判定**: 必須 14 種すべてが有効な画像として解決できるパックのみ一覧に表示する。取り込み時・再読み込み時に不足駒や不正ファイルがある場合は、問題箇所の一覧をユーザーへ通知する。
- **選択中パック欠損時**: 既に選択中のカスタム駒が外部から手動削除・破損された場合は、描画時に `standard` へ安全にフォールバックする。
- **パストラバーサル禁止**: ID・フォルダ名に `/`, `\`, `..`, NUL 文字・制御文字を許可しない。解決後の `canonicalFilePath()` が必ず許可ベースディレクトリ配下にあることを検証する。
- **シンボリックリンク・特殊ファイルの拒否**: フォルダおよび各画像・`manifest.json` は通常ファイル／通常ディレクトリのみを許可する。
- **サイズ・解像度上限**:
  - 画像 1 ファイル上限: **2 MiB**
  - `manifest.json` 上限: **64 KiB**
  - パック総容量上限: **32 MiB**
  - ラスター画像解像度上限: **2048×2048 px**
  - アプリ内制作時の外部フォントファイル上限: **32 MiB**
- **CLI 検証支援**: 外部制作者向けに `shogiboardq-cli validate-pieces <directory>` を提供し、不足駒・命名・上限超過・描画可否を機械可読かつ人間可読に検証できるようにする。

---

## 4. アプリ内「駒制作機能」仕様（Phase 3）

### 4.1 UI 導線と管理操作
- **起点**: 外観ダイアログ（[BoardAppearanceDialog](../../src/dialogs/settings/boardappearancedialog.h)）の「駒」タブ。
- **分類**: `PieceStyleCatalog::Family::Custom`（「カスタム」）を追加。
- **操作**: 「駒」タブ内に以下を集約する：
  - 「駒を制作…」→ 専用の「駒を制作」ダイアログを開く
  - 「フォルダを取り込む…」→ 検証してユーザーデータ配下へコピー
  - 選択中のカスタム駒に対する操作：
    - アプリ内制作駒（`generator` レシピあり）：編集（制作ダイアログで再編集）・複製・書き出し・削除
    - 外部制作駒（レシピなし）：情報編集（名前・作者・ライセンス・説明）・書き出し・削除
  - その他：「駒フォルダを開く」「再読み込み」「制作テンプレートを書き出す…」

### 4.2 フォント・文字表記（1文字／2文字駒）
- **フォント指定**:
  - OS インストール済みフォントの選択（ウェイト指定可）
  - `.ttf` / `.otf` / `.ttc` フォントファイルの直接指定（`QRawFont` 経由でインストール不要で使用可能）
  - 選択したフォントに欠けている文字（未収録グリフ）がある場合は該当駒を明示して警告する。
- **文字表記プリセット**:
  - 1文字駒（標準：王/玉・飛・角・金・銀・桂・香・歩、成駒：と・杏・圭・全・馬・龍／竜）
  - 2文字駒（新字体：王将/玉将・飛車・角行・金将・銀将・桂馬・香車・歩兵、成駒：と金/と・成香/杏・成桂/圭・成銀/全・龍馬/馬・龍王/龍）
  - 2文字駒（旧字体：王將/玉將・金將・銀將・步兵 等）
- **個別編集とレイアウト微調整**:
  - 15 駒すべての文字を個別に編集可能（1〜2 文字、アルファベット等も可）。
  - 文字サイズ倍率、縦横比、2 文字縦書き時の文字間隔・上下位置をスライダーで微調整可能。

### 4.3 駒面デザイン
- 外形は標準の駒と同じ五角形・駒種別の大小比率をベースにする。
- カスタマイズ項目：
  - 駒面の塗り（単色／上下グラデーション）
  - 縁の色・太さ
  - 木目パターン（なし・糸柾 `straight`・虎斑 `tiger`・絹 `silk`・流れ `flow`・杢 `curl`）＋木目色・濃さ
  - 既存 20 種の木肌バリエーション（[variants.json](../../resources/images/pieces/variants.json)）をワンクリックで読み込める木肌プリセット
  - 通常駒の文字色・成駒の文字色（黒字の成駒も作成可能）

### 4.4 プレビューと出力
- 既存の [BoardAppearancePreview](../../src/dialogs/settings/boardappearancepreview.h) を用いて初期局面・成駒/持駒見本上でリアルタイム確認する。
- **出力形式**: [scripts/generate_pieces.cpp](../../scripts/generate_pieces.cpp) と同様に `QRawFont::pathForGlyph()` で文字をベクターパス化した **SVG（先手・後手計 30 枚、`sente_<piece>.svg` / `gote_<piece>.svg`、光源の向きを上下統一）** と、再編集用レシピを含む **`manifest.json`** を `AppPaths::dataDirectory()/pieces/<pack_id>/` に保存する。
- 保存・書き出し時に「他者へ配布する場合は、使用したフォントのライセンス条件を確認してください」の注意文を表示する。

---

## 5. 段階的実装計画

### Phase 1: 仕様書作成 ＋ 既存 39 種のフォルダ外出し基盤
- 本仕様書の策定（[docs/dev/README.md](README.md) へ登録）。
- `resources/shogiboardq.qrc` には標準の駒（`wood_straight` → `:/pieces/`）のみ残し、追加 39 種を削除する。
- `PieceStyleCatalog` / `PieceImageProvider` に同梱外部 `pieces/` ディレクトリの自動探索・存在チェック・ファイル読み込み・`standard` フォールバック・キャッシュ制御・セキュリティ検証（パス正規化・シンボリックリンク拒否・サイズ上限）を実装する。
- `CMakeLists.txt` のビルド時コピー（macOS は `Contents/Resources/pieces`、他は `pieces`）および `install(DIRECTORY ...)`（`${CMAKE_INSTALL_DATAROOTDIR}/shogiboardq/pieces`）を追加する。
- 各プラットフォームの配布スクリプトを更新する：
  - `scripts/build-linux.sh`（AppDir の `usr/share/shogiboardq/pieces`）
  - `scripts/build-macos.sh`（`Contents/Resources/pieces` の検証）
  - `scripts/build-windows.ps1`（`deploy/pieces` へのコピー）
  - `packaging/arch/PKGBUILD` / `packaging/ubuntu/build-deb.sh`（配置コメント・確認）
- 既存テスト（`tst_piece_images`, `tst_gui_functional`, `tst_board_image_renderer` 等）の `:/pieces/<style>/` 直参照をカタログ／プロバイダ経由へ更新し、外部読み込み・欠損時フォールバック・不正パス拒否の単体テストを追加する。

### Phase 2: 外部制作カスタム駒の読み込み・管理機能
- `AppPaths::dataDirectory()/pieces/` の動的スキャン、`custom:<pack_id>` ID 管理、`.svg` / `.png` / `.webp` 対応、簡易モード（`gote` 省略時の自動 180° 回転・`gyoku` 省略時の `ou` 代用）、`manifest.json` 読み込み、パック検証ロジックを実装する。
- 外観ダイアログの「駒」タブに「カスタム」分類と管理操作（取り込み・メタデータ編集・書き出し・削除・フォルダを開く・再読み込み・ガイドテンプレート書き出し）を追加する。
- `shogiboardq-cli validate-pieces <directory>` を追加する。

### Phase 3: アプリ内「駒制作ダイアログ」
- `scripts/generate_pieces.cpp` と `scripts/generate_piece_variants.py` のロジックを C++ コアサービス（`PieceSetGenerator`）として `src/style/` に統合する。
- フォント選択（OS / ファイル指定）・1文字/2文字/個別編集・レイアウト微調整・木目/配色・リアルタイムプレビュー・パス化 SVG 出力・再編集ダイアログを実装する。

### Phase 4: 公開ガイド・制作ドキュメント整備
- `docs/guide/`（日本語・英語・簡体字・繁体字の 4 言語）にカスタム駒パック公開仕様・外部ツール制作ガイド・テンプレート利用手順・CLI 検証手順・アプリ内駒制作ガイドを追加する（[docs/guide/custom-pieces.html](../guide/custom-pieces.html)）。
- （任意・別タスク）配布アーカイブ全体の容量削減が必要になった場合、チェス風駒の PNG 重複排除等を検討する。
