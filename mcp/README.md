# shogiboardq-mcp

ShogiBoardQ の機能を [Model Context Protocol (MCP)](https://modelcontextprotocol.io/) 経由で AI クライアント
（Claude Desktop / Claude Code / Cursor / VS Code / Gemini CLI / Codex CLI など）から使うためのサーバーです。
既定のトランスポートは stdio で、`python -m shogiboardq_mcp` で起動します。
`--transport streamable-http` を指定すると、localhost 限定・Bearer トークン必須の Streamable HTTP サーバーとしても起動できます。

設計の詳細は [docs/dev/mcp-server.md](../docs/dev/mcp-server.md)、利用手順は
[docs/guide/mcp-server.html](../docs/guide/mcp-server.html) を参照してください。

## 必要なもの

- Python 3.10 以上と `mcp` パッケージ 2.2 以上 3.0 未満（`pip install "mcp>=2.2,<3"`、または `pip install -e mcp` でこのパッケージごと）。
  SDK 2.2 以降は MCP 仕様の最新版 2026-07-28 と、従来の 2024-11-05〜2025-11-25 の両方で接続できます。
  OS のパッケージ（Arch Linux の `python-mcp` など）が 1.x の場合は、pip で 2.2 以上を入れてください
  （2.2 より前の版で起動すると、必要な版を表示して終了します）
- ビルド済みの ShogiBoardQ（`build/shogiboardq-cli` と `build/ShogiBoardQ`）
- エンジンを使うツールには、ShogiBoardQ の「エンジン設定」で登録した USI エンジン

## 環境変数

| 変数 | 意味 |
|---|---|
| `SHOGIBOARDQ_CLI` | `shogiboardq-cli` のパス。未指定なら `SHOGIBOARDQ_EXECUTABLE` と同じディレクトリ、次に `PATH` を探します |
| `SHOGIBOARDQ_EXECUTABLE` | `ShogiBoardQ` のパス。アプリ操作系ツールで起動中のアプリが無いとき `--automation` 付きで起動します |
| `SHOGIBOARDQ_AUTOMATION_SOCKET` | 自動化ソケットのパス（アプリ側の `--automation-socket` と共通） |
| `SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI` | `1` のとき、画面を操作するツールと画面の内容を読むツール（「ツール一覧」の節に一覧）を許可します。既定は無効。GUI経由のファイル操作にはディレクトリ制限が適用されないため、**任意のコードの実行に等しい権限を与える設定です**（エンジンの登録、USI コンソールの送信、エンジン設定のファイルの置き場所の欄は、この設定でも操作できません） |
| `SHOGIBOARDQ_ALLOWED_DIRS` | 読み書きを許可するディレクトリ（絶対パスを `:` 区切り、Windows は `;`）。既定はホームの下の専用フォルダ `ShogiBoardQ-MCP`（無ければ作ります。ホーム全体には `AppData`・`Library` など設定や資格情報の置き場所があるためです）。その下の `.` で始まるファイル・ディレクトリは使えません（使うときはそのディレクトリ自体を指定します）。空の値や相対パスはエラーにします |
| `SHOGIBOARDQ_ALLOW_IMAGE_OVERWRITE` | `1` のとき `render_board_image` の `overwrite` で既存の画像を置き換えられます。既定では、このサーバーが書いた画像だけを置き換えます（`overwrite` はエージェントが渡す引数で、運用者の許可ではないため） |
| `SHOGIBOARDQ_OUTPUT_DIR` | スクリーンショットなど出力先未指定時のディレクトリ。既定はサーバーごとに一時ディレクトリに作る、自分だけが開けるフォルダ（`shogiboardq-output-*`） |
| `SHOGIBOARDQ_QUIT_APP_ON_EXIT` | `1` のとき、サーバーが起動したアプリをサーバー終了時に閉じ、終了を待ちます。応答しない場合はその子プロセスだけを強制終了します（既定は残す） |
| `SHOGIBOARDQ_MCP_DEBUG` | `1` で詳細ログを標準エラーに出します |
| `SHOGIBOARDQ_MCP_TRANSPORT` | トランスポート（`stdio` または `streamable-http`。既定 `stdio`） |
| `SHOGIBOARDQ_MCP_HTTP_HOST` / `PORT` / `PATH` | Streamable HTTP の待受先（ホストは `127.0.0.1`・`localhost`・`::1` のみ許可。既定 `127.0.0.1:8765/mcp`） |
| `SHOGIBOARDQ_MCP_HTTP_TOKEN` / `TOKEN_FILE` | Streamable HTTP の必須 Bearer トークン（32 文字以上。未設定時は `--generate-token` で一時生成可） |
| `SHOGIBOARDQ_MCP_PAGE_SIZE` | 一覧系（tools・resources・templates・prompts・tasks）のカーソルページネーション件数（既定 100） |
| `SHOGIBOARDQ_MCP_STATE_SECRET` | MRTR の `requestState` 暗号化鍵（32 バイト以上。未指定時はプロセスごとの一時鍵を使用） |

起動中のアプリの接続先（既定のソケット・`automation-endpoint.json`）と1メッセージの上限は、
`shogiboardq-cli environment` がアプリと同じ計算で出す値を使います（環境変数の組ごとに1回だけ実行します）。
そのため、アプリを操作するツールにも `shogiboardq-cli` が見つかる必要があります。

## ツール一覧

アプリを起動しなくても使えるもの（`shogiboardq-cli` 経由）:

| ツール | 内容 |
|---|---|
| `convert_kifu` | 棋譜ファイル／文字列を KIF・KI2・CSA・JKF・USI・USEN・SFEN 列に変換 |
| `validate_sfen` | SFEN の妥当性、手番、持駒、王手、合法手数 |
| `list_engines` | 登録済み USI エンジン |
| `analyze_position` / `analysis_status` / `analysis_result` | エンジン解析（ジョブ方式、MultiPV 対応） |
| `analyze_kifu` / `kifu_analysis_status` / `kifu_analysis_result` | 棋譜の本譜を連続解析。範囲指定・進捗・手数別評価と読み筋・結果のページ取得・取消に対応 |
| `search_mate` / `mate_status` | `go mate` による詰み探索（ジョブ方式） |
| `generate_tsume` / `tsume_generation_status` / `stop_tsume_generation` | 詰将棋局面の自動生成（ジョブ方式） |
| `verify_tsume` | 余詰検査（unique / multiple / nomate / wrong_length / unknown） |
| `render_board_image` | SFEN から盤面 PNG を生成 |
| `get_move_effects` | 合法な 1 手の駒の利き増減・攻守・浮き駒・両取り・角道・飛車先受け例を取得（エンジン不要） |
| `inspect_position` | 局面と任意手順の合法性を検証し、盤上駒一覧・9段見取り図・持ち駒・合法手一覧を取得（エンジン不要） |
| `explain_move` | 指定手の盤面効果・注目点・取った駒集計・解説を取得（`include_engine_reply=true` で Shidare の応手補完可） |
| `compare_moves` | 自分の手と候補手を比較（評価値差・反撃筋・守りの違い） |
| `get_coaching_hint` | 段階ヒント（`level: 1..3`）を未開示情報を含めずに取得 |
| `list_jobs` / `cancel_job` | ジョブの一覧と取消 |

起動中のアプリ（`ShogiBoardQ --automation`）を操作するもの:

| ツール | 内容 |
|---|---|
| `get_app_state` | UI 状態・現在手数・棋譜ファイル・未保存・開いているダイアログ。CSAは接続状態・手番・サーバー確認済みの残時間も取得 |
| `get_coaching_context` | 開いている指導対局ダイアログの局面・開示済みヒントまたは解説根拠を取得（制限モードでも利用可） |
| `get_position` / `set_position` | 現在局面の取得と設定 |
| `load_kifu` / `save_kifu` / `get_kifu` / `goto_ply` | 棋譜の読み込み・保存・取得・手数移動 |
| `list_actions` / `trigger_action` | メニュー動作の一覧と実行（許可リスト方式） |
| `click_board_square` | 盤面・駒台・駒箱（局面編集中）のクリック。回転・盤サイズに追従し、通常のマウス入力として処理 |
| `show_dock` | 検討・思考などのドックを表示し、タブ化されている場合も前面へ移動 |
| `list_docks` / `configure_dock` | 全ドックの状態確認、切り離し、四方向への再配置、タブ化、表示・非表示、タイトルバーのドラッグ |
| `click_widget` / `set_widget_value` / `click_table_cell` | 名前またはselectorで部品を指定。ボタン、コンボ・数値・スライダー・チェック・リスト・色・テキスト、棋譜・読み筋表の操作 |
| `list_menu_actions` / `select_menu_action` | 定跡・局面集の履歴、マージ、保存済みレイアウトのメニューを取得・実行 |
| `menu_favorites` | お気に入りの取得・登録・解除・並べ替えと保存 |
| `click_branch_node` | 分岐ツリーのノードへ移動 |
| `edit_table_cell` | 対局情報などの編集可能なセルを通常の入力欄から編集。`commit=false` で入力中の状態も検証可能 |
| `get_clipboard` | コピーされたテキスト・画像の有無・画像サイズを取得（テキストの上限指定可） |
| `click_dialog_button` | ダイアログのボタン操作。問題選択、成り選択、再生・復帰など |
| `capture_screenshot` | メインウィンドウ／ダイアログのスクリーンショット |
| `list_dialogs` / `get_widget_text` | 開いているダイアログ、テキスト・テーブル・盤面内容とウィジェット座標 |

操作するウィンドウ・ダイアログは、どのツールも `target`（objectName・selector・タイトルの一部）で指定します。
`click_dialog_button` と `close_dialog` では必須で、ほかのツールでは省略するとメインウィンドウ（`main`）を指します。

リソース: `shogiboardq://position/current`（SFEN）、`shogiboardq://kifu/current`（KIF）、`shogiboardq://engines`（JSON）、`shogiboardq://coaching/current`（指導対局の現在文脈 JSON）。

リソーステンプレート（RFC 6570）: `shogiboardq://kifu/current/{format}`、`shogiboardq://jobs/{job_id}`、`shogiboardq://engines/{name}`、`shogiboardq://tools/{name}/schema`。

プロンプト: `analyze_position_guide`、`review_game_record`、`solve_or_verify_tsume`、`convert_and_summarize_kifu`、`coach_position`（`completion/complete` による引数補完に対応）。

その他 MCP 2026-07-28 機能:
- **Subscriptions**: 2026-07-28 の `subscriptions/listen` と従来の `resources/subscribe` / `unsubscribe`（局面・棋譜・ジョブ状態の変化を通知）。
- **MRTR（Multi Round-Trip Requests）**: `elicitation` 対応クライアントに対し、`convert_kifu` の既存ファイル上書き確認、`set_position` / `load_kifu` の未保存変更破棄確認、`prompts/get` の必須引数補完を `InputRequiredResult`（AES-256-GCM 保護済み `requestState`）で実施。
- **Tasks 公式拡張（`io.modelcontextprotocol/tasks`）**: 拡張を宣言した 2026-07-28 クライアントからのタスク実行（`resultType: "task"`）と `tasks/get`・`tasks/result`・`tasks/list`・`tasks/cancel`・`tasks/update` に対応。
- **Streamable HTTP（localhost 限定）**: `SHOGIBOARDQ_MCP_HTTP_TOKEN="$(python3 -c 'import secrets; print(secrets.token_urlsafe(32))')" python3 -m shogiboardq_mcp --transport streamable-http --host 127.0.0.1 --port 8765` で起動（Bearer 認証・DNS rebinding 保護・RFC 9728 Protected Resource Metadata 有効）。

詰将棋対局では `click_board_square(target="tsumePlayDialog", file=3, rank=3)`、
続けて `file=5, rank=3` と指定すると３三から５三へクリックします。座標は盤の回転に依存しません。
成り選択は主画面と同じ確認ダイアログ（`PromoteDialog`）で、`click_dialog_button(target="PromoteDialog", text="成る")`
（成らないときは `text="成らない"`）で回答します。
駒台は先手が `file=10`・`rank=1..8`（歩・香・桂・銀・金・角・飛・玉）、
後手が `file=11`・`rank=9..2`（同順）です。局面編集中は駒箱も `file=12`（先手の駒台と同じ並び）で押せます。
段と駒の対応は `click_board_square` の `file` の説明にもあります。`button="right"` は選択を取り消します。
ボタンは `widget`（objectName）か `text`（表示文字列の完全一致）で指定し、
同名の問題カードは `index`（0始まり）で選択できます。
非表示・無効な対象や、別のモーダルダイアログに遮られた対象は操作しません。
UIを操作するツール（`click_board_square`・`click_dialog_button`・`close_dialog`・`trigger_action`・`show_dock`・
`configure_dock`・`click_widget`・`set_widget_value`・`click_table_cell`・`edit_table_cell`・`select_menu_action`・
`click_branch_node`）は、アプリが操作を実行するまで最大3秒待ってから返ります。受け付けた後に対象が隠れた・無効になった・
別のダイアログに遮られたなど、実行時に操作できなかった場合はエラーを返します。結果の `state` は `done`（実行済み）、
`running`（操作で開いたモーダルダイアログがまだ開いている）、`pending`（待つ間に実行されなかった）です。
着手の成否や探索完了は `get_widget_text` などで確認してください。

CSA待機画面の「通信ログ」を開いた後、次の操作でコマンドを送信できます。
`submit=true` は単一行のテキスト入力欄だけに対応し、通常の Enter キー入力として処理します。
画面を操作するツール（`trigger_action`、`click_board_square`、`click_widget`、`set_widget_value`、
`click_table_cell`、`edit_table_cell`、`click_dialog_button`、`click_branch_node`、`select_menu_action`、
`menu_favorites`、`show_dock`、`configure_dock`、`close_dialog`）と、画面の内容を読むツール（`list_actions`、
`list_dialogs`、`list_docks`、`list_menu_actions`、`get_widget_text`、`capture_screenshot`）、ほかのアプリと共有する
クリップボードを読む `get_clipboard` は、起動環境で
`SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1` を指定した場合だけ使えます。画面の内容を読むツールは、非表示のログや
最近使ったファイルの履歴、開いているダイアログの中身を読めるので、2026.12.07.1 から制限の対象にしました。
制限されているときにアプリに使えるのは `get_app_state`・`get_coaching_context`・`get_position`・`set_position`・`load_kifu`・`save_kifu`・
`get_kifu`・`goto_ply` です。通常の棋譜読み書きは `load_kifu` / `save_kifu` を使ってください。この設定をツール呼び出しで変更することはできません。
CSAパスワードは表示状態に関係なく読み取り時に伏せ字となり、APIから表示を切り替える操作も拒否します。
入力は `set_widget_value` で直接指定でき、応答には値を含めません。利用者が手動でパスワードを表示中は
スクリーンショットを拒否します。

```text
set_widget_value(target="csaWaitingLogWindow", widget="csaCommandInput", value="LOGOUT", submit=true)
```

検討タブは次のように操作できます。値変更・クリックは通常のUIシグナルを通り、
処理を予約して応答します。開始・停止・エンジン切替の完了は `get_widget_text` で確認してください。

```text
show_dock(widget="ConsiderationDock")
set_widget_value(widget="considerationEngine", value="登録したエンジン名")
set_widget_value(widget="considerationMultiPV", value=2)  # 0始まり: 3候補
set_widget_value(widget="considerationUnlimited", value=true)
click_widget(widget="considerationStartStop")
get_widget_text(widget="considerationView")
click_table_cell(widget="considerationView", row=0, column=5)  # 「盤面」列: 読み筋の盤面
```

時間制限を使う場合は開始前に `considerationTimed=true`、`considerationSeconds=秒数` を設定します。
`considerationArrows` は矢印表示、`considerationFontIncrease` / `considerationFontDecrease` は文字サイズです。
`get_widget_text` の盤面データには矢印の移動元・移動先・順位・駒種も含まれます。

ドック配置は次のように検証できます。`list_docks` は閉じたドックも返します。
`hidden` は閉じた状態、`exposed` は実際に表示領域を持つ状態です。
タブの裏にあるパネルは `visible=true` でも `exposed=false` になります。

```text
list_docks()
configure_dock(widget="EvalChartDock", operation="float",
               geometry={"x": 100, "y": 100, "width": 700, "height": 400})
capture_screenshot(target="EvalChartDock")
configure_dock(widget="EvalChartDock", operation="dock", area="bottom")
configure_dock(widget="EvalChartDock", operation="tabify", relative_to="ThinkingDock")
configure_dock(widget="EvalChartDock", operation="hide")
show_dock(widget="EvalChartDock")
trigger_action(name="actionResetDockLayout")
```

`operation="drag", x=..., y=...` はドッキング中の表示されたパネルのタイトルバーから、
画面全体での論理座標へマウスイベントを送ります。OSが描画する浮動ウィンドウのタイトルバーは対象外です。
それ以外の配置操作はQtのドックAPIを使います。移動はドック固定・許可エリアの制約を守り、
モーダルダイアログ表示中は操作しません。ツールは操作の実行を待って返るので、配置の結果は続けて `list_docks` で確認できます。
`actionSaveDockLayout` で保存ダイアログも開けます。

対局情報は `show_dock(widget="GameInfoDock")` で表示し、
`get_widget_text(widget="gameInfoTable")` で行を確認できます。
`edit_table_cell(widget="gameInfoTable", row=1, column=1, text="対局者名")` は0始まりの行・列を編集します
（編集した内容はそのまま棋譜に入ります）。
`gameInfoUndo`、`gameInfoRedo`、`gameInfoCut`、`gameInfoCopy`、`gameInfoPaste`、
`gameInfoAddRow`、`gameInfoRemoveRow`、`gameInfoFontIncrease`、`gameInfoFontDecrease` は `click_widget` で操作できます。
浮動ウィンドウでは `target="GameInfoDock"` を指定します。
`get_widget_text(widget="blackNameLabel")` / `whiteNameLabel` は盤面に表示される対局者名の全文を返します。

## 無名の部品・メニュー・棋譜全体解析

`get_widget_text` と `list_dialogs` が返す `selector` を `widget` / `target` に指定すると、
名前のないボタンや入力欄も操作できます。同名の部品が複数ある場合も selector を使ってください。
ダイアログ再生成・再起動後には取り直します。`include_children=true` で指定部品内を列挙できます。

```text
get_widget_text(widget="josekiTable")
list_menu_actions(widget="josekiMergeMenu")
select_menu_action(widget="josekiMergeMenu", path=[0])  # 0始まりの階層インデックス
menu_favorites(actions=["actionStartGame", "actionAnalyzeKifu"])
get_widget_text(widget="branchTreeView")
click_branch_node(widget="branchTreeView", id=取得したノードID)
analyze_kifu(engine="登録したエンジン名", input_path="/absolute/path/game.kif", seconds_per_position=1)
kifu_analysis_status(job_id="返されたID", offset=0, max_positions=100)
kifu_analysis_result(job_id="返されたID", offset=100, max_positions=100)
```

全体解析は本譜の開始局面から終局面まで（`from_ply` / `to_ply` で両端を含む範囲を指定可能）。
`lines` は手番側の評価、`score_cp_black` / `score_mate_black` は先手側の評価です。
`cancel_job` で中断しても、それまでの結果を取得できます。GUIへの結果反映は行いません。

言語は `actionLanguageSystem` / `actionLanguageJapanese` / `actionLanguageEnglish` で、画面の配色は `actionColorSchemeSystem` / `actionColorSchemeLight` / `actionColorSchemeDark` で変更し、どちらも再起動後に反映されます。
名前付きレイアウトは `actionSaveDockLayout` の入力欄を selector で指定して保存し、
`menuSavedLayouts` から復元・削除・起動時指定を操作します。
定跡・コメント・しおり・駒音・配色・エンジン選択などの対応表は
[実装と検証の記録](../docs/dev/reports/mcp-coverage-implementation-2026-09-28.md) を参照してください。

## クライアント設定例

いずれも「`python3 -m shogiboardq_mcp` を stdio で起動し、環境変数で実行ファイルの場所を渡す」だけです。
`PYTHONPATH` は `mcp/` ディレクトリ（このファイルのある場所）を指すか、`pip install -e mcp` でインストールしてください。
`PYTHONSAFEPATH=1` は `python3 -m` が今いるフォルダのコードを先に読み込むのを止めます（Python 3.11 以上。開いたプロジェクトの `shogiboardq_mcp/` などを実行しないためです）。Python 3.10 では効かないので、`pip install -e mcp` で入る `shogiboardq-mcp` コマンドを使ってください。
以下は Linux の例で、`/path/to/ShogiBoardQ` はリポジトリの場所に置き換えます。

### Claude Code

```bash
claude mcp add shogiboardq \
  --env SHOGIBOARDQ_EXECUTABLE=/path/to/ShogiBoardQ/build/ShogiBoardQ \
  --env PYTHONPATH=/path/to/ShogiBoardQ/mcp \
  --env PYTHONSAFEPATH=1 \
  -- python3 -m shogiboardq_mcp
```

### Claude Desktop（`claude_desktop_config.json`）

```json
{
  "mcpServers": {
    "shogiboardq": {
      "command": "python3",
      "args": ["-m", "shogiboardq_mcp"],
      "env": {
        "SHOGIBOARDQ_EXECUTABLE": "/path/to/ShogiBoardQ/build/ShogiBoardQ",
        "PYTHONPATH": "/path/to/ShogiBoardQ/mcp",
        "PYTHONSAFEPATH": "1"
      }
    }
  }
}
```

### Cursor（`.cursor/mcp.json`）

```json
{
  "mcpServers": {
    "shogiboardq": {
      "command": "python3",
      "args": ["-m", "shogiboardq_mcp"],
      "env": {
        "SHOGIBOARDQ_EXECUTABLE": "/path/to/ShogiBoardQ/build/ShogiBoardQ",
        "PYTHONPATH": "/path/to/ShogiBoardQ/mcp",
        "PYTHONSAFEPATH": "1"
      }
    }
  }
}
```

### VS Code（`.vscode/mcp.json`）

```json
{
  "servers": {
    "shogiboardq": {
      "type": "stdio",
      "command": "python3",
      "args": ["-m", "shogiboardq_mcp"],
      "env": {
        "SHOGIBOARDQ_EXECUTABLE": "/path/to/ShogiBoardQ/build/ShogiBoardQ",
        "PYTHONPATH": "/path/to/ShogiBoardQ/mcp",
        "PYTHONSAFEPATH": "1"
      }
    }
  }
}
```

### Gemini CLI

```bash
gemini mcp add -s user \
  -e SHOGIBOARDQ_EXECUTABLE=/path/to/ShogiBoardQ/build/ShogiBoardQ \
  -e PYTHONPATH=/path/to/ShogiBoardQ/mcp \
  -e PYTHONSAFEPATH=1 \
  shogiboardq python3 -m shogiboardq_mcp
```

`~/.gemini/settings.json`（プロジェクトなら `.gemini/settings.json`）に直接書く場合:

```json
{
  "mcpServers": {
    "shogiboardq": {
      "command": "python3",
      "args": ["-m", "shogiboardq_mcp"],
      "env": {
        "SHOGIBOARDQ_EXECUTABLE": "/path/to/ShogiBoardQ/build/ShogiBoardQ",
        "PYTHONPATH": "/path/to/ShogiBoardQ/mcp",
        "PYTHONSAFEPATH": "1"
      }
    }
  }
}
```

### Codex（CLI / アプリ / IDE 拡張）

同じホストで動く Codex クライアントは `~/.codex/config.toml` の MCP 設定を共有します。
まず、`mcp` パッケージをインストールした Python で登録してください。
仮想環境を使う場合は、`python3` をその環境の Python の絶対パスに置き換えます。

```bash
codex mcp add shogiboardq \
  --env SHOGIBOARDQ_EXECUTABLE=/path/to/ShogiBoardQ/build/ShogiBoardQ \
  --env PYTHONPATH=/path/to/ShogiBoardQ/mcp \
  --env PYTHONSAFEPATH=1 \
  -- python3 -m shogiboardq_mcp
```

Linux で GUI の自動起動も使う場合は、登録後に `[mcp_servers.shogiboardq]` へ
下記の `env_vars` を追加してください。Codex からディスプレイ・セッションの環境変数を
引き継ぎます。値を固定しないため、ログインし直した後もそのセッションの値が使われます。
`XDG_CONFIG_HOME` は設定ファイルと起動中アプリの接続先を見つけるために引き継ぎます。

コマンドの代わりに `~/.codex/config.toml` に直接書く場合も、次の設定を使えます
（既に同じテーブルがある場合は追記せず、そのテーブルを編集します）:

```toml
[mcp_servers.shogiboardq]
command = "python3"
args = ["-m", "shogiboardq_mcp"]
startup_timeout_sec = 30
env_vars = ["DISPLAY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "XAUTHORITY", "DBUS_SESSION_BUS_ADDRESS", "XDG_CONFIG_HOME"]

[mcp_servers.shogiboardq.env]
SHOGIBOARDQ_EXECUTABLE = "/path/to/ShogiBoardQ/build/ShogiBoardQ"
PYTHONPATH = "/path/to/ShogiBoardQ/mcp"
PYTHONSAFEPATH = "1"
```

登録を `codex mcp get shogiboardq` で確認した後、Codex を再起動して新しい会話を開始してください。
CLI の `/mcp` で接続を確認し、「ShogiBoardQ の validate_sfen で startpos を検証して」と依頼すると、
平手初期局面の合法手数 `30` が返ります。`codex mcp list` / `get` は登録内容の確認であり、
ツールの実行成功までは確認しません。

画面のない環境でアプリ操作も試す場合は、`[mcp_servers.shogiboardq.env]` に
`QT_QPA_PLATFORM = "offscreen"` を追加できます。この場合、アプリのウィンドウは画面に表示されません。
棋譜変換・局面検証など CLI 経由のツールだけなら、この追加設定は不要です。

設定項目の詳細は [OpenAI 公式の MCP ドキュメント](https://developers.openai.com/codex/mcp) を参照してください。

Windows では `python3` を `python` に、パスを `C:\\Users\\...\\ShogiBoardQ\\build\\ShogiBoardQ.exe` のように置き換えてください（JSON では `\\` でエスケープします）。

## 画面に出さずに使う

MCP サーバーが自動で起動するアプリは、通常は普段の画面に表示され、普段の設定ファイルを読み書きします。
検証などで画面に出したくないときは、OS に合わせて次のどちらかを使います。

### Linux：Xvfb の仮想ディスプレイ

[`scripts/mcp/shogiboardq-mcp-headless.sh`](../scripts/mcp/shogiboardq-mcp-headless.sh) は、Xvfb を起動してから MCP サーバーを起動します。
アプリは仮想ディスプレイ上に普段と同じ見た目で起動し、`capture_screenshot` で画面を確認できます。
設定・キャッシュ・データは専用のフォルダ（既定 `~/.local/state/shogiboardq-mcp-headless`、`SHOGIBOARDQ_HEADLESS_HOME` で変更）を使います。
初回だけ普段の `ShogiBoardQ.ini` をコピーするので、登録済みのエンジンもそのまま使えます。
MCP サーバーが終了するときは、起動したアプリを閉じてから Xvfb を止めます。
Xvfb と xauth（Arch Linux では `xorg-server-xvfb`・`xorg-xauth`、Debian・Ubuntu では `xvfb`・`xauth`）が必要です。
Xvfb には認証の鍵をかけるので、同じマシンの別の利用者は仮想ディスプレイにつなげません。

```bash
claude mcp add shogiboardq-headless \
  --env SHOGIBOARDQ_EXECUTABLE=/path/to/ShogiBoardQ/build/ShogiBoardQ \
  -- /path/to/ShogiBoardQ/scripts/mcp/shogiboardq-mcp-headless.sh
```

普段の画面で使う `shogiboardq` と並べて登録できます。専用の接続先（ソケット）にだけ接続するので、
普段起動しているアプリには接続しません。

### Windows・macOS：offscreen

Windows と macOS には Xvfb がありません。MCP サーバーの環境変数に `QT_QPA_PLATFORM=offscreen` を加えると、
アプリはどの画面にも表示されずに動きます（自動テストもこの方法で動かしています。Linux でも使えます）。
普段の設定を書き換えたくないときは、`SHOGIBOARDQ_CONFIG_HOME`・`SHOGIBOARDQ_DATA_HOME`・`SHOGIBOARDQ_CACHE_HOME` を
専用のフォルダに向けます。普段のアプリを `--automation` 付きで起動している場合は、`SHOGIBOARDQ_AUTOMATION_SOCKET` で
別の接続先を指定してください。画面の見た目は、普段と異なることがあります。

## エラー

ツールが失敗すると `isError: true` の結果に `Error (語): メッセージ` を返します。語は CLI・自動化 API と共通の
エラーの分類（`invalid_argument`・`not_allowed`・`not_found`・`file_exists`・`parse_error`・`unsaved_changes`・
`engine_not_found`・`engine_error` など。一覧は `shogiboardq-cli environment` の `error_kinds`）で、
MCP サーバーだけの失敗には `app_unavailable`・`cli_not_found`・`timeout` などを使います。
分類の表は [docs/dev/mcp-server.md](../docs/dev/mcp-server.md#エラーの分類) を参照してください。

## 安全性

- 自動化 API は `ShogiBoardQ --automation` を付けたときだけ有効で、ソケットは所有者のみアクセスできます。ネットワークには公開しません。
- 専用ツールのファイル引数は最終シンボリックリンク先まで検査します。絶対パスのみ受け付け、`SHOGIBOARDQ_ALLOWED_DIRS`（既定はホームの下の専用フォルダ `ShogiBoardQ-MCP`）の外は拒否します。既存ファイルは `overwrite: true` が無ければ上書きしません。画像は `overwrite: true` でもこのサーバーが書いたものだけを置き換えます。
- 棋譜のコメント・しおり・対局者名などは他人が書いた文字列で、AI エージェントへの指示（プロンプトインジェクション）が混ざることがあります。ツールの結果では `<untrusted-data>` の印で囲みますが、完全には防げません。読み書きの範囲は専用のフォルダに絞り、書き込みのツール（`save_kifu` など）を自動で承認しないでください。
- `.json` は JKF としてだけ読みます（設定や資格情報にも使われる拡張子なので、エラー文に中身を出しません）。
- 許可ディレクトリの下でも、`.` で始まる名前のファイル・ディレクトリ（設定・資格情報・起動スクリプトの置き場所）は読み書きしません。
- 読み書きできるのは棋譜の拡張子（読み込みは `.kif` `.kifu` `.ki2` `.ki2u` `.csa` `.jkf` `.json` `.usi` `.usen` `.sfen`、書き出しは `.json` を除く同じ拡張子）と、盤面画像の `.png` `.jpg` `.jpeg` `.bmp` `.webp` のファイルだけです。一覧は `shogiboardq-cli environment` の `kifu_read_suffixes`・`kifu_write_suffixes`・`image_write_suffixes` です。
- エンジンは ShogiBoardQ に登録済みの名前だけを受け付け、任意の実行ファイルパスは受け付けません。汎用GUI操作を有効にしても、エンジン登録ダイアログの「追加」（選んだ実行ファイルを起動する）は操作できません。
- 画面を操作するツールと画面の内容を読むツール（「ツール一覧」の節）は既定で無効です。有効化するとGUI経由ではファイル制限を保証しません。ローカル自動化ソケットも同一OSユーザーの信頼された操作用であり、MCPのファイル制限とは別です。
- `trigger_action` は汎用GUI操作を有効化した場合も許可リスト方式で、終了・上書き保存・Webサイトを開く動作は実行しません。言語切替と名前付きレイアウト管理には対応しています。

## CSA接続の安全性

CSAは通常のCSA（平文）が既定です。設定画面には、ID・パスワード・対局内容が
暗号化されないことと、他のサービスのパスワードを使い回さないよう注意を表示します。
TLS対応サーバーには「TLS（暗号化）」を選択できます。TLSでは証明書とホスト名を検証し、
接続失敗時も平文へ自動切替しません。
接続方式は設定と接続履歴に保存します。方式の保存がない設定・履歴は通常のCSAになります。

受信行は64 KiB、Game_Summary全体は2 MiBかつ20,000行までとし、超過時は切断します。

## テスト

```bash
cmake -B build -S . -DBUILD_TESTING=ON && cmake --build build
ctest --test-dir build -R tst_mcp_python --output-on-failure
```

`ctest` は `SHOGIBOARDQ_CLI` などの環境変数を自動で渡します。pytest を直接実行する場合:

```bash
SHOGIBOARDQ_CLI=$PWD/build/shogiboardq-cli \
SHOGIBOARDQ_EXECUTABLE=$PWD/build/ShogiBoardQ \
SHOGIBOARDQ_TEST_USI_ENGINE=$PWD/build/Shidare/shidare \
SHOGIBOARDQ_TEST_MATE_ENGINE=$PWD/build/tests/mock_mate_engine \
python3 -m pytest -q mcp/tests
```

引数を CLI や自動化 API にそのまま渡すツールの `inputSchema` は、`shogiboardq-cli describe` が出す
CLI のコマンドと自動化 API のメソッドの引数の表（JSON Schema）を保存した `shogiboardq_mcp/specs.json` から作ります
（ツールの引数名は CLI・自動化 API と同じです）。CLI や自動化 API の引数を変えたときは、次で作り直してください。
`test_param_specs.py` は `specs.json` が `describe` の出力と同じことと、ツールが表の引数を出していることを検査します。

```bash
cd mcp
python3 -m shogiboardq_mcp.specs ../build/shogiboardq-cli
```

`test_environment.py` は `shogiboardq-cli environment` の出力と、MCP サーバーが使うエラーの語が
分類の表（または MCP サーバーだけの語の一覧）にあることを検査します。

実際の shogi-server と ShogiHome を使うCSA対局テストの環境構築・実行方法は、
[CSA検証記録](../docs/dev/reports/csa-game-mcp-audit-2026-09-27.md) を参照してください。
