# Windows・macOS の画面の撮り直しの依頼

クロスプラットフォームのガイド（`guide/multi-os.html`）の Windows・macOS の画像は、各 OS の PC でないと撮れない。対局画面の見た目か
同梱のエンジンが変わって画像が古くなったら、この手順で撮り直す（Linux の画像は Linux の PC で撮る）。

最後に撮り直したのは、Windows・macOS とも 2026-12-19（内蔵の Shidare 1.0.6 との対局）。

## 依頼のしかた

Windows・macOS の PC で、次の順に行う。2台の作業は別々の日でも、どちらが先でもよい。

1. リポジトリを最新にする。2026-11-09 に履歴を書き換えたので、先にどちらのリポジトリかを確かめる。

   ```
   git log -1 --format=%h 2026.11.04
   ```

   `aa9bcc4b` で始まれば新しいリポジトリなので、そのまま最新にする。

   ```
   git pull --recurse-submodules
   ```

   `376e4362` で始まるとき、または `2026.11.04` が見つからないエラーになるときは古いリポジトリなので、`git pull` をしない。
   別のフォルダに clone し直して、そのフォルダで作業する。古いフォルダを消す前に、push していないコミットや手元の設定を移す。

   ```
   git clone --recurse-submodules https://github.com/hnakada123/ShogiBoardQ.git
   ```

2. Claude Code に次の依頼を貼り付ける。

   **Windows の PC:**

   ```
   /guide-page docs/dev/prompts/multi-os-screenshot-prompts.md を読み、「共通の手順」と「Windows の手順」に従って、multi-os.html の Windows の画像を4言語で撮り直してください。
   ```

   **macOS の PC:**

   ```
   /guide-page docs/dev/prompts/multi-os-screenshot-prompts.md を読み、「共通の手順」と「macOS の手順」に従って、multi-os.html の macOS の画像を4言語で撮り直してください。
   ```

3. 報告と画像を確認してから、「コミットとプッシュをお願いします」と依頼する。

## 共通の手順

ここから下は、依頼を受けた Claude Code への指示。この文書は Linux の PC で書いた。Linux の PC にあるメモリはこの PC では読めないので、
必要なことはここにまとめてある。返答とコミットメッセージは日本語で書く。

### 作るもの

4言語それぞれの画面を撮り、同じ名前で上書きする。ページの文章は、エンジンの名前などが新しい画像と食い違うときだけ、その OS の節を直す。

| 言語 | UI の言語（`language`） | Windows | macOS | ページ |
|---|---|---|---|---|
| 日本語 | `ja_JP` | `docs/images/multi-os/Windows.png` | `docs/images/multi-os/macOS.png` | `docs/guide/multi-os.html` |
| 英語 | `en` | `docs/images/en/multi-os/Windows.png` | `docs/images/en/multi-os/macOS.png` | `docs/en/guide/multi-os.html` |
| 簡体字 | `zh_CN` | `docs/images/zh-cn/multi-os/Windows.png` | `docs/images/zh-cn/multi-os/macOS.png` | `docs/zh-cn/guide/multi-os.html` |
| 繁体字 | `zh_TW` | `docs/images/zh-tw/multi-os/Windows.png` | `docs/images/zh-tw/multi-os/macOS.png` | `docs/zh-tw/guide/multi-os.html` |

### 撮る画面

作業の前に、今の画像を開いて構図を確かめる。次の状態のウィンドウを、OS のタイトルバーごと撮る。

- 人間（先手）と内蔵の Shidare（後手）の平手の対局。持ち時間は10分、秒読みなし。人間の名前は既定のまま（日本語は「あなた」）
- 8〜10手ずつ指した後の、**Shidare の手番で思考している最中**（ページの説明が「Shidareが思考中」なので）
- 下のドックは「思考」タブ
- 情報帯に「△」の印とエンジン名、探索手・深さ・ノード数が出ている
- 思考の表が9行以上あって表の高さが埋まり、読み筋が数手ぶん以上の長さで並んでいる
- 読み始めの直後ではない（表の1行目の時間が1,000ms以上）。直後に撮ると、深さやノード数が小さく、ハッシュ使用率が0%のまま写る

幅が足りないと情報帯は2段に折り返す。これは正常な表示なので、そのまま撮る。

### 手順

1. 今の `main` をビルドする。手順は「各 OS の手順」のとおり。公開した配布物と画面が変わっていなければ、その配布物で撮ってもよい。
   版とエンジンの版を控えておき、報告に書く。

2. 言語ごとに、空の設定フォルダを作業フォルダ（scratchpad）に作り、`<設定フォルダ>/ShogiBoardQ/ShogiBoardQ.ini` を次の内容で書く。
   普段の設定を書き換えないよう、普段の場所は使わない。

   ```ini
   [%General]
   language=ja_JP

   [SizeRelated]
   mainWindowSize=@Size(1300 980)
   ```

   - General グループは `[%General]` と書く（`[General]` だと言語の設定が効かない）
   - 英語はウィンドウの項目名が長いので `mainWindowSize=@Size(1400 1000)` にする。横幅は実際には中身に合わせて決まる
   - エンジンは登録しない。内蔵の Shidare は、アプリの実行ファイルと一緒に置かれていれば、対局者の一覧に自動で出る

3. アプリを `--automation --automation-unrestricted --automation-socket <接続先>` 付きで起動する。`--automation-unrestricted` が無いと
   制限モードになり、下の手順の画面の操作（`widget.*`・`dialog.*`・`action.trigger`・`board.click`）を使えない。
   環境変数 `SHOGIBOARDQ_CONFIG_HOME`・`SHOGIBOARDQ_DATA_HOME`・`SHOGIBOARDQ_CACHE_HOME` を言語ごとの作業フォルダに向ける
   （`XDG_CONFIG_HOME` などは Linux の Qt しか見ない）。起動してから接続できるようになるまで数秒待つ。

4. 自動化 API（改行区切りの JSON-RPC 2.0）で対局を始める。使い方は `scripts/docs/rpc.py`、手順の見本は
   `scripts/docs/shoot_tables.py` の `scenario_game`、メソッドの一覧は `docs/dev/mcp-server.md`。

   ```
   widget.showDock {"widget":"ThinkingDock"}
   action.trigger  {"name":"actionStartGame"}
   widget.setValue {"target":"StartGameDialog","widget":"comboBoxPlayer1","value":0}    先手は人間
   widget.setValue {"target":"StartGameDialog","widget":"comboBoxPlayer2","value":1}    後手は内蔵の Shidare
   widget.setValue {"target":"StartGameDialog","widget":"basicTimeHour1","value":0}
   widget.setValue {"target":"StartGameDialog","widget":"basicTimeMinutes1","value":10}
   widget.click    {"target":"StartGameDialog","widget":"timeMethodNone"}             持ち時間の後は「なし」（秒読み・加算は0）
   dialog.clickButton {"target":"StartGameDialog","text":"対局開始"}
   ```

   ボタンの文字は日本語「対局開始」、英語「Start Game」、簡体字「开始对局」、繁体字「開始對局」。

   応答に `"queued": true` があるメソッドは、操作を予約しただけで戻る。`ui.interaction {"id":<応答の interaction>}` の `state` が `done` に
   なるのを待ってから次へ進む（ダイアログを開く操作は、閉じるまで `running` のままなので、`dialog.list` に出るのを待つ）。

5. 人間の手は `scripts/docs/humanplay.py <接続先> <手数> <1手の思考時間 ms>` で指す（別に起動した Shidare に手を選ばせ、
   `board.click` で盤に指す）。環境変数 `SBQ_SHIDARE` に shidare の実行ファイルのパスを渡す（省くと `build/Shidare/shidare`）。まず9手指す。

6. Shidare の手番の間、`widget.text {"widget":"thinkingView1","max_rows":3}` を短い間隔で読む。`app.state` の `sfen` の手番が `w` で、
   `row_count` が9以上、最新の行の時間が1,000ms以上、読み筋が40文字以上になったら、すぐに撮る。`rows` の1行目は見出しなので2行目を見る。
   時間は最初の列（桁区切りの `,` を除いて数にする）、読み筋は最後の列。撮った後にもう一度 `app.state` を読み、`sfen` が変わって
   いたら（撮る間に指していたら）使わない。

   Shidare は定跡を持っていて、序盤は読み筋が短いまま、または表が空のまま指すことがある。条件を満たす前に Shidare が指したら、
   `humanplay.py` で人間の手を1手足して、もう一度待つ。

7. 撮った画像を開いて、「撮る画面」のとおりかを自分の目で確かめる。指している途中の状態や別の言語が写っていたら撮り直す。

8. 4言語が揃ったら、画像の大きさが変わった分だけ、4つのページの `<img>` の `width`・`height` を実際の大きさに直す。
   その OS の節の説明・代替テキスト・画像の下の文が画像と合っているかも確かめる（ほかの OS の節は変えない）。

9. 確認する。

   ```
   python3 scripts/docs/check_links.py guide/multi-os.html
   ```

   ブラウザで4言語のページを開き、画像が正しい言語で表示されること、スマートフォン幅でもはみ出さないことを見る。
   Claude の内蔵ブラウザで HTML ファイルを直接開くと、画像と CSS を読めないことがある。そのときは headless の Chrome などで見る。

10. 起動したアプリとエンジンをすべて止める。普段の設定に書き込みが無いことを確かめる。場所は `shogiboardq-cli environment` の
    `settings_file` で分かる（環境変数 `SHOGIBOARDQ_CONFIG_HOME` を付けずに実行する）。作業の前に更新時刻を控えておき、比べる。

11. 変えたことと確認の結果を報告する。**コミットはしない。** 頼まれてから行う。

### 注意

- `scripts/docs/launch.sh`・`shoot_tables.py`・`kwin_capture.sh`・`kwin_x_capture.sh` は Linux 専用（Xvfb と KDE を使う）なので使わない。
  アプリは直接起動する。`shoot_tables.py` は手順の見本として読むだけにする
- 自動化 API の `screenshot.capture` はクライアント領域だけを撮るので、タイトルバーが写らない。撮影は OS の機能で行う
- 画像に写るエンジンの数値は撮るたびに変わる。前回の画像と同じにする必要はない
- `APP_VERSION` は変えない（リリースの日にだけ上げる）
- 確認中に不具合を見つけたら、その場で直してテストを足し、画像とは別に報告する。コードを変えたら `ctest` も実行する
- どうしても自動で動かないとき（権限が無い、接続できないなど）は、原因を報告して、手動で撮る方法を提案する。自動の手順を無理に
  続けて、普段の設定や普段の画面を書き換えない

### コミットを頼まれたら

- OS ごとに1つのコミットにする。件名は「クロスプラットフォームのガイドの Windows の画面を4言語で撮り直す」（macOS も同じ形）
- メッセージは「件名 → 空行 → 本文 → 空行 → Co-Authored-By」の順に日本語で書く
- `main` に直接コミットしてよい。`main` は force push できないので、プッシュの前に `git log -1 --format='[%s]'` で件名が1行に
  なっていることを確かめる
- もう1台の PC の作業が先にプッシュされていることがあるので、プッシュの前に `git pull --rebase` する（同じ `multi-os.html` でも、
  直す行が別なので衝突しないはず）

## Windows の手順

ビルドは `docs/dev/windows-build-and-release.md` のとおり。リポジトリのルートで PowerShell から実行する。

```powershell
.\scripts\build-windows.ps1 -SkipZip
```

- **アプリ:** `deploy\ShogiBoardQ.exe`（Qt の DLL がそろっているので、`build` の下の実行ファイルではなくこちらを使う）
- **Shidare:** `deploy\Shidare\shidare.exe`（人間の手を選ばせる `SBQ_SHIDARE` に渡す）
- **接続先:** `--automation-socket sbq-shot` のように名前だけを渡す。実際の接続先は名前付きパイプ `\\.\pipe\sbq-shot` になる

`scripts/docs/rpc.py`・`humanplay.py` は Unix ソケット（`socket.AF_UNIX`）専用で、Windows では動かない。リポジトリのファイルは変えず、
作業フォルダに写して、名前付きパイプに接続するように直して使う。

```python
# 1回の要求ごとに開き、JSON を1行書いて、改行まで読む
with open(r"\\.\pipe\sbq-shot", "r+b", buffering=0) as pipe:
    pipe.write((json.dumps(request) + "\n").encode())
    ...
```

この開き方は、2026-12-19 の撮り直しで4言語とも動いた。前の接続が閉じた直後は開けないことがあるので、`OSError` なら少し待って開き直す。

撮影:

- 前回の画像は Windows 11、表示スケール150%で、四隅は透過。大きさは日本語 2002×1517、英語 2104×1547、中国語 1996×1517。スケールが違えば
  大きさも変わるので、その場合はページの `width`・`height` を実際の大きさに直す
- ウィンドウを最前面に出してから、タイトルバーを含むウィンドウの範囲を切り抜く。PowerShell なら、プロセスを DPI 対応にし
  （`SetProcessDPIAware`）、`DwmGetWindowAttribute` の `DWMWA_EXTENDED_FRAME_BOUNDS`（値は 9）で範囲を取り、`Graphics.CopyFromScreen`
  で撮る。`GetWindowRect` の範囲は見えない枠を含むので使わない
- ウィンドウの縁の1ピクセルと丸い四隅は、背後の画面が透けて写る。撮る間だけ、無地の白いウィンドウをアプリの真後ろに一回り大きく置き、
  四隅の外側（表示スケール150%で半径12ピクセル）は撮った後で透過にする
- 撮影の間はほかのウィンドウを重ねない。Windows Terminal などがウィンドウに重なっていると、そのまま写る

## macOS の手順

ビルドは `docs/dev/macos-build-and-release.md` のとおり。

```bash
./scripts/build-macos.sh --skip-dmg
```

- **アプリ:** `build/ShogiBoardQ.app/Contents/MacOS/ShogiBoardQ`
- **Shidare:** `build/Shidare/shidare`（`humanplay.py` の既定。`SBQ_SHIDARE` は要らない）
- **接続先:** `--automation-socket <作業フォルダ>/sbq.sock`。Unix ソケットのパスは約100バイトまでなので、作業フォルダが長ければ
  `/tmp` の下の短いパスにする
- `scripts/docs/rpc.py`・`humanplay.py` はそのまま使える

撮影:

- 前回の画像は Retina（2倍）で、影なし、四隅は透過。大きさは日本語 2596×2024、英語 2676×2064、中国語 2576×2024
- 画面の高さに収まらないと、ウィンドウは指定より小さくなる（前回は指定どおりで、タイトルバーを含めて日本語・中国語 1012pt、英語 1032pt）。
  小さくなっても、「撮る画面」の条件を満たしていればよい
- `screencapture -o -l <ウィンドウ ID> <出力先>.png` で撮る。`-o` で影を付けない。ウィンドウ ID は `CGWindowListCopyWindowInfo`
  （swift か pyobjc）で、所有者が ShogiBoardQ のウィンドウから取る
- 画面収録の権限が無いと、`screencapture` は壁紙だけを写すか失敗する。そのときは「システム設定 → プライバシーとセキュリティ →
  画面収録」で、実行しているターミナルの許可を利用者に頼む
