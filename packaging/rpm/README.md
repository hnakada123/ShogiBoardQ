# Fedora・RHEL 10 系のパッケージ

ShogiBoardQ を dnf でインストールできるパッケージ（`shogiboardq`）にする spec とスクリプトです。
リリースタグのソースを GitHub から取得し、それぞれの環境の Qt 6 でビルドします。

| パッケージ | 入れられる環境 | ビルドする環境 | 利用者向けの手順 |
|---|---|---|---|
| `shogiboardq-<版>-<リリース番号>.fc44.x86_64.rpm` | Fedora 44・45 | `fedora:44` | [INSTALL-fedora.md](INSTALL-fedora.md) |
| `shogiboardq-<版>-<リリース番号>.el10.x86_64.rpm` | RHEL・AlmaLinux・Rocky Linux の 10.3 以降の 10 系 | `almalinux:10` | [INSTALL-rhel10.md](INSTALL-rhel10.md) |

spec は共通ですが、パッケージは別々にビルドします。RHEL 10 系は基準の CPU が x86-64-v3 で、Qt の版も Fedora と違うためです。RHEL 9 系は、Qt と glibc が古いので対応しません。

## ビルド

Docker が必要です。このフォルダで次を実行すると、`out/` に `.rpm` が2つできます。`EXPECTED_COMMIT` にはリリースタグが指すコミットの40桁の番号を渡します（タグが差し替えられていないかを確かめます）。

```bash
mkdir -p out
commit=$(git rev-parse '2027.01.01.1^{commit}')
for image in fedora:44 almalinux:10; do
  docker pull "$image"
  docker run --rm -e EXPECTED_COMMIT="$commit" \
    -v "$PWD:/packaging:ro" -v "$PWD/out:/out" "$image" bash /packaging/build-rpm.sh
done
```

- Fedora 用は必ず Fedora 44 でビルドします（スクリプトはほかの版の Fedora では止まります）。新しい Qt でビルドしたものは古い Qt では動かないので、45 でビルドすると 44 には入れられません。
- RHEL 10 系の libsodium と QtKeychain は EPEL にあります。ビルドにもインストールにも EPEL が要ります。
- タグを付ける前に試すときは、`SHOGIBOARDQ_REPOSITORY` で取得元のリポジトリを替えられます（作業用のタグを付けた手元のリポジトリを `file:///…` で渡す）。

## 配布する ZIP

次のファイルを入れて、`ShogiBoardQ-fedora.zip`（フォルダは `ShogiBoardQ-fedora/`）と `ShogiBoardQ-rhel10.zip`（フォルダは `ShogiBoardQ-rhel10/`）にします。

- その環境の `.rpm`
- `INSTALL.md`（`INSTALL-fedora.md` か `INSTALL-rhel10.md` の名前を変えたもの）
- `build-rpm.sh`、`shogiboardq.spec`
- `LICENSE`（リポジトリのルートのもの）

## 新しい版にする

`shogiboardq.spec` の `Version` を新しいリリースタグにして `Release` を `1%{?dist}` に戻し、`%changelog` に1件足します。同じ版で spec だけを直したときは `Release` を1つ上げます。Shidare の版が変わったら `shidare_version` も直します（違うとビルドが止まります）。2つの手順書の末尾のタグも直します。

次の Fedora に合わせるときは、`build-rpm.sh` の Fedora の版の確認と、`INSTALL-fedora.md` の動作条件・依存関係のエラーの説明も直します。

## インストールされるもの

| 場所 | 内容 |
|---|---|
| `/usr/bin/ShogiBoardQ`、`/usr/bin/shogiboardq-cli` | アプリと CLI（`/usr/lib64/shogiboardq/` の本体へのリンク） |
| `/usr/lib64/shogiboardq/` | 本体と翻訳（日本語・英語・中国語の `.qm`）、P2P対局の通信プロセス（`shogiboardq-peer`） |
| `/usr/lib64/shogiboardq/Shidare/shidare` | 通常対局用の内蔵 USI エンジン Shidare。定跡（`book/shidare_book.db`）と評価関数（`eval/shidare.nnue`）は自動で読み込む |
| `/usr/share/shogiboardq/pieces/` | 標準以外の駒の画像 |
| `/usr/share/shogiboardq/courses/` | 定跡学習のコース |
| `/usr/share/shogiboardq/tsumeshogi/` | 詰将棋問題集（3〜69手詰の34種類、各1,000題） |
| `/usr/share/applications/shogiboardq.desktop`、`/usr/share/icons/hicolor/512x512/apps/shogiboardq.png` | メニューの項目とアイコン |
| `/usr/share/licenses/shogiboardq/` | 「バージョン情報」で表示するライセンス文書 |
