# Dockerfile が QtKeychain (Qt6) を公式リリースのソースからビルドし直すための PKGBUILD。
# 2024-07-15 スナップショットの qtkeychain-qt6 0.14.3 を macOS/Windows 版と同じ版へ揃え、
# pacman 所有権（scripts/bundled_licenses.py）とコンテナ内の glibc 互換性を維持する。
pkgname=qtkeychain-qt6
pkgver=@QTKEYCHAIN_VERSION@
pkgrel=1
pkgdesc='Provides support for secure credentials storage (Qt6)'
arch=('x86_64')
url='https://github.com/frankosterfeld/qtkeychain'
license=('BSD-3-Clause')
depends=('glibc' 'gcc-libs' 'qt6-base' 'libsecret')
makedepends=('cmake' 'ninja' 'qt6-tools')
provides=('libqt6keychain.so')
source=("qtkeychain-${pkgver}.tar.gz::https://github.com/frankosterfeld/qtkeychain/archive/refs/tags/${pkgver}.tar.gz")
sha256sums=('@QTKEYCHAIN_SHA256@')

build() {
  cmake -B build -S "qtkeychain-${pkgver}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_WITH_QT6=ON \
    -DBUILD_TRANSLATIONS=OFF \
    -DBUILD_TEST_APPLICATION=OFF \
    -DBUILD_TESTING=OFF
  cmake --build build
}

package() {
  DESTDIR="${pkgdir}" cmake --install build
  install -Dm644 "qtkeychain-${pkgver}/COPYING" "${pkgdir}/usr/share/licenses/${pkgname}/COPYING"
}
