# ShogiBoardQ RHEL 10 系パッケージのインストール手順

Red Hat Enterprise Linux（RHEL）10 と、その互換 OS（AlmaLinux・Rocky Linux など）の dnf でインストールできる ShogiBoardQ のパッケージです。アプリ本体に加えて、CLI（`shogiboardq-cli`）、
USI エンジン Shidare とその定跡・評価関数、詰将棋問題集（3〜69手詰の34種類、各1,000題）が入ります。

Qt は OS のものを使います。AppImage 版のように Qt を同梱していないので、Qt は OS の更新で新しくなります。

## 動作条件

- x86_64 の RHEL・AlmaLinux・Rocky Linux の 10.3 以降の 10 系
- EPEL（Extra Packages for Enterprise Linux）のリポジトリ

P2P対局に使う libsodium と QtKeychain が、OS の標準のリポジトリになく EPEL にあるため、EPEL を有効にしてからインストールします。

RHEL 9 系には入れられません。Fedora には、Fedora 用のパッケージ（`ShogiBoardQ-fedora.zip`）を使ってください。

## インストール

最初に EPEL を有効にします。すでに有効なら、この手順は要りません。

AlmaLinux・Rocky Linux:

```bash
sudo dnf install epel-release
```

RHEL:

```bash
sudo dnf install https://dl.fedoraproject.org/pub/epel/epel-release-latest-10.noarch.rpm
```

次のコマンドで ZIP を展開し、システムを更新してからパッケージを入れます。ファイル名の前の `./` は省略しないでください（省略すると、dnf はファイルではなくパッケージの名前として探します）。

```bash
unzip ShogiBoardQ-rhel10.zip
cd ShogiBoardQ-rhel10
sudo dnf upgrade --refresh
sudo dnf install ./shogiboardq-*.x86_64.rpm
```

パッケージには署名をしていません。ダウンロードしたファイルは、リリースノートに書いてある ZIP の SHA-256 と比べて確かめられます。

```bash
sha256sum ShogiBoardQ-rhel10.zip
```

## 起動

アプリの一覧の「ShogiBoardQ」か、端末の `ShogiBoardQ` コマンドで起動します。

設定は `~/.config/ShogiBoardQ/ShogiBoardQ.ini` に保存します。AppImage 版と同じ場所なので、設定はそのまま引き継がれます。

## 一緒に入るもの

| 場所 | 内容・使い方 |
|---|---|
| `/usr/bin/ShogiBoardQ`、`/usr/bin/shogiboardq-cli` | アプリと CLI（`/usr/lib64/shogiboardq/` の本体へのリンク） |
| `/usr/lib64/shogiboardq/Shidare/shidare` | Shidare（内蔵エンジンとして登録不要で利用可能）。定跡（`book/shidare_book.db`）と評価関数（`eval/shidare.nnue`）は自動で読み込みます |
| `/usr/share/shogiboardq/tsumeshogi/` | 詰将棋問題集。「対局」→「詰将棋対局…」の手数のボタンで開けます |
| `/usr/share/licenses/shogiboardq/` | ライセンス文書。「バージョン情報」からも読めます |

## 日本語の表示と入力

IBus で日本語を入力できます。日本語の入力メソッドが入っていないときは、Anthy を入れて、設定の「キーボード」の入力ソースに日本語を足してください。

```bash
sudo dnf install ibus-anthy
```

日本語の文字が四角（□）で表示されるときは、日本語のフォントを入れてください。

```bash
sudo dnf install google-noto-sans-cjk-vf-fonts
```

## 新しい版にする

新しい版の ZIP を展開し、インストールと同じコマンドを実行します。設定とデータは引き継がれます。

## アンインストール

```bash
sudo dnf remove shogiboardq
```

設定ファイル（`~/.config/ShogiBoardQ/`）とデータ（`~/.local/share/ShogiBoardQ/`）は残ります。

## うまく動かないとき

### インストールすると `nothing provides libsodium.so.26` や `libqt6keychain.so.1` のエラーになる

EPEL が有効になっていません。「インストール」の最初の手順で EPEL を有効にしてから、もう一度インストールしてください。

### インストールすると `nothing provides libQt6Core.so.6(Qt_6.10)` などの依存関係のエラーになる

OS の Qt がこのパッケージより古いときのエラーです。`sudo dnf upgrade --refresh` で 10.3 以降に更新してから、もう一度インストールしてください。

RHEL 9 系では、AppImage 版も glibc が古いため動きません。

### アプリの一覧に出ない

以前に手動で作った `~/.local/share/applications/shogiboardq.desktop` があると、パッケージの項目より優先されます。このファイルを削除してください。

## ソースコードとライセンス

ShogiBoardQ は GPL-3.0 で配布しています（`LICENSE`）。このパッケージはリリースタグ `2027.01.01.1` のソースから、同じフォルダの `build-rpm.sh` と `shogiboardq.spec` でビルドしました。

<https://github.com/hnakada123/ShogiBoardQ/tree/2027.01.01.1>
