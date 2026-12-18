# Dockerfile が libsndfile を公式ソース＋上流セキュリティパッチでビルドし直すための PKGBUILD（セキュリティ監査 H7）。
# CVE-2022-33065 / CVE-2026-37555 (ima_adpcm.c) および CVE-2026-109828 (wavlike.c) を修正しつつ、
# GLIBC_2.38 以下と pacman 所有権（scripts/bundled_licenses.py）を維持する。
pkgname=libsndfile
pkgver=@LIBSNDFILE_VERSION@
pkgrel=5
pkgdesc='A C library for reading and writing files containing sampled audio data'
arch=('x86_64')
url='https://libsndfile.github.io/libsndfile/'
license=('LGPL-2.1-or-later')
depends=('flac' 'glibc' 'lame' 'libogg' 'libvorbis' 'mpg123' 'opus')
makedepends=('cmake' 'ninja' 'python')
provides=('libsndfile.so')
source=("https://github.com/libsndfile/libsndfile/releases/download/${pkgver}/libsndfile-${pkgver}.tar.xz"
        'libsndfile-security.patch')
sha256sums=('@LIBSNDFILE_SHA256@'
            '@LIBSNDFILE_PATCH_SHA256@')

prepare() {
  cd "${srcdir}/libsndfile-${pkgver}"
  patch -p1 -i "${srcdir}/libsndfile-security.patch"
}

build() {
  cmake -B "${srcdir}/build" -S "${srcdir}/libsndfile-${pkgver}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_SHARED_LIBS=ON \
    -DBUILD_PROGRAMS=OFF \
    -DBUILD_EXAMPLES=OFF \
    -DBUILD_TESTING=OFF
  cmake --build "${srcdir}/build"
}

package() {
  DESTDIR="${pkgdir}" cmake --install "${srcdir}/build"
  install -Dm644 "${srcdir}/libsndfile-${pkgver}/COPYING" \
    "${pkgdir}/usr/share/licenses/${pkgname}/COPYING"
}
