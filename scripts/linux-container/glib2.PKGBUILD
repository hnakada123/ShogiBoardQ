# Dockerfile が GLib を公式ソースからコンテナ内でビルドし直すための PKGBUILD（セキュリティ監査 H7）。
# Arch Linux の glib2 2.86.4+ / 2.90.x バイナリは GLIBC_2.43 を要求するため、
# GLIBC_2.38 以下の互換性と pacman 所有権（scripts/bundled_licenses.py）を維持しつつ修正版を導入する。
pkgname=glib2
pkgver=@GLIB2_VERSION@
pkgrel=1
pkgdesc='Low level core library'
arch=('x86_64')
url='https://gitlab.gnome.org/GNOME/glib'
license=('LGPL-2.1-or-later')
depends=('glibc' 'libffi' 'libsysprof-capture' 'pcre2' 'util-linux-libs' 'zlib')
makedepends=('meson' 'ninja' 'python' 'python-packaging')
provides=('libgio-2.0.so' 'libglib-2.0.so' 'libgmodule-2.0.so' 'libgobject-2.0.so' 'libgthread-2.0.so')
_minor="${pkgver%.*}"
source=("https://download.gnome.org/sources/glib/${_minor}/glib-${pkgver}.tar.xz")
sha256sums=('@GLIB2_SHA256@')

build() {
  meson setup "${srcdir}/glib-${pkgver}" "${srcdir}/build" \
    --prefix=/usr \
    --buildtype=release \
    -Dtests=false \
    -Dinstalled_tests=false \
    -Dman-pages=disabled \
    -Ddocumentation=false \
    -Dintrospection=disabled \
    -Dsysprof=disabled \
    -Dselinux=disabled \
    -Dlibmount=enabled
  meson compile -C "${srcdir}/build"
}

package() {
  DESTDIR="${pkgdir}" meson install -C "${srcdir}/build" --no-rebuild
  install -Dm644 "${srcdir}/glib-${pkgver}/LICENSES/LGPL-2.1-or-later.txt" \
    "${pkgdir}/usr/share/licenses/${pkgname}/LGPL-2.1-or-later.txt"
}
