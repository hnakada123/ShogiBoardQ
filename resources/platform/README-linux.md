# ShogiBoardQ Linux 配布版

ZIP を展開すると、アプリ本体、Shidare USI エンジン、3〜69手詰の詰将棋問題集
（3・5・7・…・67・69手詰の各1,000題、計34,000題）が利用できます。問題集と外部利用向け Shidare は、
ファイル選択画面から選べるよう AppImage の外にも配置しています（内蔵 Shidare は AppImage 内にも同梱しています）。

## 起動

```bash
chmod +x ShogiBoardQ-linux-x86_64.AppImage Shidare/shidare
./ShogiBoardQ-linux-x86_64.AppImage
```

FUSE を利用できない環境では、次のように起動します。

```bash
./ShogiBoardQ-linux-x86_64.AppImage --appimage-extract-and-run
```

## 詰将棋問題集

「詰将棋対局」の「局面集を開く…」から `data/tsumeshogi/` にある
`tsume_3ply_1000_20261001.txt` などを選択してください。
各ファイル名の `3ply` ～ `41ply` が詰み手数です。
詰将棋対局の判定と玉方にはアプリ内蔵の Shidare を使います。

問題集の説明は [data/tsumeshogi/README.md](data/tsumeshogi/README.md)、
詳しい操作方法はリポジトリの [詰将棋対局ガイド](https://github.com/hnakada123/ShogiBoardQ/blob/main/docs/dev/tsume-play.md) を参照してください。

## Shidare

Shidare はアプリ内蔵エンジンとして登録不要でそのまま対局できます。
外部エンジンとして手動登録する場合は、エンジン登録画面で
`Shidare/shidare` を選択してください。実行ファイル名は小文字です。
Shidare は同じフォルダの `book/shidare_book.db` を定跡として使います（エンジン設定の
`BookFile` を `no_book` にすると定跡を使いません）。評価関数は `eval/shidare.nnue` を読むので、
実行ファイルと `book`・`eval` フォルダの位置関係は変えないでください。
詳細は [Shidare/README.md](Shidare/README.md) を参照してください。

## 動作環境とソース

x86_64 Linux の X11 / XWayland 環境向けです。公式の配布版は glibc 2.38 以降と GCC 14 以降の libstdc++
（Ubuntu 24.04 以降、Debian 13、Fedora 40 以降など）で動作します。OpenGL・fontconfig・HarfBuzz は
システムのものを使います（通常のデスクトップには入っています）。動作条件はダウンロード元の
リリースノートでも確認してください。

Qt と同梱ライブラリのライセンス文書は、アプリの「バージョン情報」で参照できます。
AppImage を展開した場合は `squashfs-root/usr/share/licenses/ShogiBoardQ/` にあります。
ビルド手順はリポジトリの [Linux ビルド・リリース手順](https://github.com/hnakada123/ShogiBoardQ/blob/main/docs/dev/linux-build-and-release.md)
を参照してください。
