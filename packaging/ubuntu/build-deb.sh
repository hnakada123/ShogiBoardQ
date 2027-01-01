#!/bin/bash
#
# ShogiBoardQ を Ubuntu のパッケージ（.deb）にする。リリースタグのソースを、Ubuntu の Qt 6 でビルドする。
#
# Ubuntu 26.04 の素のコンテナの中で root として実行する（手順は README.md）:
#   mkdir -p out
#   docker run --rm -v "$PWD:/packaging:ro" -v "$PWD/out:/out" ubuntu:26.04 bash /packaging/build-deb.sh
#
# 26.04 でビルドしたパッケージは 26.04.1 LTS と 26.10 の両方に入る。新しい Qt でビルドしたものは古い Qt では
# 動かないので、必ず古い方の 26.04 でビルドする。P2P対局の libsodium は、共有ライブラリの名前が 26.04（libsodium23）と
# 26.10（libsodium26）で違うので、静的にリンクする（パッケージは libsodium に依存しない）。
#
# 配置:
#   /usr/lib/shogiboardq/          ShogiBoardQ・shogiboardq-cli の本体と翻訳（.qm）、P2P対局の通信プロセス
#                                  shogiboardq-peer。アプリは実行ファイルと同じフォルダの .qm と通信プロセスを
#                                  使うため、ここにまとめる
#   /usr/bin/ShogiBoardQ           本体へのリンク（shogiboardq-cli も同じ）
#   /usr/lib/shogiboardq/Shidare/  通常対局用の USI エンジン Shidare と定跡（book/）・評価関数（eval/）
#   /usr/share/shogiboardq/pieces/      同梱の追加駒画像（標準の駒は実行ファイルに内蔵）
#   /usr/share/shogiboardq/tsumeshogi/  詰将棋問題集（3〜69手詰、各1,000題）
#   /usr/share/licenses/shogiboardq/    「バージョン情報」で表示するライセンス文書
set -euo pipefail

pkgname=shogiboardq
pkgver=2027.01.01.1
pkgrel=1
maintainer='hnakada123 <hnakada123@gmail.com>'

. /etc/os-release
if [ "$VERSION_ID" != 26.04 ]; then
  echo "Ubuntu 26.04 の中で実行してください（今は $VERSION_ID）" >&2
  exit 1
fi

srcdir=/src/ShogiBoardQ
builddir=/build
pkgdir=/pkg

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends \
  build-essential ca-certificates cmake dpkg-dev git ninja-build libgl-dev \
  qt6-base-dev qt6-multimedia-dev qt6-svg-dev \
  qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools linguist-qt6 qt6-translations-l10n \
  cargo rustc libsodium-dev pkg-config qtkeychain-qt6-dev
# cargo・rustc・libsodium-dev・qtkeychain-qt6-dev は P2P対局に使う（通信プロセス shogiboardq-peer は Rust。依存の
# クレートは cargo がビルド中に crates.io から取得する。版とハッシュは Cargo.lock で固定）

# CVE-2025-69277 を直した libsodium であることを確認してから静的リンク用に .so を外す。上流の 1.0.21 以降のほか、
# 修正を取り込んだ Debian・Ubuntu の 1.0.18（1.0.18-2 以降。changelog の「Backport security fix for CVE-2025-69277」）も
# 受け付ける。Ubuntu 26.04 の libsodium-dev は 1.0.18-2
libsodium_package_version=$(dpkg-query -f '${source:Version}' -W libsodium-dev)
if ! pkg-config --exists 'libsodium >= 1.0.21' \
   && ! { dpkg --compare-versions "$libsodium_package_version" ge 1.0.18-2 \
          && dpkg --compare-versions "$libsodium_package_version" lt 1.0.19~; }; then
  echo "CVE-2025-69277 を直した libsodium（1.0.21 以降か、Debian・Ubuntu の 1.0.18-2 以降の 1.0.18）が必要です" \
       "（現在: $(pkg-config --modversion libsodium 2>/dev/null || echo 未検出)、パッケージ ${libsodium_package_version:-未検出}）" >&2
  exit 1
fi
libsodium_built_using=$(dpkg-query -f '${source:Package} (= ${source:Version})' -W libsodium-dev)

# libsodium は静的にリンクする（ファイルの先頭の説明）。このコンテナの中だけで共有ライブラリへのリンク libsodium.so を
# 消すと、CMake（pkg-config の IMPORTED_TARGET）は同じフォルダの libsodium.a を見つける
rm "$(pkg-config --variable=libdir libsodium)/libsodium.so"

if [[ ! "$pkgver" =~ ^[0-9A-Za-z][0-9A-Za-z._-]*$ ]]; then
  echo "不正なバージョン形式です: $pkgver" >&2
  exit 1
fi
git clone --depth 1 --branch "$pkgver" --recurse-submodules --shallow-submodules \
  https://github.com/hnakada123/ShogiBoardQ.git "$srcdir"
if [ -n "${EXPECTED_COMMIT:-}" ]; then
  if [[ ! "$EXPECTED_COMMIT" =~ ^[0-9a-f]{40}$ ]]; then
    echo "EXPECTED_COMMIT は40桁の小文字 SHA-1 を指定してください: $EXPECTED_COMMIT" >&2
    exit 1
  fi
  actual_commit=$(git -C "$srcdir" rev-parse HEAD)
  if [ "$actual_commit" != "$EXPECTED_COMMIT" ]; then
    echo "チェックアウトしたコミットが期待値と一致しません: got=$actual_commit expected=$EXPECTED_COMMIT" >&2
    exit 1
  fi
elif [ "${SHOGIBOARDQ_ALLOW_UNPINNED:-0}" != "1" ]; then
  echo "タグ差し替え対策のため EXPECTED_COMMIT（40桁 SHA-1）の指定が既定で必須です（明示的に省略する場合は SHOGIBOARDQ_ALLOW_UNPINNED=1 を設定してください）" >&2
  exit 1
fi
if git -C "$srcdir" submodule status | grep -q '^[+-U]'; then
  echo "サブモジュールのコミット不一致が検出されました" >&2
  exit 1
fi

# FETCH_SHIDARE_NNUE: Shidare の評価関数（NNUE のモデル。約 105 MB）を Shidare のモデル用リリースから取得し、
# サブモジュールが記録する SHA-256 を確かめる
cmake -B "$builddir" -S "$srcdir" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr \
  -DCMAKE_INSTALL_BINDIR=lib/$pkgname \
  -DBUILD_TESTING=OFF \
  -DENABLE_P2P_DOCS_AUTOMATION=OFF \
  -DENABLE_P2P_PEER_OVERRIDE=OFF \
  -DFETCH_SHIDARE_NNUE=ON \
  -Wno-dev
cmake --build "$builddir"

DESTDIR="$pkgdir" cmake --install "$builddir"
# P2P対局の通信プロセスと同梱の追加駒が入っていないパッケージを作らない
test -x "$pkgdir/usr/lib/$pkgname/shogiboardq-peer"
test -f "$pkgdir/usr/share/$pkgname/pieces/deep_ebony/Sente_fu45.svg"
test -f "$pkgdir/usr/share/$pkgname/pieces/picture_sushi/sente_fu.png"
test -f "$pkgdir/usr/share/$pkgname/pieces/fonts/YujiSyuku-Regular.ttf"
test -f "$pkgdir/usr/share/$pkgname/pieces/fonts/YujiSyuku-OFL.txt"
test -f "$pkgdir/usr/share/$pkgname/courses/castle_mino/course.json"
test -f "$pkgdir/usr/share/$pkgname/courses/castle_mino/i18n/ja.json"

libdir="$pkgdir/usr/lib/$pkgname"
install -d "$pkgdir/usr/bin"
ln -s "../lib/$pkgname/ShogiBoardQ" "$pkgdir/usr/bin/ShogiBoardQ"
ln -s "../lib/$pkgname/shogiboardq-cli" "$pkgdir/usr/bin/shogiboardq-cli"

# ライセンス文書はパッケージ名のフォルダに置き、「バージョン情報」が探す licenses/ からリンクする。
# /usr/share/doc は最小構成の Ubuntu では入らないことがあるので、ここには置かない
mv "$pkgdir/usr/share/licenses/ShogiBoardQ" "$pkgdir/usr/share/licenses/$pkgname"
ln -s "../../share/licenses/$pkgname" "$libdir/licenses"

# Shidare は実行ファイルの横の book/shidare_book.db（定跡）と eval/shidare.nnue（評価関数）を読む
install -Dm755 "$builddir/Shidare/shidare" "$libdir/Shidare/shidare"
install -Dm644 "$builddir/Shidare/book/shidare_book.db" "$libdir/Shidare/book/shidare_book.db"
install -Dm644 "$builddir/Shidare/eval/shidare.nnue" "$libdir/Shidare/eval/shidare.nnue"
install -Dm644 "$srcdir/Shidare/README.md" "$libdir/Shidare/README.md"

# タグが追跡している問題集をすべて入れる（各手数1ファイル。33〜69手詰は 2026.12.01 より後のタグから）
install -Dm644 -t "$pkgdir/usr/share/$pkgname/tsumeshogi" \
  "$srcdir"/data/tsumeshogi/tsume_*ply_1000_*.txt \
  "$srcdir/data/tsumeshogi/README.md"

strip --strip-unneeded "$libdir/ShogiBoardQ" "$libdir/shogiboardq-cli" "$libdir/shogiboardq-peer" \
  "$libdir/Shidare/shidare"

# Qt の非公開 API を使うと、Qt の版が変わると動かなくなり、26.10 に入れられない
if objdump -T "$libdir/ShogiBoardQ" "$libdir/shogiboardq-cli" | grep -q 'PRIVATE_API'; then
  echo 'Qt の非公開 API のシンボルを使っています' >&2
  exit 1
fi
# libsodium の共有ライブラリに依存すると 26.10 に入れられない
if objdump -p "$libdir/ShogiBoardQ" "$libdir/shogiboardq-cli" "$libdir/shogiboardq-peer" | grep -q 'NEEDED.*libsodium'; then
  echo 'libsodium の共有ライブラリにリンクしています' >&2
  exit 1
fi

docdir="$pkgdir/usr/share/doc/$pkgname"
install -d "$docdir"
cat > "$docdir/copyright" <<EOF
ShogiBoardQ

Source: https://github.com/hnakada123/ShogiBoardQ/tree/$pkgver
Copyright (C) hnakada123 and contributors

ShogiBoardQ is distributed under the GNU General Public License version 3.
Individual files retain their own notices and licenses.

On Debian and Ubuntu systems, the complete text of the GNU General Public
License version 3 is in /usr/share/common-licenses/GPL-3.

The license documents shown in the About dialog are in
/usr/share/licenses/$pkgname/.

This package statically links libsodium for P2P games. The copyright file of
libsodium in Ubuntu follows.

EOF
cat /usr/share/doc/libsodium-dev/copyright >> "$docdir/copyright"

released=$(date -R -d "@$(git -C "$srcdir" log -1 --format=%ct)")
gzip -9n > "$docdir/changelog.Debian.gz" <<EOF
$pkgname ($pkgver-$pkgrel) stable; urgency=medium

  * Package of the release tag $pkgver.

 -- $maintainer  $released
EOF

# dpkg-shlibdeps はプラグインを見つけられないので、起動時に読むプラグインは Depends に手で足す
#   qt6-qpa-plugins:   画面（xcb）と入力メソッド
#   qt6-svg-plugins:   駒の SVG
#   libqt6sql6-sqlite: 詰将棋の進捗
mkdir -p /deb/debian "$pkgdir/DEBIAN"
printf 'Source: %s\n\nPackage: %s\nArchitecture: amd64\n' "$pkgname" "$pkgname" > /deb/debian/control
shlibdeps=$(cd /deb && dpkg-shlibdeps -O \
  "$libdir/ShogiBoardQ" "$libdir/shogiboardq-cli" "$libdir/shogiboardq-peer" "$libdir/Shidare/shidare" \
  | sed -e 's/^shlibs:Depends=//')

cat > "$pkgdir/DEBIAN/control" <<EOF
Package: $pkgname
Version: $pkgver-$pkgrel
Architecture: amd64
Maintainer: $maintainer
Installed-Size: $(du -sk "$pkgdir/usr" | cut -f1)
Depends: $shlibdeps, qt6-qpa-plugins, qt6-svg-plugins, libqt6sql6-sqlite, hicolor-icon-theme
Built-Using: $libsodium_built_using
Recommends: qt6-wayland, fonts-noto-cjk
Section: games
Priority: optional
Homepage: https://hnakada123.github.io/ShogiBoardQ/
Description: Shogi board GUI for playing, kifu management and analysis
 ShogiBoardQ plays shogi (Japanese chess) against USI engines and over the
 CSA protocol, reads and writes game records, and analyzes positions and
 whole games with USI engines.
 .
 The package also contains the command line tool shogiboardq-cli, the USI
 engine Shidare with its opening book and NNUE model, and tsume-shogi problem
 collections.
 Games can also be played peer to peer with people you invite.
EOF

dpkg-deb --root-owner-group -Zxz --build "$pkgdir" "/out/${pkgname}_${pkgver}-${pkgrel}_amd64.deb"
chown --reference=/out "/out/${pkgname}_${pkgver}-${pkgrel}_amd64.deb"

echo "ShogiBoardQ: $(git -C "$srcdir" rev-parse HEAD)"
echo "Shidare:     $(git -C "$srcdir/Shidare" rev-parse HEAD)"
echo "Qt:          $(dpkg-query -W -f='${Version}' qt6-base-dev)"
echo "g++:         $(g++ -dumpfullversion)"
echo "rustc:       $(rustc --version)"
echo "glibc:       $(dpkg-query -W -f='${Version}' libc6)"
cat "$pkgdir/DEBIAN/control"
