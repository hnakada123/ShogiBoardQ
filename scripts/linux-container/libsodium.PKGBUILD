# Dockerfile が libsodium を公式リリースのソースからビルドし直すための PKGBUILD。
# @LIBSODIUM_VERSION@ と @LIBSODIUM_SHA256@ は、Dockerfile の ARG の値に置き換えてから使う
# （Dockerfile の RUN の中のヒアドキュメントは BuildKit でしか読めず、従来のビルダーでは構文エラーになるため、別のファイルにした）
pkgname=libsodium
pkgver=@LIBSODIUM_VERSION@
pkgrel=1
pkgdesc='A modern, portable, easy to use crypto library'
arch=('x86_64')
url='https://github.com/jedisct1/libsodium'
license=('ISC')
depends=('glibc')
provides=('libsodium.so')
source=("https://github.com/jedisct1/libsodium/releases/download/${pkgver}-RELEASE/libsodium-${pkgver}.tar.gz")
sha256sums=('@LIBSODIUM_SHA256@')

build() {
  cd "${srcdir}/libsodium-${pkgver}"
  ./configure --prefix=/usr
  make
}

package() {
  cd "${srcdir}/libsodium-${pkgver}"
  make DESTDIR="${pkgdir}" install
  install -Dm644 LICENSE "${pkgdir}/usr/share/licenses/${pkgname}/LICENSE"
}
