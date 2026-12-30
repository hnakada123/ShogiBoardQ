# ガイド（docs/）作成用のスクリプト

公開ガイド（`docs/`）の4言語ページ（日本語・英語・簡体字・繁体字）と、そのスクリーンショットを作るための補助スクリプトです。
作業手順は Claude Code の Skill [.claude/skills/guide-page/SKILL.md](../../.claude/skills/guide-page/SKILL.md)、
依頼の例は [docs/dev/prompts/guide-update-prompts.md](../../docs/dev/prompts/guide-update-prompts.md) にあります。

## ファイル

| ファイル | 内容 |
|---|---|
| `guide_common.py` | 4言語の共通処理。言語メニュー（`lang_menu`）、hreflang（`alternates`）、言語の表（`LANGS`/`meta`）、既存の ja/en ページに4言語メニューを付ける `update_existing` |
| `gen_home.py` | ホームページ（`docs/index.html` と en / zh-cn / zh-tw）を生成する。機能カードは `FEATURE_GROUPS` と各言語の文言。カードのリンク先は、その言語のガイドがあればそれ、無ければ英語版になる |
| `gen_guide_index.py` | 利用ガイドの目次（4言語の `guide/index.html`）を生成する。カードの見出しと説明は `gen_home.py` の機能カードと共通なので、カードを足したら両方を実行する |
| `sitemap_add_zh.py` | `docs/sitemap.xml` のページに簡体字・繁体字版を追加する（`guide/<page>.html` を渡す） |
| `check_links.py` | ページ内のリンク・画像の参照先があるか、`<section>` の開閉が対応しているかを4言語分確かめる（`--all` で全ページ） |
| `build_guide/` | Linux ビルド手順のページ（4言語の `guide/linux-build-and-release.html`）と、開発者向けの `docs/dev/linux-build-and-release.md` を同じ本文（`texts_linux_build.py`）から書き出す。ページも md も直接編集しない |
| `examples/piece_sound/` | ガイドページの生成スクリプトの見本（`texts.py` に言語ごとの本文、`gen_piece_sound.py` が4言語の HTML を書く） |
| `launch.sh` | Xvfb 上で ShogiBoardQ を `--automation` 付きで起動する。設定・キャッシュ・データ・状態を作業フォルダに隔離する |
| `rpc.py` | 自動化 API（JSON-RPC）を1回呼ぶ。`rpc.py <名前> <メソッド> [JSON]` |
| `keycombo.py` | X のキーの組み合わせを押す（例: `Alt_L s`）。単独のキー・クリック・ウィンドウ一覧は `../x11ctl.py` |
| `humanplay.py` | 対局中に人間（先手）側の手を Shidare（`build/Shidare/shidare`）に考えさせ、盤のクリックで指す |
| `kwin_capture.sh` | ウィンドウ枠（KDE の装飾）付きで撮るための入れ子の KWin を、普段の環境から隔離して実行する |
| `kwin_x_capture.sh` | `kwin_capture.sh` の Xwayland 版。アプリを xcb で起動するので `x11ctl.py move` でメインウィンドウや浮動ドックの位置を決められる（Wayland のクライアントは自分の位置を決められないため、浮動ドックを並べる `dock-04-floating` に使う）。撮影は `spectacle -b -n -f -o out.png`（全画面）で、背景は黒になるので `magick in -alpha set -fuzz 1% -fill transparent -draw 'color 1,1 floodfill' …` で透明にする（英語版のようにメインウィンドウが浮動ドックに重なると黒い部分が左右に分かれるので、右上・右下などからも `-draw 'color X,Y floodfill'` を重ねる） |
| `shoot_tables.py` | 思考表・検討タブの表が主な題材の画像（検討ページ・ドックの既定配置・詰み探索のダイアログと思考タブ・ホームのメイン画像・対局の思考タブ・多言語対応の画面）を言語ごとに撮る。`docs/images` と同じ並びで書き出す |
| `shoot_tsume_play.py` | 詰将棋対局のガイド（`tsume-play`）の対局画面の8枚（開始局面・「ヒント」で駒が光った開始局面・逃れの応手・正解手順・玉方の別の応手の変化・その詰み手順を開いた読み筋盤・応手の一覧・「棋譜をコピー」で取り込んだメインウィンドウ）を1言語ぶん撮る。同梱の5手詰の第1問（応手の一覧は第36問）を使う。出力フォルダを渡し、撮れた画像を `docs/images/…/tsume-play/` に写す。最後の引数を `list` にすると、問題一覧とホームの4枚を撮る（開いた直後の `tsume-list.png` はホームの `docs/images/…/home/` に、第1問を解いたところの `tsume-solved.png` と、第2問を1手指して戻った後の `tsume-collection.png` はガイドの `…/tsume-play/` に、第2問を開いたところの `tsume-play-home.png` はホームの `…/home/tsume-play.png` に写す）。`piece` にすると、「この駒の働きを調べる」の2枚（第15問の正解手順の開始局面で８一の角を右クリックしたメニュー `tsume-piece-menu.png` と、調べ終えた結果のウィンドウ `tsume-piece-role.png`）を撮る。メニューはカーソルの位置に出るので、盤の画像の罫線からマスの位置を求め、X の本物の右クリック（`../x11ctl.py`）で開く |
| `shoot_custom_pieces.py` | オリジナル駒の制作のガイド（`custom-pieces`）の4枚（4枚目は「画像の駒」タブで銀に見本の犬の絵 `sample_images/dog.png` を割り当てたところ。「画像を選ぶ…」のボタンとファイル選択の画面は自動化 API では操作できないので、`x11ctl.py` のクリックとキー入力で操作する。はじめの3枚は、「オリジナル駒を制作」の「書体・文字」タブで表記プリセット「2文字駒（新字体・成駒1文字）」を選んだところ・「駒面・木目・配色」タブで木肌プリセット「淡虎斑」を選んで成駒と持駒の見本を出したところ・保存した後の「対局画面の外観」の「駒」タブ）を1言語ぶん撮る。カスタム駒のフォルダは作業フォルダに隔離する。出力フォルダを渡し、撮れた画像を `docs/images/…/custom-pieces/` に写す |
| `shoot_piece_boards.py` | 駒の種類のガイド（`piece-style`）の盤面画像 `pieces-<ID>.png`（マス100・1440×1130）を、駒のセットごとに1言語ぶん撮る。Xvfb の画面を `import` で撮って盤の部品（`ShogiView`）の範囲を切り抜く（マス100の主画面は幅1920を超え、`screenshot.capture` は縮小して返す）。出力フォルダ・ディスプレイ番号・駒のセットの ID を渡し、撮れた画像を `docs/images/…/piece-style/` に写す |
| `shoot_csa.py` | ローカルの shogi-server で4言語のCSA設定・待機・対局・終局を撮影する。floodgateは設定画面だけを撮り、公開サーバーには接続しない |
| `shoot_p2p.py` | 同じ PC の2つのアプリで P2P対局（「相手のいる場所」が「同じPC・同じLAN」）を操作して、ガイド `p2p-game` の画像を言語ごとに撮る（`guide`: プレイヤー鍵の準備・「接続」・「設定」・「招待」・条件確認（人間どうし・相手がエンジン）・「対局中」・「対局記録」。`lan`: 同じ PC の協力ノードを使う2枚。`friends`: 友だちが「オンライン」と出た「相手」タブ）。アプリは撮影用のビルド（下記）、エンジンは内蔵の Shidare。出力フォルダを渡し、撮れた画像を `docs/images/…/p2p-game/` に写す |
| `p2p_netns.sh` | `shoot_p2p.py` の `guide`・`friends` を、見本の LAN のアドレス（`192.168.1.40`）だけを持つネットワーク名前空間（`unshare -rn`）の中で動かす。招待文字列・合言葉に、この PC の実際のアドレスを写さない。`friends` の協力ノードも中で動かし、終わったら中で起動した Xvfb を止める |
| `p2p_nodes.py` | P2P対局のウィンドウの「接続」タブを自動化 API から操作する補助（`shoot_p2p.py` と `p2p_internet/shoot.py` で共通）。相手のいる場所とつなぎ方を選ぶ `choose`、協力ノードの一覧を決める `set_nodes`（「追加…」の入力のダイアログに書く）、実際の協力ノードのアドレスを画像に残さないための差し替え `node_sample`・`paste_node_sample`（接続している間は一覧を変えられないので、接続する前に見本のアドレスで撮った一覧の画像を、接続した後の画像の同じ場所に貼る） |
| `p2p_internet/` | インターネット越し（「相手のいる場所」が「インターネット」）の P2P対局の画像を撮る。`lab.sh` が Docker のコンテナ（ホストの `/usr` を読み取り専用で見せる `archlinux:latest`、外とつながらない）の中に、協力ノード・家庭のルーター2台（NAT）・その内側の2人のアプリの仮想のネットワークを作り（`inside.sh`）、`shoot.py` が自動化 API で2人を操作して招待・対局・撮影まで進める。アプリは撮影用のビルド（下記）を使う |
| `sample_kifu/` | 画像に写る見本の棋譜（▲鈴木・▽山田、105行）。`mkkif.py` が `full.usi` から言語別の KIF（`sample-<言語>.kif`・ホーム用の `main-<言語>.kif`）を書き出す。1〜50手目（`first50.usi`）は画像から読み取った手順、51手目以降は `continue_game.py` でやねうら王に指させた |

## 典型的な使い方

```bash
# 日本語で起動（ディスプレイ :99、ウィンドウ 1300x980。内蔵の Shidare は登録しなくても使える）
SBQ_FRESH=1 scripts/docs/launch.sh ja99 ja_JP 99 1300 980
python3 scripts/docs/rpc.py ja99 app.state
python3 scripts/docs/rpc.py ja99 action.trigger '{"name":"actionPieceSoundSettings"}'
python3 scripts/docs/rpc.py ja99 dialog.list
python3 scripts/docs/rpc.py ja99 screenshot.capture '{"target":"@widget-2","output_dir":"/abs/path"}'
python3 scripts/docs/rpc.py ja99 app.quit

# 英語・簡体字・繁体字も同じ（en / zh_CN / zh_TW）。中国語のロケールは作業フォルダに自動で作る
SBQ_FRESH=1 scripts/docs/launch.sh zh97 zh_CN 97 1300 980

# ウィンドウ枠付き（スクリプトに SBQ_SOCK が渡る）
scripts/docs/kwin_capture.sh k1 en bash -c 'python3 scripts/docs/rpc.py "$SBQ_SOCK" app.state; spectacle -b -n -a -S -o /abs/out.png'
```

自動化 API の主なメソッド: `action.trigger`、`dialog.list`/`close`/`clickButton`、`widget.text`/`click`/`setValue`/`showDock`、
`widget.clickCell`、`screenshot.capture`、`dock.configure`/`list`、`menu.items`/`select`、`kifu.load`/`goto`/`get`、
`position.set`/`get`、`board.click`、`app.state`/`quit`。一覧は `src/automation/` と `docs/dev/mcp-server.md`。
許可されている QAction は `rpc.py <名前> action.list` で確認できる（許可されていない操作はメニューをキーボードで開いて操作する）。

## 思考表・検討タブの画像の撮り直し

```bash
# docs/images に直接書き出す（言語ごとに main・tsumi・wide・lang。game は対局の思考タブ）
python3 scripts/docs/shoot_tables.py ja_JP main docs/images
python3 scripts/docs/shoot_tables.py en game docs/images
```

検討・ドック・棋譜解析などの画像に写る棋譜は `sample_kifu/` の見本を使う。棋譜欄が元の画像と同じになるよう、消費時間・対局者名・コメントまで合わせてある。やねうら王の場所は `SBQ_YANEURAOU` で変えられる。
エンジンの数値（評価値・ノード数など）は撮るたびに変わる。今のアプリはメインウィンドウの横幅を中身に合わせて決めるので、画像の幅が変わったらページの `<img>` の width/height も直す（ホームのメイン画像は `gen_home.py` が PNG から読む）。

## 撮影の注意

- 普段の設定・履歴に書き込まないよう、必ず `launch.sh` / `kwin_capture.sh` で起動する（`XDG_CONFIG_HOME`・`XDG_CACHE_HOME`・`XDG_DATA_HOME`・`XDG_STATE_HOME` を隔離する。Qt が XDG を見ない macOS・Windows でも効くよう `SHOGIBOARDQ_CONFIG_HOME`・`SHOGIBOARDQ_DATA_HOME`・`SHOGIBOARDQ_CACHE_HOME` も同じ場所にする）。
- `screenshot.capture` はクライアント領域だけを撮り、幅1920を超える画像は縮小する。くっきりした盤面は `SBQ_SCREEN=2560x1800x24`、`SBQ_EXTRA_INI=$'[SizeRelated]\nsquareSize=100'`、ウィンドウ幅1900以下で撮る。既定のドックの配置のままマス100にすると主画面は幅1920を超える（盤1440＋棋譜欄）ので、盤だけの画像は `shoot_piece_boards.py` のように画面を `import -window root` で撮って `widget.text` の `ShogiView` の `geometry` で切り抜く（撮った画像の盤の大きさが `geometry` と同じことを確かめる）。
- パネル（分岐ツリーなど）を右クリックメニューごとくっきり撮るときは、`QT_SCALE_FACTOR=1.5 SBQ_SCREEN=3000x2200x24 launch.sh …` で起動し、`dock.configure` の `float`（`geometry` は論理座標）で浮かせて、`import -window root -crop` で切り抜く（`widget.text` の `geometry` も論理座標なので1.5倍する）。1.5倍で撮ったダイアログ級の画像は、ページで `srcset="<画像> <実幅>w" sizes="<実幅÷1.5>px"` を付けると画面と同じ大きさで表示される（`1.5x` の記述子だと `src` が1xの候補になり実寸で表示される）。
- メニューのポップアップは `screenshot.capture` に写らない。`../x11ctl.py click <x> 12` でメニュー名をクリックし、`../x11ctl.py list` の `or=1`（ポップアップ）の範囲を `import -window root -crop` で切り抜く。メニューの位置は Alt+キー（`keycombo.py Alt_L s`）で開いて `list` から調べられる。
- 中国語（zh_CN/zh_TW）は `LOCPATH` を付けて起動する（`launch.sh` が行う）。`LOCPATH` を付けると ja/en のロケールは読めなくなるので、言語ごとに別のインスタンスにする。
- 止めるときは `rpc.py <名前> app.quit`。Xvfb は `pgrep -x Xvfb` で探し、`/proc/<pid>/cmdline` でディスプレイ番号を確かめてから止める（`pkill -f` は自分のシェルにも一致する）。
- 入れ子の KWin は `kwin_capture.sh`・`kwin_x_capture.sh` 以外の方法で起動しない。普段のディスプレイの変数を残したまま使い捨ての D-Bus を起動すると、ポータルや fcitx5 が普段の画面につながり、終了後も残る。

## ページを作るときの流れ

1. 画面・操作の説明をコードで確かめる（ボタン名は翻訳ファイル `resources/translations/*.ts` の訳と一致させる）。
2. 4言語で撮影し、`docs/images/<ページ>/`（日本語）と `docs/images/{en,zh-cn,zh-tw}/<ページ>/` に置く。
3. 生成スクリプト（`examples/piece_sound/` を写して作る）で4言語の HTML を書く。既存の ja/en ページを部分的に直すだけなら、`guide_common.update_existing` で4言語メニューを付け、本文はその場で編集する。
4. `python3 scripts/docs/gen_home.py` でホームのリンクを更新し、`scripts/docs/sitemap_add_zh.py guide/<ページ>.html` でサイトマップに追加する。
5. `XDG_CONFIG_HOME=$W/cfg XDG_CACHE_HOME=$W/cache chromium --headless=new --user-data-dir=$W/profile --screenshot=out.png --window-size=1280,4000 file://…`
   （`W` は作業フォルダ。付けないと `~/.cache/chromium-headless` に一時フォルダが残る）で表示を確かめ、
   `python3 scripts/docs/check_links.py guide/<ページ>.html` でリンク切れを確認する。

## CSA通信対局の画像の撮り直し

```bash
xvfb-run -a -s '-screen 0 1920x1440x24' python3 scripts/docs/shoot_csa.py \
  --server /path/to/shogi-server
```

4言語それぞれ8枚を `docs/images/{,en/,zh-cn/,zh-tw/}csa-game/` に保存します。
`--languages ja_JP en` のように対象言語を指定できます。起動には既存の `launch.sh` を使い、
サーバーの記録とアプリの設定は `/tmp` に隔離します。終了後は今回起動したアプリとサーバーを停止します。

ガイドの画像を上書きせずに試すときは、`--out-dir <フォルダ>` で保存先を変えます
（`<フォルダ>/{,en/,zh-cn/,zh-tw/}csa-game/` に書き出す）。

Ruby 3.4 以降は shogi-server が使う `webrick` を同梱しないので、サーバーの起動に失敗したら
（`cannot load such file -- webrick` と出て止まる）、作業用の場所に入れてから `GEM_PATH` を付けて実行します。

```bash
gem install --no-document --install-dir /tmp/sbq-gems webrick
GEM_PATH=/tmp/sbq-gems xvfb-run -a -s '-screen 0 1920x1440x24' python3 scripts/docs/shoot_csa.py \
  --server /path/to/shogi-server --out-dir /tmp/sbq-csa-trial
```

## 同じPC・同じLAN の P2P対局の画像の撮り直し

ガイド `p2p-game` のうち、同じ PC の2つのアプリで撮れる画像は `shoot_p2p.py` で撮る（撮影用のビルドは次の節）。
招待文字列と合言葉にはこの PC の LAN のアドレスが入るので、`p2p_netns.sh` で、見本のアドレス（`192.168.1.40`）だけを
持つネットワーク名前空間の中で撮る（`unshare -rn`。外へはつながらない。2026-11-20〜21 に撮った `p2p-invite` には、
撮影した PC のアドレスと docker のアドレスが写っていた。監査 2026-11-21 S15）。

```bash
scripts/docs/p2p_netns.sh guide ja_JP en zh_CN zh_TW      # → build/docwork/p2pshoot-ns/out-guide/<言語>/
scripts/docs/p2p_netns.sh friends ja_JP en zh_CN zh_TW    # → build/docwork/p2pshoot-ns/out-friends/<言語>/（協力ノードも中で動かす）
```

プレイヤーID とビルドの使用期限の時刻は毎回変わるので、画面を変えていない画像は差し替えない
（`magick compare -metric AE -fuzz 2%` と `ImageChops.difference().getbbox()` で違う所を見て決める）。

`p2p-identity`・`p2p-connection`・`p2p-settings`・`p2p-invite`・`p2p-confirm`・`p2p-game`・`p2p-records`・`p2p-confirm-engine` が出る
（鈴木が招待を受けて先手、山田が招待する側。`p2p-game` は4手指したところの鈴木の「対局中」タブ、`p2p-confirm-engine` は、
山田が「対局者」で内蔵の Shidare を選んだときの鈴木の条件確認画面）。同じ PC の協力ノードを使う `p2p-lan-node-connected`・
`p2p-internet-lan-address` は、協力ノード（`--relay --meet`）を起動してから `shoot_p2p.py lan <言語> <出力フォルダ> <協力ノードの multiaddr>` で、
友だちが「オンライン」と出た「相手」タブの `p2p-peers` は `shoot_p2p.py friends <言語> <出力フォルダ> <協力ノードの multiaddr>`（上の `p2p_netns.sh friends`）で撮る（双方が在席を知らせる。自分も知らせている間だけ友だちの在席を調べるため）
（起動のしかたはスクリプトの先頭）。「接続」タブの協力ノードの一覧は、見本のアドレス（`192.168.1.23`）に差し替えて写す
（`p2p_nodes.py`。この PC の LAN のアドレスを画像に残さない）。
プレイヤー鍵のダイアログは言語で大きさが変わるので、撮り直したらガイドの `<img>` の `width`・`height` も合わせる。

## インターネット越しの P2P対局の画像の撮り直し

P2P対局は、ふだんのビルドでは自動化 API から操作できない（`--automation` で起動すると P2P対局を作らない）。
撮影には、自動化 API から P2P対局を操作できる撮影用のビルドを使う。配布してはならないので、Release・MinSizeRel では
ビルドできず、`cmake --install` もできない（`docs/dev/p2p-game-spec.md` 10.2節）。撮影用のビルドでも、環境変数
`SHOGIBOARDQ_P2P_DOCS_LAB=1` を付けて起動したときだけ P2P対局を操作できる（`launch.sh` と `p2p_internet/inside.sh` が付ける）。

```bash
cmake -B build-p2p-docs -S . -G Ninja -DENABLE_P2P_DOCS_AUTOMATION=ON -DCMAKE_BUILD_TYPE=Debug
ninja -C build-p2p-docs

scripts/docs/p2p_internet/lab.sh up        # コンテナ・仮想のネットワーク・協力ノード・Xvfb
for lang in ja_JP en zh_CN zh_TW; do
  scripts/docs/p2p_internet/lab.sh exec python3 /repo/scripts/docs/p2p_internet/shoot.py $lang
done
scripts/docs/p2p_internet/lab.sh down      # 作業フォルダの持ち主をホストの利用者に戻して止める
```

画像は作業フォルダ（既定 `/tmp/sbq-p2p-lab-<uid>`）の `shots/<言語>/internet-*.png` に出る。ガイドでは
`docs/images/{,en/,zh-cn/,zh-tw/}p2p-game/p2p-internet-*.png` として使う。`shoot.py <言語> settings` のように
場面（`basic`・`direct`・`relay_only`・`settings`・対局をせずに撮れる画像だけの `connection`）を選んで撮り直せる。「接続」タブの協力ノードの一覧は、IP アドレスの前半を
伏せた見本（`XXX.XXX.113.10`）に差し替えて写す（接続している間は一覧を変えられないので、接続する前に撮った一覧の画像を貼る。`p2p_nodes.py`）。
`lab.sh up` は、前に使った作業フォルダを使い回せる（持ち主をコンテナの中の利用者に戻す）が、前の設定とプレイヤー鍵が残るので、
画面を組み替えた後は作業フォルダを空にしてから始める。

- 「インターネット」は 11.88.99.0/24（インターネット上のアドレスとして扱われる範囲）。アプリは文書用・予約済みのアドレス
  （203.0.113.0/24、廃止された 6to4 の中継の 192.88.99.0/24 など）を宛先に使わないので、この範囲を使う。コンテナの外へは出ない
- ルーターは外から始まる接続を、変換の記録を作る前に捨てる。記録すると、ホールパンチングで相手の包みが先に届いたとき
  変換表が衝突して送り元のポートが変わり、直接の接続に切り替わらない
- `inside.sh nat <A|B> strict` は接続ごとに送り元のポートを変える NAT で、ホールパンチングが通らない（「経路: 中継」の画像）

