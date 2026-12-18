# Dockerfile が SQLite を公式の autoconf ソースからビルドし直すための PKGBUILD。
# 2024-07-15 スナップショットの SQLite 3.46.0 を最新安定版へ置き換えつつ、
# コンテナ内の glibc 2.39（GLIBC_2.38 以下）と pacman 所有権（scripts/bundled_licenses.py）を維持する。
pkgname=sqlite
pkgver=@SQLITE_VERSION@
pkgrel=1
pkgdesc='A C library that implements an SQL database engine'
arch=('x86_64')
url='https://www.sqlite.org/'
license=('blessing')
depends=('glibc' 'zlib')
provides=("sqlite3=${pkgver}" 'libsqlite3.so')
replaces=('sqlite3')
source=("https://www.sqlite.org/@SQLITE_YEAR@/sqlite-autoconf-@SQLITE_SRCVER@.tar.gz")
sha256sums=('@SQLITE_SHA256@')

build() {
  cd "${srcdir}/sqlite-autoconf-@SQLITE_SRCVER@"
  # 未使用の FTS3/FTS4/FTS5/FTS3_TOKENIZER/RTREE は無効化して攻撃面を削減する（セキュリティ監査 H8）
  CPPFLAGS="${CPPFLAGS} \
    -DSQLITE_ENABLE_COLUMN_METADATA=1 \
    -DSQLITE_ENABLE_UNLOCK_NOTIFY \
    -DSQLITE_ENABLE_DBSTAT_VTAB=1 \
    -DSQLITE_SECURE_DELETE" \
  ./configure --prefix=/usr --disable-static
  make
}

package() {
  cd "${srcdir}/sqlite-autoconf-@SQLITE_SRCVER@"
  make DESTDIR="${pkgdir}" install
  install -Dm644 /dev/stdin "${pkgdir}/usr/share/licenses/${pkgname}/LICENSE" <<'EOF'
SQLite is in the Public Domain.
See https://www.sqlite.org/copyright.html for details.

May you do good and not evil.
May you find forgiveness for yourself and forgive others.
May you share freely, never taking more than you give.
EOF
}
