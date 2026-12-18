# Linux ビルド・リリース手順

<!-- scripts/docs/build_guide/gen_linux_build.py で生成。本文は texts_linux_build.py を編集する。 -->

公開ページ: https://hnakada123.github.io/ShogiBoardQ/guide/linux-build-and-release.html

ShogiBoardQ を Linux でビルドし、`ShogiBoardQ-linux.zip` を作って GitHub Release で公開する手順。ZIP には AppImage（アプリ本体。内蔵の USI エンジン Shidare を含む）、3〜69手詰（3・5・7・…・67・69手詰）の詰将棋問題集（各1,000題、計34,000題）、外部利用向けの Shidare を収録する。**AppImage 版としてリリースに添付するのはこの ZIP 1個だけ。**

> **配布物の作成は Arch Linux だけに対応している。** AppImage に同梱するライブラリのライセンス文書を pacman で集めるため、Arch Linux の Qt パッケージを使って作る。リリース用は、古い Arch Linux のコンテナで作る（[5.1](#package-run)）。アプリのビルドと開発は、ほかのディストリビューションでもできる。

<a id="contents"></a>

## 目次

1. [前提条件](#requirements)
2. [開発環境のセットアップ](#setup)
3. [ソースの取得とビルド](#build)
4. [Qt のライセンス文書の準備](#qt-notices)
5. [AppImage と ZIP の作成](#package)
6. [GitHub Release での公開](#release)
7. [トラブルシューティング](#troubleshooting)

<a id="requirements"></a>

## 1. 前提条件

| 項目 | 内容 |
|---|---|
| OS | x86_64 の Linux。配布物（AppImage・ZIP）の作成は Arch Linux（リリース用は Docker のコンテナ内の Arch Linux） |
| コンパイラ | C++17 に対応した GCC 9 以降、または Clang 10 以降 |
| CMake | 3.16 以上（Ninja を推奨） |
| Qt | 6.7 以上（Widgets・Network・Concurrent・Multimedia・Sql・LinguistTools）。配布物の作成には SVG のプラグインも必要 |
| Rust・libsodium | P2P対局のビルドに使う。Rust 1.85 以上（cargo）と libsodium 1.0.18 以上（pkg-config で見つける。配布物を作る `build-linux.sh` は 1.0.21 以上を求める）。QtKeychain（Qt 6 版）があれば、プレイヤー鍵を OS の鍵の保管庫に置ける（任意）。`-DENABLE_P2P_PLAY=OFF` で構成すれば、P2P対局なしでビルドでき、どれも要らない |
| Python | Python 3（配布用のスクリプト） |
| Docker | リリース用の配布物をコンテナで作る場合 |
| その他 | Git、curl、file、FUSE 2（AppImage 形式のツールの実行）、ImageMagick（512px を超えるアイコンの縮小） |

配布物を作るときはネットワークに接続できる必要がある。初回に linuxdeploy と appimagetool、AppImage のランタイムをダウンロードするため。

> **glibc について**: AppImage は、ビルドした環境と同じか、より新しい glibc のシステムでしか動かない。最新の Arch Linux でビルドすると glibc 2.43 以降が必要になり、Ubuntu 24.04（glibc 2.39）などで起動できない。そのためリリース用は、2024年7月15日の Arch Linux（glibc 2.39・Qt 6.7.2）に固定したコンテナでビルドする（[5.1](#package-run)）。この AppImage は glibc 2.38 以降と GCC 14 以降の libstdc++ を必要とし、Ubuntu 24.04 以降、Debian 13、Fedora 40 以降などで動く（Fedora 39 は libstdc++ が GCC 13 で動かない）。

> **同梱の Qt 6.7.2 およびライブラリ更新・Ubuntu 24.04 / Qt 6.12 LTS 移行計画（セキュリティ監査 C1・H6・H7・H8・M17）**: コンテナの主要同梱ライブラリ（OpenSSL・curl・brotli・dbus・pcre2・glib2・libsndfile・SQLite 等）は `scripts/linux-container/` でセキュリティ修正済みの版へ差し替えており、EOL 済みの `Qt 6.7.2` の `qtsvg` CVE（`CVE-2025-10728` / `CVE-2026-6210` 等）についてはアプリ側の `SafeSvg` 厳格検証で緩和している。また `scripts/bundled_licenses.py` は Arch (`pacman`) に加えて Debian/Ubuntu (`dpkg`) バックエンドにも対応しており、次期マイルストーンでローカルビルドコンテナ自体も Ubuntu 24.04 / Qt 6.12 LTS ベースへ移行する計画である。

> **同梱の OpenSSL・libcurl について**: コンテナのパッケージの多くは当時の版のままだが、同梱する OpenSSL・libcurl と、libcurl が使う通信のライブラリ（nghttp2・nghttp3・ngtcp2・libssh2）は新しい版に替える（2026年10月時点で OpenSSL 3.6.5・curl 8.23.0。ほかに替えるライブラリは [5.1](#package-run)）。当時の OpenSSL 3.3.1・curl 8.8.0 には、その後の修正（CVE-2024-6119 など）が入っていない。OpenSSL をシステムのものに替えることはできない。同梱の libcurl（Qt Network が読む libproxy が、プロキシの自動設定（PAC）の取得に使う）が OpenSSL 3.5 以降の関数を使うため、OpenSSL 3.0 の Ubuntu 24.04 では起動できなくなる。同梱の OpenSSL には、AppRun の `OPENSSL_CONF` で同梱の設定（`usr/share/ShogiBoardQ/openssl.cnf`）を読ませる。システムの設定はディストリビューションの OpenSSL 向けで、上流の OpenSSL は Fedora の設定（暗号ポリシー）を読めず、通信対局の TLS が使えなくなっていた。

<a id="setup"></a>

## 2. 開発環境のセットアップ

<a id="setup-arch"></a>

### 2.1 Arch Linux と Docker（配布物を作る場合）

リリース用の配布物はコンテナの中でビルドするので、手元には Docker・Git・Python 3 があればよい（Qt などのビルドに使うものはコンテナに入る）。ユーザーを docker グループに入れ、ログインし直す。

```
sudo usermod -aG docker $USER
```

> docker グループのユーザーは、docker を通じて root と同等の操作ができる。

手元の Arch Linux でビルド・開発する場合は、ビルドツールと Arch の Qt パッケージを入れる。fcitx5-qt は、日本語入力（fcitx5）用の入力プラグインを AppImage に同梱するために使う。入っていないと、このプラグインは同梱されない。

```
sudo pacman -S --needed base-devel cmake ninja git curl file python fuse2 imagemagick \
  qt6-base qt6-multimedia qt6-svg qt6-tools fcitx5-qt \
  rust libsodium qtkeychain-qt6
```

rust（cargo）・libsodium・qtkeychain-qt6 は P2P対局に使う。通信プロセス `shogiboardq-peer` は Rust で書かれ、CMake が cargo でビルドする。依存のクレートは、cargo がビルド中に crates.io から取得する（版とハッシュは `Cargo.lock` で固定）。

<a id="setup-other"></a>

### 2.2 ほかのディストリビューション（アプリのビルドのみ）

Ubuntu・Debian や Fedora でも、アプリのビルドと開発はできる。Qt 6.7 以上が必要なので、ディストリビューションの Qt が古い場合は Qt Online Installer で Qt を入れる。

Ubuntu / Debian:

```
sudo apt install build-essential cmake ninja-build git \
  qt6-base-dev qt6-multimedia-dev qt6-tools-dev qt6-tools-dev-tools \
  qt6-l10n-tools libqt6sql6-sqlite libgl1-mesa-dev \
  cargo libsodium-dev pkg-config qtkeychain-qt6-dev
```

Fedora:

```
sudo dnf install gcc-c++ cmake ninja-build git \
  qt6-qtbase-devel qt6-qtmultimedia-devel qt6-qttools-devel \
  qt6-linguist mesa-libGL-devel \
  cargo libsodium-devel pkgconf-pkg-config qtkeychain-qt6-devel
```

cargo・libsodium・QtKeychain は P2P対局に使う。ディストリビューションの Rust が 1.85 より古い場合（Ubuntu 24.04 など）は、[rustup](https://rustup.rs/) で Rust を入れる。P2P対局なしでビルドするなら、これらは入れずに次のように構成する。

```
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_P2P_PLAY=OFF
```

Qt Online Installer で入れた Qt は、CMake の構成時に場所を指定する（例は Qt 6.12.0）。

```
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.0/gcc_64"
```

<a id="setup-check"></a>

### 2.3 インストールの確認

```
cmake --version
g++ --version
qmake6 --version
cargo --version
pkg-config --modversion libsodium
```

<a id="build"></a>

## 3. ソースの取得とビルド

Shidare をサブモジュールとして含めてリポジトリを取得する。サブモジュールがないと、ビルドに必要なファイルが欠ける。

```
git clone --recurse-submodules https://github.com/hnakada123/ShogiBoardQ.git
cd ShogiBoardQ
```

> **2026-11-09 の履歴の書き換えより前に clone したリポジトリでは、`git pull` をしない。** エラーで止まるか、大量のコンフリクトになる。上のコマンドで別のフォルダに clone し直す。古いフォルダを消す前に、push していないコミットや手元の設定を移す。どちらのリポジトリかは `git log -1 --format=%h 2026.11.04` で確かめられる。`376e4362` で始まるか、`2026.11.04` が見つからないエラーになれば古いリポジトリ、`aa9bcc4b` で始まれば新しいリポジトリである。ビルドのフォルダを残すときは、`git fetch origin --tags --force` の後に `git reset --hard origin/main` を実行しても直せる。未コミットの変更と push していないコミットは消える。

取得済みのリポジトリでは、`git submodule update --init --recursive` で記録された版の Shidare を取得する。Release ビルドして起動する。

```
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/ShogiBoardQ
```

テストを実行する場合:

```
cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

ビルドだけを行うなら `./scripts/build-linux.sh --skip-appimage` も使える。

<a id="qt-notices"></a>

## 4. Qt のライセンス文書の準備

AppImage には、使った Qt と同じ版のソースから取り出したライセンス文書と、ソースの取得元の記録を収録する。配布物を作る前に一度準備し、Qt を更新したら作り直す。通常のビルドには不要。

Qt の版は、ビルドする環境で決まる。リリース用のコンテナ（[5.1](#package-run)）の Qt は 6.7.2 なので、Qt 6.7.2 のソース（qt-everywhere）を取得・検証し、文書を `build-container/qt-licenses` に取り出す。SHA-256 は、公式配布サイトでソースと同じ場所にある `.sha256` ファイルで確かめる。

```
curl -fsSL https://download.qt.io/archive/qt/6.7/6.7.2/single/qt-everywhere-src-6.7.2.tar.xz.sha256
```

```
python3 scripts/qt_licenses.py fetch --version 6.7.2 \
  --sha256 0aaea247db870193c260e8453ae692ca12abc1bd841faa1a6e6c99459968ca8a \
  --output build-container/qt-sources
python3 scripts/qt_licenses.py prepare --version 6.7.2 \
  --archive build-container/qt-sources/qt-everywhere-src-6.7.2.tar.xz \
  --sha256 0aaea247db870193c260e8453ae692ca12abc1bd841faa1a6e6c99459968ca8a \
  --source-url https://download.qt.io/archive/qt/6.7/6.7.2/single/qt-everywhere-src-6.7.2.tar.xz \
  --provenance 'Arch Linux packages from the Arch Linux Archive snapshot 2024-07-15: qt6-base 6.7.2-1; qt6-multimedia, qt6-svg 6.7.2-1; qt6-wayland 6.7.2-2. Upstream Qt source plus Arch PKGBUILDs and patches.' \
  --output build-container/qt-licenses
```

`--provenance` には使った Qt の由来（Arch のパッケージの版と、Arch のパッチ・ビルド手順を含むこと）を書く。この内容は `QT-SOURCE.json` に記録され、「バージョン情報」の「ソースコードの入手方法」に表示される。手元の Arch Linux でそのままビルドする場合は、`pacman -Q qt6-base` で確かめた版の文書を `build/qt-licenses` に準備する。

- `prepare` は既存の出力先を上書きしない。作り直すときは新しい出力先を指定する。
- 既定の出力先は、ビルドディレクトリ（コンテナは `build-container`、手元のビルドは `build`）の `qt-licenses`。`--clean` でビルドディレクトリを消す場合は文書をその外に作り、環境変数 `SHOGIBOARDQ_QT_LICENSE_DIR` で指定する。
- 取得した Qt ソースや文書を Release に別添付しない。方針の詳細は [Qt 文書とリリース添付の方針](https://github.com/hnakada123/ShogiBoardQ/blob/main/docs/dev/qt-licensing.md) を参照。

<a id="package"></a>

## 5. AppImage と ZIP の作成

<a id="package-run"></a>

### 5.1 スクリプトの実行

リリース用の配布物は、古い Arch Linux（2024年7月15日の Arch Linux Archive。glibc 2.39・Qt 6.7.2）のコンテナで作る。

> リリース用に作るときは、先に版番号をリリースする日の日付に上げてコミットする（[6章](#release)）。

```
./scripts/build-linux-container.sh
```

> **P2P対局について**: コンテナには、P2P対局の通信プロセスを作る Rust（公式の配布物を SHA-256 で確かめて入れる。当時の Arch の Rust 1.79 ではビルドできないため）と、libsodium・QtKeychain が入っている。通信プロセスが使う Rust のクレートは、cargo がビルド中に crates.io から取得するので、ビルドのたびにネットワークが要る（取得したものは `build-container/cargo-home` に残り、次のビルドで使い回す）。Rust の版を上げるときは、Dockerfile の `RUST_VERSION` と `RUST_SHA256`（公式配布サイトの `.sha256` の値）を書き換える。

- 初回はビルド環境のイメージ（`scripts/linux-container/Dockerfile`、約4GB）を作る。Arch Linux Archive からのダウンロードは遅く、数十分かかる。
- コンテナの中で、自分のユーザーとして `scripts/build-linux.sh` を実行する。ビルドディレクトリは普段の `build` と分けて `build-container` を使い、出力はリポジトリ直下に置く。
- 当時のパッケージに署名した鍵には、その後に期限が切れたものがある。イメージでは、署名を公式の鍵束で確かめたうえで、当時のパッケージを入れる間だけ鍵の信頼度を問わない設定にし、入れ終えたら既定の設定に戻す。
- 同梱する OpenSSL・libcurl と、libcurl が使う通信のライブラリ（nghttp2・nghttp3・ngtcp2・libssh2）、libpng・mpg123・flac・libsndfile・krb5・pcre2・glib2 は、当時の版には修正が入っていないので新しい版に替える。新しい Arch のパッケージを `scripts/linux-container/packages.sha256` の SHA-256 と署名で確かめて入れる。新しい glibc の関数を使う curl は同じ版の Arch の PKGBUILD で、SQLite・libsodium・QtKeychain は SHA-256 で確かめたソースから `scripts/linux-container/` の PKGBUILD で、イメージの中で作り直す。
- 版を上げるときは、手元で新しいパッケージと `.sig` を取得して `pacman-key --verify` で署名を確かめ、`packages.sha256` を書き換える。curl は Arch のタグの PKGBUILD の SHA-256 を Dockerfile の `CURL_PKGVER`・`CURL_PKGBUILD_SHA256` に書く（タグの署名は `curl-signing-key.asc` の鍵で確かめる）。SQLite・libsodium・QtKeychain は Dockerfile の `SQLITE_*`・`LIBSODIUM_*`・`QTKEYCHAIN_*` の版と SHA-256 を書き換える。新しいパッケージが要る glibc の版（`objdump -T` の `GLIBC_` の最大）が 2.38 以下であることを先に確かめ、超えるものはイメージの中で作り直す。`scripts/linux-container/` を変えると、`build-linux-container.sh` がイメージを作り直す。

手元の Arch Linux でそのまま作ることもできる。その場合の AppImage は、手元の glibc（2026年10月時点で 2.43）以降を必要とする。

```
./scripts/build-linux.sh
```

どちらのスクリプトにも、次のオプションを付けられる。

| オプション | 説明 |
|---|---|
| `--skip-appimage` | AppImage・ZIP を作らず、ビルドだけを行う |
| `--clean` | ビルドディレクトリを削除してからビルドする |
| `--help` | ヘルプを表示する |

| 環境変数 | 説明 |
|---|---|
| `SHOGIBOARDQ_BUILD_DIR` | ビルドディレクトリ（既定は `build`。コンテナでは `build-container`） |
| `SHOGIBOARDQ_QT_LICENSE_DIR` | 準備した Qt 文書の場所（既定はビルドディレクトリの `qt-licenses`） |
| `APPIMAGE_EXTRACT_AND_RUN=1` | FUSE を使えない環境で、AppImage 形式のツールを展開して実行する（コンテナでは常に指定） |
| `DOCKER` | コンテナ用。docker コマンド（例: `sudo docker`） |
| `SHOGIBOARDQ_ARCH_SNAPSHOT` | コンテナ用。Arch Linux Archive の日付（既定は `2024/07/15`） |

`build-linux.sh` は次の処理を行う（コンテナでは、その中で同じ処理を行う）。

1. 前提ツールの確認（cmake・python3・cargo・pkg-config と libsodium 1.0.21 以上。ninja を推奨）
2. CMake の構成と Release ビルド（ShogiBoardQ・P2P対局の通信プロセス `shogiboardq-peer`・Shidare）
3. 実行ファイル・翻訳ファイル・Shidare とその定跡と、3〜69手詰の問題集（各手数1ファイル）の確認
4. linuxdeploy・Qt プラグイン・appimagetool・AppImage のランタイムのダウンロード（初回のみ。ビルドディレクトリに保存）。使う前に `build-linux.sh` に書いた SHA-256 と照らし合わせる。どれも上流が差し替える continuous 版なので、差し替えられると一致せずに止まる。そのときは上流のリリースの digest と変更を確かめてから値を更新する
5. AppDir の作成と AppImage の生成（実行に必要なファイルと、Qt・同梱ライブラリのライセンス文書）
6. AppImage・問題集・Shidare を含む ZIP の作成

出力はリポジトリ直下の `ShogiBoardQ-linux-x86_64.AppImage` と `ShogiBoardQ-linux.zip`。作業用のディレクトリは、ビルドディレクトリの `AppDir` と `ShogiBoardQ-linux/`。

<a id="appimage"></a>

### 5.2 AppImage の中身

AppImage には、アプリの起動と動作に必要なファイルとライセンス文書だけを収録する。

```
ShogiBoardQ-linux-x86_64.AppImage
└── （展開時）
    ├── AppRun                          ← 同梱の Qt と、同梱の OpenSSL の設定だけを使って起動する
    ├── shogiboardq.desktop
    ├── shogiboardq.png
    └── usr/
        ├── bin/
        │   ├── ShogiBoardQ             ← 実行ファイル
        │   ├── shogiboardq-peer        ← P2P対局の通信プロセス
        │   ├── Shidare/
        │   │   ├── shidare             ← 内蔵の USI エンジン
        │   │   └── book/shidare_book.db   ← Shidare の定跡
        │   ├── qt.conf                 ← Qt プラグインの検索先
        │   └── ShogiBoardQ_{ja_JP,en,zh_CN,zh_TW}.qm   ← アプリの翻訳（4言語）
        ├── lib/                        ← Qt と依存ライブラリ
        ├── plugins/
        │   ├── platforms/libqxcb.so            ← X11
        │   ├── imageformats/libqsvg.so, libqjpeg.so, libqico.so
        │   ├── iconengines/libqsvgicon.so
        │   ├── platforminputcontexts/          ← 日本語入力（compose・fcitx5・ibus）
        │   ├── platformthemes/libqxdgdesktopportal.so
        │   ├── sqldrivers/libqsqlite.so        ← 詰将棋の解答履歴・解析キャッシュ
        │   └── tls/libqopensslbackend.so       ← 通信対局の TLS 接続（OpenSSL）
        └── share/
            ├── applications/, icons/
            ├── ShogiBoardQ/openssl.cnf ← 同梱の OpenSSL が読む設定（空。システムの設定は読まない）
            └── licenses/ShogiBoardQ/
                ├── NOTICE*.md, SOURCE_CODE*.md, GPL-3.0.txt, LGPL-3.0.txt
                ├── RUST-NOTICES.md             ← 通信プロセスの Rust のライブラリの文書
                ├── QT-NOTICES.md, qt/          ← 同梱する Qt モジュールの文書
                ├── QT-SOURCE.json, BUILD.json  ← Qt の取得元・ビルド時の版
                └── THIRD-PARTY-NOTICES.md, third-party/   ← Qt 以外の同梱ライブラリの文書
```

- P2P対局の通信プロセス `shogiboardq-peer` は `usr/bin/` に置く（アプリが実行ファイルと同じフォルダから起動する）。アプリがリンクする libsodium と QtKeychain は、依存ライブラリとして `usr/lib/` に入る（QtKeychain が使う libsecret は、実行時にシステムのものを読み込む）。通信プロセスに取り込んだ Rust のライブラリ（約250クレート）の一覧とライセンスの本文は `RUST-NOTICES.md` にあり、アプリにも内蔵している（「バージョン情報」の「P2P対局のライブラリのライセンス一覧」）。この文書は `scripts/rust_licenses.py` が `Cargo.lock` から作ってリポジトリに置くもので、合っていなければ `build-linux.sh` が止まる。
- 内蔵の USI エンジン Shidare と定跡を `usr/bin/Shidare/` に入れる（NNUE のモデル `build/Shidare/eval/shidare.nnue` があれば `eval/` も）。アプリが実行ファイルと同じフォルダの `Shidare/` から起動するので、エンジンを登録しなくても対局・検討・棋譜解析に使える。詰将棋の探索（Shidare の `shidare_tsume`）はアプリ本体に組み込まれている。
- 問題集・説明書・問題集の検証記録（`validation_*.json`）は入れない。アプリはこれらを AppImage 内から読まず、利用者もファイル選択できないため、ZIP の外部ファイルとしてだけ配布する。
- linuxdeploy が配置する Qt 標準の翻訳（`usr/translations/`）は使わないので削除する。標準ダイアログの日本語・中国語訳は実行ファイルに内蔵し、アプリの翻訳は `usr/bin/` から読む。
- 使わないプラグイン（OpenGL 連携の `xcbglintegrations`、GIF 画像）は入れない。OpenGL を使う画面部品がないため。
- `tls` は、CSA 通信対局の「TLS（暗号化）」接続に使う OpenSSL バックエンド（`libqopensslbackend.so`）だけを入れる。libssl・libcrypto は依存ライブラリとして同梱される。HTTPS などの通信はしない。
- Qt のライセンス文書は、同梱する Qt モジュール（qtbase・qtmultimedia・qtsvg・qttranslations・qtwayland）の分と、それらが参照する文書だけを入れる（`scripts/qt_licenses.py`）。WebEngine など配布しないモジュールの文書は入れない。
- Qt 以外の同梱ライブラリ（glib・PulseAudio・OpenSSL・fcitx5-qt など約50パッケージ）は、`scripts/bundled_licenses.py` が元のパッケージを pacman で調べ、ライセンス本文を `third-party/` に、版・ライセンス・ソースの取得先の一覧を `THIRD-PARTY-NOTICES.md` に入れる。どちらも「バージョン情報」の「Qt 内の第三者ライセンス一覧」「同梱ライブラリのライセンス一覧」で表示される。

<a id="zip"></a>

### 5.3 ZIP の中身

ZIP には次のファイルを配置する。問題集と外部利用向けの Shidare は、ZIP を展開すればすぐファイル選択できる。

| 元ファイル | ZIP 内の配置先 |
|---|---|
| `ShogiBoardQ-linux-x86_64.AppImage` | `ShogiBoardQ-linux/` |
| `resources/platform/README-linux.md` | `ShogiBoardQ-linux/README.md` |
| `LICENSE` | `ShogiBoardQ-linux/LICENSE` |
| `build/Shidare/shidare` | `ShogiBoardQ-linux/Shidare/shidare` |
| `build/Shidare/book/shidare_book.db` | `ShogiBoardQ-linux/Shidare/book/shidare_book.db` |
| `Shidare/README.md` | `ShogiBoardQ-linux/Shidare/README.md` |
| `data/tsumeshogi/tsume_{3,5,7,…,67,69}ply_*.txt`, `data/tsumeshogi/README.md` | `ShogiBoardQ-linux/data/tsumeshogi/` |

```
ShogiBoardQ-linux.zip
└── ShogiBoardQ-linux/
    ├── ShogiBoardQ-linux-x86_64.AppImage
    ├── README.md
    ├── LICENSE
    ├── Shidare/
    │   ├── shidare
    │   ├── book/shidare_book.db   ← Shidare の定跡
    │   └── README.md
    └── data/tsumeshogi/
        ├── tsume_{3,5,7,…,67,69}ply_1000_*.txt   ← 34ファイル（各1,000題）
        └── README.md
```

- 問題集は内容を変更せずにコピーする。アプリに内蔵した監査記録とハッシュが一致するため、読み込み時に検証済みの手数と手順を再利用できる。
- `data/tsumeshogi/` には各手数の問題集を1ファイルだけ置く（git で追跡しているのは 3〜13手詰が現行の20261001版、15〜31手詰が20261127版、33〜41手詰が20261203版、43〜51手詰が20261204版、53〜61手詰が20261206版、63〜69手詰が20261209版で、ZIP には34ファイルすべてを同梱する）。同じ手数のファイルが複数あると、スクリプトはエラーで止まる。
- Shidare は `strip` してから配置する。定跡 `shidare_book.db` はビルドで `build/Shidare/book/` にコピーされたものを `Shidare/book/` に置く（NNUE のモデルがあれば `Shidare/eval/` も）。Shidare は実行ファイルの横の `book/` から定跡を読む。ZIP の外部ファイルには `docs/`・`validation_*.json`・`licenses/` を入れない。ライセンス文書は AppImage 内にある。

利用者は次のように起動する。詰将棋対局の「局面集を開く…」で `data/tsumeshogi/` の問題集を選ぶ。内蔵の Shidare は登録しなくても使える。外部エンジンとして登録するときは `Shidare/shidare` を選ぶ。

```
unzip ShogiBoardQ-linux.zip
cd ShogiBoardQ-linux
chmod +x ShogiBoardQ-linux-x86_64.AppImage Shidare/shidare
./ShogiBoardQ-linux-x86_64.AppImage
```

<a id="test"></a>

### 5.4 動作確認

```
# 起動
./ShogiBoardQ-linux-x86_64.AppImage

# 展開して中身を確かめる（内蔵の Shidare が起動でき、定跡があり、Qt 標準の翻訳が入っていないこと）
./ShogiBoardQ-linux-x86_64.AppImage --appimage-extract
ls squashfs-root/usr/bin/ squashfs-root/usr/plugins/*/
ls squashfs-root/usr/share/licenses/ShogiBoardQ/THIRD-PARTY-NOTICES.md
squashfs-root/usr/bin/shogiboardq-peer --version
squashfs-root/usr/bin/Shidare/shidare --version
test -f squashfs-root/usr/bin/Shidare/book/shidare_book.db && test ! -e squashfs-root/usr/translations && echo OK

# 必要な glibc の版
find squashfs-root/usr -type f \( -name '*.so*' -o -name ShogiBoardQ -o -name shogiboardq-peer -o -name shidare \) \
  -exec objdump -T {} + 2>/dev/null \
  | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1

# ZIP の Shidare が USI エンジンとして応答すること
unzip -o -q ShogiBoardQ-linux.zip -d /tmp/zipcheck
printf 'usi\nisready\nquit\n' | /tmp/zipcheck/ShogiBoardQ-linux/Shidare/shidare

# ZIP が 41 ファイル（NNUE のモデルを入れたときは 42 ファイル）の構成どおりで、破損がないこと
python3 -m zipfile -l ShogiBoardQ-linux.zip
python3 -m zipfile -t ShogiBoardQ-linux.zip
```

必要な glibc の版が、コンテナでビルドした場合は `GLIBC_2.38` 以下であることを確かめる。AppImage は、OpenGL（libEGL・libOpenGL）・fontconfig・HarfBuzz・wayland-client をシステムのものを使う（通常のデスクトップには入っている）。

> AppRun は起動の前に `LD_LIBRARY_PATH` を消すので、システムの Qt のライブラリは読み込まれない。できれば Ubuntu 24.04 など別の環境でも、日本語・英語・中国語の切り替え、駒の SVG、駒音、詰将棋の履歴の保存、「バージョン情報」のライセンス一覧を確認する。

<a id="release"></a>

## 6. GitHub Release での公開

版番号は、リリースする日にだけその日の日付に上げる。配布物を作る前に `CMakeLists.txt` の `APP_VERSION` を変えてコミットし、そのコミットから配布物を作る。同じ日の2回目以降のリリースは `2026.10.07.1` のように4つ目の番号を付ける。タグ（`v` は付けない）と Release 名にはこの版番号を使う。詳しくは[版番号とリリースの運用](https://github.com/hnakada123/ShogiBoardQ/blob/main/docs/dev/versioning.md)を参照。

この手順で作る Linux の添付は `ShogiBoardQ-linux.zip` で、ファイル名は版によらず同じにする。Arch Linux・Ubuntu のパッケージを入れた `ShogiBoardQ-arch-linux.zip`・`ShogiBoardQ-ubuntu.zip` は、`packaging/arch`・`packaging/ubuntu` の手順で別に作る。

```
git tag -a 2026.10.07 -m "ShogiBoardQ 2026.10.07"
git push origin main 2026.10.07
gh release create 2026.10.07 --title "ShogiBoardQ 2026.10.07" \
  --notes-file RELEASE_NOTES.md ShogiBoardQ-linux.zip
```

ほかの OS の配布物を先に公開している場合は、既存のリリースに追加する。

```
gh release upload 2026.10.07 ShogiBoardQ-linux.zip
```

- 添付するファイルは名前で指定する。作業フォルダ全体や `build/` のファイルをアップロードしない。
- Qt のソース、`QT-SOURCE.json`、チェックサム、SBOM などは別に添付しない。ライセンス文書とソースの入手方法は AppImage 内にある。
- 公開後に添付ファイルの一覧を確かめる。GitHub が自動で表示する Source code のリンクは、手動の添付とは別のもの。

リリースノートには、Linux での起動方法と動作条件（必要な glibc の版など）を書く。

```
### Linux での起動方法

1. ShogiBoardQ-linux.zip をダウンロードして展開する
2. chmod +x ShogiBoardQ-linux-x86_64.AppImage Shidare/shidare
3. ./ShogiBoardQ-linux-x86_64.AppImage

動作条件: x86_64 の Linux、glibc 2.38 以降・GCC 14 以降の libstdc++（Ubuntu 24.04 以降、Debian 13、Fedora 40 以降など）
FUSE がない場合は --appimage-extract-and-run を付けて起動できます。
```

> リポジトリの [release.yml](https://github.com/hnakada123/ShogiBoardQ/blob/main/.github/workflows/release.yml) は `v` で始まるタグや手動実行で3つの OS をビルドするが、Linux のジョブは Ubuntu で動く。同梱ライブラリの文書の収集が Ubuntu に対応するまでは Linux の配布物を作れないため、現在は Arch Linux のコンテナで作った ZIP を手動で添付する。

<a id="troubleshooting"></a>

## 7. トラブルシューティング

<a id="ts-qt"></a>

### Qt が見つからない

```
Could not find a package configuration file provided by "Qt6"
```

Qt 6.7 以上と必要なモジュールが入っているか確かめる。Qt Online Installer の Qt は `-DCMAKE_PREFIX_PATH` で指定する。Qt や CMake のジェネレーターを替えたときは、新しい build ディレクトリでやり直す。

<a id="ts-p2p"></a>

### P2P対局に要るものが見つからない

```
P2P play: a Rust toolchain (cargo, Rust 1.85 or later) was not found.

    Install Rust from https://rustup.rs/ or from your package manager.
    To build without P2P play, configure with -DENABLE_P2P_PLAY=OFF.
```

P2P対局は既定で有効なので、構成に Rust（cargo）と libsodium が要る。メッセージに出たものを入れる（[2章](#setup)）。ディストリビューションの Rust が 1.85 より古ければ rustup で入れる。P2P対局なしでビルドするなら `-DENABLE_P2P_PLAY=OFF` を付ける。以前に P2P対局なしで構成した build ディレクトリは、設定が残っていて無効のままになる。有効にするには `-DENABLE_P2P_PLAY=ON` を付けて構成し直す。

<a id="ts-submodule"></a>

### Shidare のソースがない

リポジトリ直下で `git submodule update --init --recursive` を実行する。

<a id="ts-tsume"></a>

### 問題集が複数あると表示されて止まる

```
==> ERROR: 5手詰の問題集が複数あります: data/tsumeshogi/tsume_5ply_1000_20260926.txt data/tsumeshogi/tsume_5ply_1000_20261001.txt
```

`data/tsumeshogi/` に旧版の問題集が残っている。各手数1ファイルになるよう、使わない版を削除する。

<a id="ts-qt-notices"></a>

### Qt の文書の検証で止まる

```
Qt license preparation failed: Qt version mismatch: build=6.7.2, source=6.11.2
Qt license preparation failed: Qt notices are missing. See docs/dev/qt-licensing.md; set SHOGIBOARDQ_QT_LICENSE_DIR to prepared matching notices.
```

ビルドに使った Qt と同じ版の文書を準備する（[4章](#qt-notices)）。コンテナの Qt は 6.7.2、手元の Arch Linux のQt は `pacman -Q qt6-base` の版。失敗を無視して配布しない。

<a id="ts-bundled"></a>

### 同梱ライブラリの文書の収集で止まる

```
Bundled library notices failed: Bundled library notices need pacman (Arch Linux); other distributions are not supported yet
Bundled library notices failed: Cannot find the system file of lib/libQt6Core.so.6
Bundled library notices failed: No license text for bundled package fcitx5-qt (GPL)
```

- 配布物は Arch Linux で、Arch の Qt パッケージを使って作る。Qt Online Installer の Qt など、pacman のパッケージに含まれないライブラリが AppImage に入ると、元のパッケージを特定できずに止まる。
- `No license text for …` は、ライセンス本文が見つからないパッケージがあることを示す。古いリポジトリではライセンス欄が正式な形式（SPDX）でないことがあるので、`scripts/bundled_licenses.py` の `LICENSE_OVERRIDES` に上流の表記を加える。パッケージにない文書（著作権表示付きの本文など）は `scripts/license-texts/<パッケージ名>/` に置く。

<a id="ts-docker"></a>

### docker を使えない

```
permission denied while trying to connect to the docker API at unix:///var/run/docker.sock
```

ユーザーを docker グループに入れてログインし直す（`sudo usermod -aG docker $USER`）。または環境変数 `DOCKER="sudo docker"` を指定する。

<a id="ts-linuxdeploy"></a>

### linuxdeploy が起動しない

```
dlopen(): error loading libfuse.so.2
```

`fuse2` を入れるか、`APPIMAGE_EXTRACT_AND_RUN=1 ./scripts/build-linux.sh` で実行する。

<a id="ts-fuse"></a>

### AppImage が起動しない（FUSE）

```
AppImages require FUSE to run.
```

FUSE 2 を入れるか、`--appimage-extract-and-run` を付けて起動する。

```
./ShogiBoardQ-linux-x86_64.AppImage --appimage-extract-and-run
```

<a id="ts-glibc"></a>

### glibc の版が足りない

```
version `GLIBC_2.38' not found
```

起動したシステムの glibc が、ビルドした環境より古い。リリース用はコンテナでビルドする（[5.1](#package-run)）。それでも足りない場合は、glibc がより新しいディストリビューションで使う（[前提条件](#requirements)の glibc の説明を参照）。

<a id="ts-libs"></a>

### システムのライブラリが見つからない

```
error while loading shared libraries: libOpenGL.so.0: cannot open shared object file: No such file or directory
```

AppImage に同梱しないライブラリ（OpenGL・fontconfig・HarfBuzz・wayland-client）がシステムに入っていない。Ubuntu / Debian の例:

```
sudo apt install libegl1 libopengl0 libfontconfig1 libharfbuzz0b libwayland-client0
```

<a id="ts-xcb"></a>

### xcb プラットフォームプラグインを読み込めない

```
qt.qpa.plugin: Could not load the Qt platform plugin "xcb"
```

X11 関連のライブラリが足りない。Ubuntu / Debian、Fedora、Arch Linux の順に例を示す。

```
sudo apt install libxcb-cursor0 libxcb-xinerama0
sudo dnf install xcb-util-cursor xcb-util-wm xcb-util-keysyms
sudo pacman -S xcb-util-cursor xcb-util-wm xcb-util-keysyms
```

<a id="ts-im"></a>

### 日本語を入力できない

AppImage は X11 用の表示プラグインだけを同梱しているので、Wayland のデスクトップでも XWayland 経由で動く。環境変数 `QT_IM_MODULE` が未設定だと、日本語入力のプラグインが選ばれない。fcitx5 を使っている場合は `QT_IM_MODULE=fcitx`、IBus の場合は `QT_IM_MODULE=ibus` を付けて起動する。

```
QT_IM_MODULE=fcitx ./ShogiBoardQ-linux-x86_64.AppImage
```

<a id="ts-translations"></a>

### 翻訳が読み込まれない

`.qm` ファイルが実行ファイルと同じ `usr/bin/` にあるか確かめる。

```
./ShogiBoardQ-linux-x86_64.AppImage --appimage-extract
ls squashfs-root/usr/bin/*.qm
```
