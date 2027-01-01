# Windows ビルド・リリース手順

ShogiBoardQ を Windows でビルドし、ZIP ファイルとして GitHub で公開する手順。

Windows ZIP にはアプリ（`ShogiBoardQ.exe`・`shogiboardq-cli.exe`・P2P対局の通信プロセス `shogiboardq-peer.exe`）、
実行用 DLL（P2P対局の `libsodium.dll` を含む）、翻訳、詰将棋問題集34ファイル、
Shidare 実行ファイルとその定跡・評価関数（アプリが内蔵エンジンとして登録なしで使う）、ルートの LICENSE を収録します。
README は収録しません。`Shidare/source/` と外部の `licenses/` は
今後の Windows リリースでも収録しません。アプリ内蔵のライセンス表示はそのまま利用します。
詳細は [Qt 文書とリリース添付の方針](qt-licensing.md) を参照してください。
Release の添付は実行用 ZIP と、同じファイルを包んだインストーラのみとし、Qt ソースや関連文書を別添付しません。

---

## 目次

1. [前提条件](#1-前提条件)
2. [開発環境のセットアップ](#2-開発環境のセットアップ)
3. [ビルド](#3-ビルド)
4. [配布パッケージの作成](#4-配布パッケージの作成)
5. [GitHub Release での公開](#5-github-release-での公開)
6. [コード署名（オプション）](#6-コード署名オプション)
7. [トラブルシューティング](#7-トラブルシューティング)

---

## 1. 前提条件

| 項目 | バージョン |
|---|---|
| Windows | 10 / 11（64-bit） |
| Visual Studio | 2019 または 2022（C++ デスクトップ開発ワークロード） |
| CMake | 3.16 以上 |
| Qt | 6.7 以上（Widgets, Network, Concurrent, Multimedia, Sql, LinguistTools） |
| C++ | C++17 対応コンパイラ（MSVC 2019 以降） |
| Rust・libsodium | P2P対局のビルドに使う。Rust 1.85 以上（cargo）と libsodium 1.0.18 以上のビルド済みの配布物（配布スクリプトは 1.0.21 以上を求める。[3.4](#34-p2p対局rust-と-libsodium)）。P2P対局なしでビルドするなら要らない |

---

## 2. 開発環境のセットアップ

### 2.1 Visual Studio のインストール

[Visual Studio](https://visualstudio.microsoft.com/) をインストールし、以下のワークロードを選択：

- **C++ によるデスクトップ開発**

これにより MSVC コンパイラ、CMake、Ninja が含まれる。

> **Community Edition** は個人開発・OSS 開発に無料で利用可能。

### 2.2 Qt 6 のインストール

#### 方法A: Qt Online Installer（推奨）

[Qt 公式サイト](https://www.qt.io/download-qt-installer)からインストーラをダウンロードし、以下のコンポーネントを選択：

- Qt 6.x > MSVC 2019/2022 64-bit
- Qt 6.x > Qt Multimedia
- Developer and Designer Tools > CMake
- Developer and Designer Tools > Ninja

インストール後、Qt のパスを環境変数に設定：

```powershell
# ユーザー環境変数に追加（Qt のインストールパスは環境に合わせて変更）
# 例: C:\Qt\6.12.0\msvc2022_64
[Environment]::SetEnvironmentVariable("Qt6_DIR", "C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6", "User")
[Environment]::SetEnvironmentVariable("PATH", "C:\Qt\6.12.0\msvc2022_64\bin;$env:PATH", "User")
```

#### 方法B: aqtinstall（CI/コマンドライン向け）

```powershell
pip install aqtinstall
aqt install-qt windows desktop 6.12.0 win64_msvc2022_64 -m qtmultimedia
```

### 2.3 Ninja のインストール（推奨）

Visual Studio に含まれる Ninja を使うか、別途インストール：

```powershell
winget install Ninja-build.Ninja
```

### 2.4 インストール確認

**Developer PowerShell for VS 2022**（スタートメニューから起動）で確認：

```powershell
cmake --version       # 3.16 以上
cl                    # MSVC コンパイラ
ninja --version       # Ninja
windeployqt --version # Qt デプロイツール
```

---

## 3. ビルド

内蔵の USI エンジン Shidare（詰将棋の探索にも使う）はサブモジュールなので、`--recurse-submodules` を付けて取得する（付けないと CMake が止まる）：

```powershell
git clone --recurse-submodules https://github.com/hnakada123/ShogiBoardQ.git
cd ShogiBoardQ
```

> **2026-11-09 の履歴の書き換えより前に clone したリポジトリでは、`git pull` をしない。** エラーで止まるか、大量のコンフリクトになる。上のコマンドで別のフォルダに clone し直す。古いフォルダを消す前に、push していないコミットや手元の設定を移す。どちらのリポジトリかは `git log -1 --format=%h 2026.11.04` で確かめられる。`376e4362` で始まるか、`2026.11.04` が見つからないエラーになれば古いリポジトリ、`aa9bcc4b` で始まれば新しいリポジトリである。ビルドのフォルダを残すときは、`git fetch origin --tags --force` の後に `git reset --hard origin/main` を実行しても直せる。未コミットの変更と push していないコミットは消える。

取得済みのリポジトリでは `git submodule update --init --recursive` で記録された版の Shidare を取得する。

### ビルドスクリプト（推奨）

`scripts/build-windows.ps1` を使うと、Release ビルドから ZIP 作成まで一括実行できる。

> **重要**: Developer PowerShell for VS 2022 から実行すること（MSVC の環境変数が必要）。

```powershell
# 通常ビルド + ZIP 作成（libsodium の場所を、環境変数 SODIUM_ROOT か -SodiumRoot で渡す。3.4）
$env:SODIUM_ROOT = "C:\dev\libsodium-msvc\libsodium"
.\scripts\build-windows.ps1

# クリーンビルド、ZIP なし
.\scripts\build-windows.ps1 -Clean -SkipZip

# 版ごとのディレクトリにビルドする（リリース時）
.\scripts\build-windows.ps1 -BuildDir build\msvc-release-2026.10.07 `
    -DeployDir build\releases\2026.10.07-windows\deploy `
    -ZipPath build\releases\2026.10.07-windows\ShogiBoardQ-windows.zip
```

| オプション | 説明 |
|---|---|
| `-Clean` | build / deploy ディレクトリを削除してからビルド |
| `-SkipZip` | ZIP 作成をスキップ（deploy フォルダのみ生成） |
| `-BuildDir` | ビルドディレクトリ（既定: `build`） |
| `-DeployDir` | 配布用ディレクトリ（既定: `deploy`） |
| `-ZipPath` | 作成する ZIP ファイル（既定: `ShogiBoardQ-windows.zip`） |
| `-SodiumRoot` | libsodium のビルド済みの配布物を展開した中の `libsodium` フォルダ（既定: 環境変数 `SODIUM_ROOT`）。P2P対局のビルドに使う（[3.4](#34-p2p対局rust-と-libsodium)） |
| `-NoP2p` | P2P対局を入れずにビルドする（Rust と libsodium が要らない） |
| `-Help` | ヘルプを表示 |

スクリプトは以下の処理を自動実行する：

1. 前提ツールの存在確認（cmake, ninja, cl, windeployqt, MSVC ランタイム DLL の場所と、P2P対局に使う cargo・libsodium）
2. CMake Configure + P2P対局に使う QtKeychain のビルドと構成のやり直し（[3.4](#34-p2p対局rust-と-libsodium)）+ ビルド（ShogiBoardQ・shogiboardq-cli・P2P対局の通信プロセス shogiboardq-peer・Shidare）
3. ビルド成果物の確認（.exe、.qm 翻訳ファイル、shogiboardq-peer.exe と libsodium.dll、shidare.exe と定跡、各手数1ファイルの問題集）
4. deploy ディレクトリ作成 + shogiboardq-peer.exe と libsodium.dll・問題集・Shidare（定跡を含む）・LICENSE の配置 + windeployqt による DLL デプロイ +
   `qoffscreen.dll` の追加 + MSVC ランタイム DLL のコピー + 検証
5. ZIP ファイル作成

> Qt を `PATH` に入れていない場合は、実行前に Qt の場所を指定する（例: Qt 6.12.0）：
> ```powershell
> $env:PATH = "C:\Qt\6.12.0\msvc2022_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
> $env:CMAKE_PREFIX_PATH = "C:\Qt\6.12.0\msvc2022_64"
> ```

> **実行ポリシーエラーが出る場合:**
> ```powershell
> Set-ExecutionPolicy -ExecutionPolicy RemoteSigned -Scope CurrentUser
> ```

以下は個別のコマンドを手動で実行する場合の手順。

### 3.1 Release ビルド

Developer PowerShell for VS 2022 で実行：

```powershell
cd C:\path\to\ShogiBoardQ

# Configure（Release ビルド、Ninja）
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release

# ビルド
ninja -C build
```

Ninja がない場合（Visual Studio ジェネレータを使用）：

```powershell
# Configure
cmake -B build -S .

# Release ビルド
cmake --build build --config Release
```

テストを実行する場合：

```powershell
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
ninja -C build
ctest --test-dir build --output-on-failure
```

### 3.2 ビルド成果物の確認

```powershell
# exe が生成されていることを確認
# Ninja の場合:
dir build\ShogiBoardQ.exe

# Visual Studio ジェネレータの場合:
dir build\Release\ShogiBoardQ.exe

# 翻訳ファイルの確認
dir build\*.qm           # Ninja
dir build\Release\*.qm   # VS ジェネレータ
```

### 3.3 動作確認

```powershell
# ビルドしたアプリを起動（Qt DLL が PATH に含まれている環境で）
.\build\ShogiBoardQ.exe
```

### 3.4 P2P対局（Rust と libsodium）

P2P対局（`ENABLE_P2P_PLAY`）は既定で有効で、配布物にも入れる（`scripts/build-windows.ps1` もそのままビルドし、ZIP とインストーラに入る）。ビルドには次の2つが要る（MSVC でビルドする）。

- **Rust**（1.85 以上。[rustup](https://rustup.rs/) の `x86_64-pc-windows-msvc`）。通信プロセス `shogiboardq-peer.exe` を cargo でビルドする
- **libsodium**（1.0.18 以上。配布スクリプトは 1.0.21 以上でないと停止する）。公式のビルド済みの配布物（`libsodium-<版>-msvc.zip`）を展開し、中の `libsodium` フォルダ
  （`include\` と `x64\` がある）を `SODIUM_ROOT` で指定する。`libsodium.dll` はビルドがアプリの隣にコピーする

```powershell
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON `
    -DSODIUM_ROOT=C:\dev\libsodium-msvc\libsodium
cmake --build build
ctest --test-dir build -R tst_p2p --output-on-failure
cargo test --locked --workspace
```

P2P対局なしでビルドするとき（Rust と libsodium が要らない）は、構成に `-DENABLE_P2P_PLAY=OFF` を付ける（配布スクリプトは `-NoP2p`）。以前に P2P対局なしで構成した build ディレクトリは、その設定が残って無効のままになる。有効にするには `-DENABLE_P2P_PLAY=ON` を付けて構成し直す。

通信プロセスは `ShogiBoardQ.exe` の隣に作られ、アプリが AppContainer・ジョブ・子プロセスの禁止を付けて起動する
（`src/network/p2p/peer/peerconfinement_win.cpp`、`protocol/ipc.md` 6.2節）。次の点が Linux・macOS と違う。

- 初めて「接続」したときに、AppContainer のプロファイル `io.github.hnakada123.ShogiBoardQ.peer` を利用者ごとに1回登録する
  （利用者のレジストリと `%LOCALAPPDATA%\Packages` の下の空のフォルダ）
- `shogiboardq-peer.exe` に、その AppContainer の読み取りと実行の許可（ACL）を足す（Program Files の下に置いた場合は足さない）
- `shogiboardq-peer.exe` を直接起動しても動かない（終了コード 3）。Rust の結合試験（`peer/tests/ipc.rs`）は Linux と macOS だけで動き、
  Windows の試験は `tst_p2p_sandbox`・`tst_p2p_endtoend` で行う
- 協力ノード（`shogiboardq-peer --service`）は Windows では動かない
- 配布物では、`shogiboardq-peer.exe` と `libsodium.dll` を `ShogiBoardQ.exe` と同じフォルダに置く（配布スクリプトとインストーラがそうする）。アプリは通信プロセスを自分と同じフォルダから起動する
- 通信プロセスに取り込んだ Rust のライブラリの一覧とライセンスの本文（`resources/licenses/RUST-NOTICES.md`）と、libsodium のライセンスは、アプリに内蔵している（「バージョン情報」）。依存（`Cargo.lock`）を変えたら `python scripts/rust_licenses.py` で作り直す（合っていなければ配布スクリプトが停止する）
- プレイヤー鍵を Windows の資格情報マネージャーに置くには QtKeychain が要る（任意。無ければ、鍵の保管で「OSの鍵の保管庫」を選べず、鍵はパスフレーズで暗号化したファイルに置く）。Qt Online Installer の Qt には入っていないので、`scripts/build-qtkeychain-windows.ps1` が、公式のソース（版と SHA-256 はスクリプトで固定。macOS 用のスクリプトと同じ版）をアプリと同じ Qt で静的ライブラリとしてビルドする。アプリに取り込まれるので、同梱する DLL は増えない
  - 開発用のビルドでは、Developer PowerShell for VS で `.\scripts\build-qtkeychain-windows.ps1 -QtPrefix C:\Qt\6.x.x\msvc2022_64` を実行し（`build-qtkeychain\` に作る）、最後の行に出るオプション（`-DQt6Keychain_DIR=...`）を付けて構成し直す。Debug のアプリに組み込むときは `-BuildType Debug` を付ける（MSVC は Debug と Release で C++ のランタイムが違い、混ぜるとリンクできない）
  - 配布スクリプトは、アプリを構成した Qt で自分でビルドし（`build-qtkeychain-release\`。`-Clean` でも消さずに使い回す）、アプリに組み込めなければ停止する
  - 鍵は、利用者の資格情報マネージャーの「汎用資格情報」に `player-key-v1@ShogiBoardQ` の名前で入る（同じ PC の2人目からのプレイヤーは `player-key-v1@<保存先から決まる語>@ShogiBoardQ`）（「コントロール パネル」の「資格情報マネージャー」の「Windows 資格情報」で見られ、消せる）。利用者のアカウントで動くプログラムは読めるので、守れるのはほかの利用者と、PC の外へ持ち出されたファイルからである
  - QtKeychain（BSD 3-Clause）の著作権表示とライセンスの本文は `resources/licenses/NOTICE*.md` にある。版を上げたら著作権表示を確かめる

---

## 4. 配布パッケージの作成

> **Note:** `scripts/build-windows.ps1` を使用した場合、このセクションの手順は自動実行される。

### 4.1 deploy ディレクトリの作成

exe、翻訳ファイル、詰将棋問題集、Shidare とその定跡、LICENSE を配布用ディレクトリにコピー：

```powershell
mkdir deploy, deploy\Shidare\book, deploy\Shidare\eval, deploy\data\tsumeshogi
copy build\ShogiBoardQ.exe deploy\
copy build\shogiboardq-cli.exe deploy\
copy build\shogiboardq-peer.exe deploy\
copy build\libsodium.dll deploy\
copy build\*.qm deploy\
copy build\Shidare\shidare.exe deploy\Shidare\
copy build\Shidare\book\shidare_book.db deploy\Shidare\book\
copy build\Shidare\eval\shidare.nnue deploy\Shidare\eval\
foreach ($ply in 3,5,7,9,11,13,15,17,19,21,23,25,27,29,31,33,35,37,39,41,43,45,47,49,51,53,55,57,59,61,63,65,67,69) { copy "data\tsumeshogi\tsume_${ply}ply_*.txt" deploy\data\tsumeshogi\ }
copy LICENSE deploy\
```

詰将棋問題集は 3〜69手詰（3・5・7・…・67・69手詰）を1ファイルずつ、合計34ファイル収録する
（`data/tsumeshogi/` に同じ手数の旧版が残っていないこと。スクリプトは複数あると停止する）。
README（ルート・`Shidare/`・`data/tsumeshogi/`）は収録しない。
Shidare の定跡 `shidare_book.db` は、ビルドで `build/Shidare/book/` にコピーされたものを `Shidare/book/` に置く
。
評価関数 `shidare.nnue`（NNUE のモデル。約 105 MB）は `Shidare/eval/` に置く。Git に入らない大きさなので、構成のときに
`-DFETCH_SHIDARE_NNUE=ON` を付けると、Shidare のモデル用リリースから取得して SHA-256 を確かめ、ビルドで `build/Shidare/eval/` に
コピーする（スクリプトは付けて構成する。手作業のときは [3.1](#31-release-ビルド) の構成に付ける。付けないと、手作りの評価関数で動く配布物になる）。
Shidare は実行ファイルの横の `book/` と `eval/` から読むので、ZIP を展開したまま使われる。
ShogiBoardQ は `ShogiBoardQ.exe` の隣の `Shidare\shidare.exe` を内蔵エンジンとして、登録なしで使う。
ソースツリーやビルドフォルダを丸ごとコピーせず、`Shidare/source/` と `licenses/` が
ZIP に含まれていないことを公開前に確認してください。通常ビルドが生成する
`build/licenses/` も Windows ZIP にはコピーしません。

### 4.2 windeployqt で Qt DLL をデプロイ

```powershell
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime deploy\ShogiBoardQ.exe deploy\shogiboardq-cli.exe

# shogiboardq-cli は offscreen プラットフォームで盤面を描画する。windeployqt はコピーしないため追加する
copy C:\Qt\6.12.0\msvc2022_64\plugins\platforms\qoffscreen.dll deploy\platforms\
```

`windeployqt` が自動で行う処理：

1. 依存する Qt DLL（Qt6Core, Qt6Gui, Qt6Widgets, Qt6Network, Qt6Multimedia 等）をコピー
2. Qt プラグイン（platforms/qwindows.dll, imageformats/ 等）をコピー

| オプション | 説明 |
|---|---|
| `--release` | Release ビルド用 DLL をデプロイ |
| `--no-translations` | Qt の翻訳ファイルを除外（アプリ独自の .qm は手動コピー済み） |
| `--no-system-d3d-compiler` | d3dcompiler_47.dll を除外（通常不要） |
| `--no-opengl-sw` | ソフトウェア OpenGL を除外 |
| `--no-compiler-runtime` | `vc_redist.x64.exe` を同梱しない（ランタイム DLL は次の手順で直接コピーする） |

### 4.2.1 MSVC ランタイム DLL のコピー

配布先に Visual C++ 再頒布可能パッケージがなくても起動できるよう、
MSVC ランタイム DLL（`vcruntime140.dll`, `msvcp140.dll` 等）を exe と同じディレクトリに同梱する。
Developer PowerShell for VS では `VCToolsRedistDir` 環境変数がランタイムの配置先を指している：

```powershell
copy "$env:VCToolsRedistDir\x64\Microsoft.VC*.CRT\*.dll" deploy\
```

`Shidare\shidare.exe` は自分と同じディレクトリの DLL しか探さないため、
読み込む3個（`vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140.dll`）だけを `Shidare\` にも置く：

```powershell
foreach ($dll in "vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll") {
    copy "$env:VCToolsRedistDir\x64\Microsoft.VC*.CRT\$dll" deploy\Shidare\
}
```

> windeployqt のデフォルトでは DLL ではなく `vc_redist.x64.exe`（約 18 MB）が同梱されるが、
> 利用者がそれを手動で実行しない限りランタイムは導入されないため、DLL を直接同梱する。

### 4.3 デプロイ後の確認

```powershell
# ディレクトリ構造の確認
tree /F deploy

# 必須 DLL の確認
dir deploy\Qt6Core.dll
dir deploy\Qt6Gui.dll
dir deploy\Qt6Widgets.dll
dir deploy\Qt6Network.dll

# MSVC ランタイム DLL の確認
dir deploy\vcruntime140.dll
dir deploy\vcruntime140_1.dll
dir deploy\msvcp140.dll

# platforms プラグインの確認
dir deploy\platforms\qwindows.dll
dir deploy\platforms\qoffscreen.dll

# SQLite ドライバー（詰将棋の解答履歴の保存に使う）
dir deploy\sqldrivers\qsqlite.dll

# P2P対局の通信プロセスと libsodium
dir deploy\shogiboardq-peer.exe
dir deploy\libsodium.dll

# Shidare・定跡と問題集（34ファイル）
dir deploy\Shidare
dir deploy\Shidare\book\shidare_book.db
dir deploy\Shidare\eval\shidare.nnue
dir deploy\data\tsumeshogi
```

デプロイ後のディレクトリ構造：

```
deploy/
├── ShogiBoardQ.exe                ← 実行ファイル
├── shogiboardq-cli.exe            ← CLI（MCP サーバーが呼び出す）
├── shogiboardq-peer.exe           ← P2P対局の通信プロセス
├── libsodium.dll                  ← libsodium（P2P対局の署名）
├── LICENSE                        ← ライセンス
├── ShogiBoardQ_ja_JP.qm           ← 日本語翻訳
├── ShogiBoardQ_en.qm              ← 英語翻訳
├── ShogiBoardQ_zh_CN.qm           ← 中国語（簡体字）翻訳
├── ShogiBoardQ_zh_TW.qm           ← 中国語（繁体字）翻訳
├── Qt6Core.dll                    ← Qt Core
├── Qt6Gui.dll                     ← Qt GUI
├── Qt6Widgets.dll                 ← Qt Widgets
├── Qt6Network.dll                 ← Qt Network
├── Qt6Multimedia.dll              ← Qt Multimedia（駒音）
├── Qt6Svg.dll                     ← Qt SVG (アイコン用)
├── Qt6Sql.dll                     ← Qt SQL（解答履歴）
├── avcodec-61.dll 等              ← FFmpeg（駒音の再生）
├── vcruntime140.dll               ← MSVC ランタイム
├── vcruntime140_1.dll
├── msvcp140.dll
├── ...                            ← その他の MSVC ランタイム DLL（concrt140.dll 等）
├── Shidare/
│   ├── shidare.exe                ← 内蔵の USI エンジン
│   ├── vcruntime140.dll           ← Shidare 用 MSVC ランタイム（この3個のみ）
│   ├── vcruntime140_1.dll
│   ├── msvcp140.dll
│   ├── book/shidare_book.db       ← Shidare の定跡
│   └── eval/shidare.nnue          ← Shidare の評価関数（NNUE）
├── data/tsumeshogi/
│   ├── tsume_3ply_1000_*.txt      ← 詰将棋問題集（3〜69手詰、各1,000題）
│   ├── ...
│   └── tsume_69ply_1000_*.txt
├── platforms/
│   ├── qwindows.dll               ← Windows プラットフォームプラグイン
│   └── qoffscreen.dll             ← shogiboardq-cli の盤面描画用
├── sqldrivers/
│   ├── qsqlite.dll                ← SQLite（詰将棋の解答履歴）
│   └── ...
├── multimedia/
│   ├── ffmpegmediaplugin.dll      ← 駒音の再生
│   └── windowsmediaplugin.dll
├── imageformats/
│   ├── qsvg.dll                   ← SVG サポート
│   ├── qico.dll                   ← ICO サポート
│   └── ...
├── styles/
│   └── qmodernwindowsstyle.dll    ← Windows スタイル
├── tls/
│   └── qschannelbackend.dll       ← TLS (CSA ネットワーク通信用)
└── networkinformation/
    └── qnetworklistmanager.dll    ← ネットワーク情報
```

> MSVC ランタイム DLL を同梱しているため、配布先で
> [Visual C++ 再頒布可能パッケージ](https://learn.microsoft.com/ja-jp/cpp/windows/latest-supported-vc-redist)のインストールは不要。

### 4.4 動作テスト

deploy フォルダから直接起動してテスト：

```powershell
.\deploy\ShogiBoardQ.exe

# CLI（バージョンと盤面画像の作成）
.\deploy\shogiboardq-cli.exe version
.\deploy\shogiboardq-cli.exe render-board --sfen startpos --output board.png --overwrite

# Shidare（ShogiBoardQ と同じく Shidare のフォルダで起動し、id name Shidare … と
# info string book loaded が返ること）
cmd /c "cd deploy\Shidare && (echo usi& echo isready& echo quit) | .\shidare.exe"
```

> **重要**: テストは Qt の bin ディレクトリが PATH に**含まれない**環境で行うこと。
> PATH に Qt が含まれていると、deploy フォルダの DLL ではなくシステムの DLL が使われてしまい、
> デプロイ漏れを検出できない。

### 4.5 ZIP ファイルの作成

```powershell
Compress-Archive -Path deploy\* -DestinationPath ShogiBoardQ-windows.zip
```

### 4.6 インストーラの作成

配布用ディレクトリの中身を、[Inno Setup 6](https://jrsoftware.org/isinfo.php) で `ShogiBoardQ-windows-setup.exe` に包む。定義は `packaging/windows/shogiboardq.iss`。ZIP と同じファイルを包むだけで、ビルドはしない。`scripts/build-windows.ps1` はインストーラを作らないので、ZIP を作った後に別に実行する。

```powershell
# 初回のみ
winget install --id JRSoftware.InnoSetup

# build\installer\ShogiBoardQ-windows-setup.exe を作る
.\scripts\build-windows-installer.ps1 -DeployDir deploy
```

版番号は配布用ディレクトリの `shogiboardq-cli.exe` から読む。公開済みの ZIP からインストーラだけを作るときは、ZIP を空のフォルダに展開して `-DeployDir` に渡す。

- 既定は利用者ごとのインストール（管理者権限は不要で、`%LOCALAPPDATA%\Programs\ShogiBoardQ` に入る）。最初のダイアログで全ユーザー向け（`Program Files`）も選べる。
- `AppId` は版をまたいで変えない。同じ ID なら、新しい版で上書きして更新される。
- 設定（`%LOCALAPPDATA%\ShogiBoardQ`）はアンインストールしても残る。
- ウィザードの言語は Inno Setup が標準で持つ日本語と英語だけで、中国語の環境では英語で表示される。

---

## 5. GitHub Release での公開

### 5.1 タグの作成

版番号は、リリースする日にだけその日の日付に上げる（[版番号とリリースの運用](versioning.md)）。配布物を作る前に `CMakeLists.txt` の `APP_VERSION` を変えてコミットし、そのコミットから配布物を作ってから、同じコミットに同じ版番号のタグを付ける。タグには `v` を付けない。

```powershell
git tag -a 2026.10.07 -m "ShogiBoardQ 2026.10.07"
git push origin main 2026.10.07
```

### 5.2 GitHub CLI でリリース作成

[GitHub CLI (gh)](https://cli.github.com/) を使用：

```powershell
# インストール
winget install GitHub.cli

# ログイン（初回のみ）
gh auth login
```

リリース作成とアセットのアップロード：

```powershell
gh release create 2026.10.07 `
  --title "ShogiBoardQ 2026.10.07" `
  --notes-file RELEASE_NOTES.md `
  ShogiBoardQ-windows.zip
```

> macOS の ZIP も同時に公開する場合は、アセットを追加：
> ```powershell
> gh release create 2026.10.07 `
>   --title "ShogiBoardQ 2026.10.07" `
>   --notes-file RELEASE_NOTES.md `
>   ShogiBoardQ-windows.zip `
>   ShogiBoardQ-macos.zip
> ```

#### リリースノートの自動生成

リリースノートファイルを用意しない場合、GitHub が自動生成する：

```powershell
gh release create 2026.10.07 `
  --title "ShogiBoardQ 2026.10.07" `
  --generate-notes `
  ShogiBoardQ-windows.zip
```

### 5.3 Web UI からリリース作成（代替）

1. GitHub リポジトリ → **Releases** → **Draft a new release**
2. **Choose a tag** → 新しいタグ（例: `2026.10.07`）を入力して作成
3. **Release title** を入力（例: `ShogiBoardQ 2026.10.07`）
4. **Description** にリリースノートを記入
5. **Attach binaries** に `ShogiBoardQ-windows.zip` をドラッグ＆ドロップ
6. **Publish release** をクリック

### 5.4 リリースノートの書き方（テンプレート）

```markdown
## ShogiBoardQ 2026.10.07

### ダウンロード

| OS | ファイル |
|---|---|
| Windows (64-bit) | `ShogiBoardQ-windows.zip` |
| macOS | `ShogiBoardQ-macos.zip` |
| Linux | `ShogiBoardQ-linux.zip` |

### Windows での起動方法

1. ZIP ファイルを展開
2. `ShogiBoardQ.exe` をダブルクリック

> 初回起動時に「Windows によって PC が保護されました」と表示される場合は、
> 「詳細情報」→「実行」をクリックしてください。

### 変更点

- ...
```

---

## 6. コード署名（オプション）

署名なしでも動作するが、初回起動時に SmartScreen の警告が表示される。

### 6.1 コード署名証明書の取得

コード署名には EV（Extended Validation）コード署名証明書が推奨。
個人開発者向けには OV（Organization Validation）証明書も選択肢。

主なプロバイダ:
- [SignPath Foundation](https://signpath.org/)（OSS プロジェクト向け、無料）
- DigiCert
- Sectigo
- GlobalSign

### 6.2 signtool で署名

```powershell
# Windows SDK に含まれる signtool を使用
signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 `
  /f "certificate.pfx" /p "password" `
  deploy\ShogiBoardQ.exe deploy\shogiboardq-cli.exe deploy\shogiboardq-peer.exe deploy\Shidare\shidare.exe
```

署名は ZIP を作る前に行う。スクリプトを使うときは、`-SkipZip` で deploy フォルダまで作り、署名してから ZIP にする（[4.5](#45-zip-ファイルの作成) の手順）。

### 6.3 署名なしで配布する場合

ユーザーに以下を案内する：

1. ダウンロード後、ZIP を右クリック → プロパティ → 「ブロックの解除」にチェック → OK
2. 展開後、`ShogiBoardQ.exe` を実行
3. SmartScreen の警告が表示された場合、「詳細情報」→「実行」をクリック

---

## 7. トラブルシューティング

### Qt が見つからない

```
CMake Error: Could not find a package configuration file provided by "Qt6"
```

Qt のインストールパスを明示的に指定する：

```powershell
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.12.0\msvc2022_64"
```

### cl.exe が見つからない

Developer PowerShell for VS 2022 を使用していない場合：

スタートメニューから **Developer PowerShell for VS 2022** を起動する。通常の PowerShell から `vcvarsall.bat` を呼んでも、設定された環境変数は PowerShell に残らない。今開いている PowerShell に MSVC の環境を入れるには、Visual Studio に含まれるスクリプトを実行する：

```powershell
# Visual Studio 2022 Community の場合
& "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -SkipAutomaticLocation
```

### windeployqt が見つからない

```powershell
# Qt のインストールパスを確認し、PATH に追加
$env:PATH = "C:\Qt\6.12.0\msvc2022_64\bin;$env:PATH"

# 確認
windeployqt --version
```

### アプリが起動しない（DLL エラー）

```
"Qt6Core.dll が見つかりません" 等のエラー
```

1. `windeployqt` を再実行する
2. 必須 DLL がすべて deploy ディレクトリに存在するか確認：
   ```powershell
   dir deploy\Qt6Core.dll
   dir deploy\Qt6Gui.dll
   dir deploy\Qt6Widgets.dll
   dir deploy\Qt6Network.dll
   dir deploy\platforms\qwindows.dll
   ```

3. MSVC ランタイムが不足している場合：
   - [4.2.1](#421-msvc-ランタイム-dll-のコピー) の手順で MSVC ランタイム DLL を deploy にコピーし直す（同梱していれば、Visual C++ 再頒布可能パッケージのインストールは不要）

### 翻訳が読み込まれない

`.qm` ファイルが exe と同じディレクトリに存在するか確認：

```powershell
dir deploy\*.qm
```

ない場合、ビルドディレクトリから手動コピー：

```powershell
copy build\ShogiBoardQ_ja_JP.qm deploy\
copy build\ShogiBoardQ_en.qm deploy\
copy build\ShogiBoardQ_zh_CN.qm deploy\
copy build\ShogiBoardQ_zh_TW.qm deploy\
```

### 実行ポリシーエラー（PowerShell スクリプト）

```
このシステムではスクリプトの実行が無効になっているため...
```

```powershell
Set-ExecutionPolicy -ExecutionPolicy RemoteSigned -Scope CurrentUser
```

### SmartScreen の警告（署名なし）

配布先ユーザーへの案内：

1. ZIP を右クリック → プロパティ → **ブロックの解除**にチェック → OK
2. ZIP を展開してから実行
3. 「Windows によって PC が保護されました」→ **詳細情報** → **実行**

> ダウンロード数が増えると SmartScreen の信頼度が上がり、警告が表示されにくくなる。
