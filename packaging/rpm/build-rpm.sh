#!/bin/bash
#
# ShogiBoardQ を Fedora・RHEL 10 系のパッケージ（.rpm）にする。リリースタグのソースを、その環境の Qt 6 でビルドする。
#
# Fedora 44 か RHEL 10 系（AlmaLinux 10 など）の素のコンテナの中で root として実行する（手順は README.md）:
#   mkdir -p out
#   docker run --rm -e EXPECTED_COMMIT=<タグのコミットの40桁の SHA-1> \
#     -v "$PWD:/packaging:ro" -v "$PWD/out:/out" fedora:44 bash /packaging/build-rpm.sh
#
# Fedora 44 でビルドしたパッケージは Fedora 44 と 45 の両方に入る。新しい Qt でビルドしたものは古い Qt では
# 動かないので、必ず古い方の 44 でビルドする。
set -euo pipefail

spec=/packaging/shogiboardq.spec
repository=${SHOGIBOARDQ_REPOSITORY:-https://github.com/hnakada123/ShogiBoardQ.git}

. /etc/os-release
case "$ID:$VERSION_ID:${PLATFORM_ID:-}" in
  fedora:44:*) ;;
  *:platform:el10) ;;
  *) echo "Fedora 44 か RHEL 10 系の中で実行してください（今は $PRETTY_NAME）" >&2; exit 1 ;;
esac

if [ -n "${EXPECTED_COMMIT:-}" ]; then
  if [[ ! "$EXPECTED_COMMIT" =~ ^[0-9a-f]{40}$ ]]; then
    echo "EXPECTED_COMMIT は40桁の小文字 SHA-1 を指定してください: $EXPECTED_COMMIT" >&2
    exit 1
  fi
elif [ "${SHOGIBOARDQ_ALLOW_UNPINNED:-0}" != "1" ]; then
  echo "タグ差し替え対策のため EXPECTED_COMMIT（40桁 SHA-1）の指定が既定で必須です（明示的に省略する場合は SHOGIBOARDQ_ALLOW_UNPINNED=1 を設定してください）" >&2
  exit 1
fi

# コンテナのイメージは英語以外のファイルを省く設定になっている。そのままだと Qt の翻訳（qtbase_ja.qm など）が
# 入らず、「閉じる」などが英語のアプリになるので、すべて入れる
echo '%_install_langs all' > /etc/rpm/macros.zz-all-languages

# RHEL 10 系の libsodium・QtKeychain は EPEL、開発用のパッケージの一部は CRB にある
if [ "$ID" != fedora ]; then
  dnf -y -q install epel-release
  crb enable
fi
dnf -y -q install dnf-plugins-core git-core rpm-build util-linux
dnf -y -q builddep "$spec"
test -f /usr/share/qt6/translations/qtbase_ja.qm

pkgver=$(rpmspec -q --srpm --qf '%{version}' "$spec")
shidare_version=$(sed -n 's/^%global shidare_version //p' "$spec")
if [[ ! "$pkgver" =~ ^[0-9]+(\.[0-9]+)+$ ]]; then
  echo "不正なバージョン形式です: $pkgver" >&2
  exit 1
fi

srcdir=/src/ShogiBoardQ
git clone --depth 1 --branch "$pkgver" --recurse-submodules --shallow-submodules "$repository" "$srcdir"
actual_commit=$(git -C "$srcdir" rev-parse HEAD)
if [ -n "${EXPECTED_COMMIT:-}" ] && [ "$actual_commit" != "$EXPECTED_COMMIT" ]; then
  echo "チェックアウトしたコミットが期待値と一致しません: got=$actual_commit expected=$EXPECTED_COMMIT" >&2
  exit 1
fi
if git -C "$srcdir" submodule status | grep -q '^[+-U]'; then
  echo "サブモジュールのコミット不一致が検出されました" >&2
  exit 1
fi

# rpmbuild は一般のユーザーで動かす（ビルドのスクリプトの誤りで、コンテナのシステムのファイルを変えないため）
useradd -m builder
top=/home/builder/rpmbuild
install -d "$top/SPECS" "$top/SOURCES"
install -m644 "$spec" "$top/SPECS/"
git -C "$srcdir" archive --prefix="ShogiBoardQ-$pkgver/" -o "$top/SOURCES/ShogiBoardQ-$pkgver.tar.gz" HEAD
git -C "$srcdir/Shidare" archive --prefix="Shidare-$shidare_version/" \
  -o "$top/SOURCES/Shidare-$shidare_version.tar.gz" HEAD
chown -R builder: /home/builder
runuser -u builder -- env HOME=/home/builder rpmbuild -bb "$top/SPECS/shogiboardq.spec"

rpm=$(find "$top/RPMS/x86_64" -name "shogiboardq-$pkgver-*.x86_64.rpm")
install -m644 "$rpm" /out/
chown --reference=/out "/out/$(basename "$rpm")"

echo "ShogiBoardQ: $actual_commit"
echo "Shidare:     $(git -C "$srcdir/Shidare" rev-parse HEAD)"
rpm -q gcc-c++ glibc qt6-qtbase cargo libsodium qtkeychain-qt6
rpm -qp --requires "$rpm"
