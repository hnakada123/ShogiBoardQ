# 古い Arch Linux で Linux 版を作るためのビルド環境（scripts/build-linux-container.sh が使う）。
#
# AppImage は、ビルドした環境と同じか新しい glibc のシステムでしか動かない。最新の Arch では
# glibc が新しすぎるため、Arch Linux Archive の日付固定のリポジトリで、glibc が古く Qt 6.7 以上が
# そろっている時点（2024-07-15: glibc 2.39・Qt 6.7.2）の環境を作る。同梱ライブラリのライセンス文書を
# pacman で集める仕組み（scripts/bundled_licenses.py）は、そのまま使える。
# ベースイメージはダイジェストで固定する（セキュリティ監査 L15）。
ARG BASE_IMAGE=archlinux:base-devel-20240714.0.246936@sha256:6d743681334a9a3859a1b2633508e2396425085cda41639b1ef35fa74618f9b4
FROM ${BASE_IMAGE}

ARG SNAPSHOT=2024/07/15
ARG PACKAGES="cmake ninja git curl file python fuse2 imagemagick qt6-base qt6-multimedia qt6-svg qt6-tools qt6-wayland fcitx5-qt libsecret pkgconf"

# 公式イメージの鍵束は初期化されていないので用意する。当時のスナップショットのパッケージに署名した鍵には、
# その後に期限が切れたものがあるため、スナップショット導入中だけ TrustAll を使い、導入完了後に既定の
# SigLevel へ戻す（TrustAll をイメージへ永続化しない。セキュリティ監査 L15）。
RUN pacman-key --init && pacman-key --populate archlinux \
 && sed -i 's/^SigLevel.*/SigLevel = Required DatabaseOptional TrustAll/' /etc/pacman.conf \
 && echo "Server = https://archive.archlinux.org/repos/${SNAPSHOT}/\$repo/os/\$arch" > /etc/pacman.d/mirrorlist \
 && sed -i 's/^#\?ParallelDownloads.*/ParallelDownloads = 2/' /etc/pacman.conf

# Arch Linux Archive は遅く途中で止まることがあるため、タイムアウトで打ち切らずに取得し、失敗したら
# キャッシュに残った分から再試行する。取得とインストールを分け、取得済みの段を再利用できるようにする。
RUN for attempt in 1 2 3 4 5 6; do \
      pacman -Syyuuw --noconfirm --needed --disable-download-timeout ${PACKAGES} && break; \
      echo "download failed (attempt ${attempt}); retrying"; sleep 15; \
    done

RUN pacman -Syyuu --noconfirm --needed ${PACKAGES} \
 && pacman -S --needed --noconfirm --disable-download-timeout patchelf gnutls nettle \
 && pacman -Q ${PACKAGES} \
 && pacman -Scc --noconfirm

# 同梱する主要ライブラリをセキュリティ修正済みの新しい版へ更新する（監査 S17 / H11）。
# - OpenSSL 3.6.5・nghttp2・nghttp3・ngtcp2・libssh2・libpng・mpg123・flac・libsndfile・krb5・pcre2・glib2 は、
#   この環境（glibc 2.39 / OpenSSL 3 ABI）で動作し最大シンボルが GLIBC_2.38 以下であることを検証済み。
#   Arch Linux Archive のパッケージを packages.sha256 の SHA-256 と pacman 署名（.sig）で検証して導入する。
#   pcre2 は glib2 2.86 が要る（PCRE2_10.47 の記号を使う。スナップショットの 10.44 ではリンクできない）。
# - curl・SQLite・libsodium・QtKeychain は最新版の Arch パッケージが GLIBC_2.43+ または新しい Qt/ABI を
#   要求するため、検証済みソースからこの環境内で Arch パッケージとしてビルドし直す（pacman が所有するため
#   scripts/bundled_licenses.py がそのまま動き、glibc 依存も 2.38 以下に保たれる）。
ARG CURL_PKGVER=8.23.0-1
ARG CURL_PKGBUILD_SHA256=8a2c61727c7d55d06f4e5e896f93bca16599b6fb6ddd446ba190d36747d981e4
COPY packages.sha256 curl-signing-key.asc /tmp/updates/
RUN cd /tmp/updates \
 && while read -r sum file; do \
      url="https://archive.archlinux.org/packages/${file:0:1}/${file%-*-*-*}/${file}"; \
      curl -fsSL --retry 5 -o "${file}" "${url}" && curl -fsSL --retry 5 -o "${file}.sig" "${url}.sig"; \
    done < packages.sha256 \
 && sha256sum -c packages.sha256 \
 && pacman -U --noconfirm $(awk '{print $2}' packages.sha256)

RUN useradd -m curlbuild \
 && install -d -o curlbuild /home/curlbuild/curl \
 && curl -fsSL --retry 5 -o /home/curlbuild/curl/PKGBUILD \
      "https://gitlab.archlinux.org/archlinux/packaging/packages/curl/-/raw/${CURL_PKGVER}/PKGBUILD" \
 && echo "${CURL_PKGBUILD_SHA256}  /home/curlbuild/curl/PKGBUILD" | sha256sum -c - \
 && chown -R curlbuild /home/curlbuild \
 && su curlbuild -c 'gpg --import /tmp/updates/curl-signing-key.asc && cd ~/curl && MAKEFLAGS="-j$(nproc)" makepkg --nocheck --noconfirm' \
 && pacman -U --noconfirm "/home/curlbuild/curl/curl-${CURL_PKGVER}-x86_64.pkg.tar.zst" \
 && userdel -r curlbuild \
 && rm -rf /tmp/updates \
 && pacman -Q openssl curl libnghttp2 libnghttp3 libngtcp2 libssh2 libpng mpg123 flac libsndfile krb5 pcre2 glib2 \
 && pacman -Scc --noconfirm

# SQLite・libsodium・QtKeychain を検証済みソースからこの環境向けに再ビルドし pacman へ登録する（H11 / M1）。
COPY sqlite.PKGBUILD libsodium.PKGBUILD qtkeychain-qt6.PKGBUILD /tmp/pkgbuilds/
ARG SQLITE_VERSION=3.55.0
ARG SQLITE_YEAR=2026
ARG SQLITE_SRCVER=3550000
ARG SQLITE_SHA256=1d9c4569215c99f8e8e1c4a8aa405a89105de45bb1ce010a6bfba9dfa74049e8
ARG LIBSODIUM_VERSION=1.0.22
ARG LIBSODIUM_SHA256=adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349
ARG QTKEYCHAIN_VERSION=0.18.0
ARG QTKEYCHAIN_SHA256=837af59f2b950760a73eff81ccae817f7d3051183b447438dc610bb984a41691
RUN useradd -m pkgbuilder \
 && install -d -o pkgbuilder /home/pkgbuilder/sqlite /home/pkgbuilder/libsodium /home/pkgbuilder/qtkeychain-qt6 \
 && sed -e "s/@SQLITE_VERSION@/${SQLITE_VERSION}/g" \
        -e "s/@SQLITE_YEAR@/${SQLITE_YEAR}/g" \
        -e "s/@SQLITE_SRCVER@/${SQLITE_SRCVER}/g" \
        -e "s/@SQLITE_SHA256@/${SQLITE_SHA256}/g" \
        /tmp/pkgbuilds/sqlite.PKGBUILD > /home/pkgbuilder/sqlite/PKGBUILD \
 && sed -e "s/@LIBSODIUM_VERSION@/${LIBSODIUM_VERSION}/g" \
        -e "s/@LIBSODIUM_SHA256@/${LIBSODIUM_SHA256}/g" \
        /tmp/pkgbuilds/libsodium.PKGBUILD > /home/pkgbuilder/libsodium/PKGBUILD \
 && sed -e "s/@QTKEYCHAIN_VERSION@/${QTKEYCHAIN_VERSION}/g" \
        -e "s/@QTKEYCHAIN_SHA256@/${QTKEYCHAIN_SHA256}/g" \
        /tmp/pkgbuilds/qtkeychain-qt6.PKGBUILD > /home/pkgbuilder/qtkeychain-qt6/PKGBUILD \
 && rm -rf /tmp/pkgbuilds \
 && chown -R pkgbuilder /home/pkgbuilder \
 && su pkgbuilder -c 'cd ~/sqlite && MAKEFLAGS="-j$(nproc)" makepkg --nocheck --noconfirm' \
 && pacman -U --noconfirm "/home/pkgbuilder/sqlite/sqlite-${SQLITE_VERSION}-1-x86_64.pkg.tar.zst" \
 && su pkgbuilder -c 'cd ~/libsodium && MAKEFLAGS="-j$(nproc)" makepkg --nocheck --noconfirm' \
 && pacman -U --noconfirm "/home/pkgbuilder/libsodium/libsodium-${LIBSODIUM_VERSION}-1-x86_64.pkg.tar.zst" \
 && su pkgbuilder -c 'cd ~/qtkeychain-qt6 && MAKEFLAGS="-j$(nproc)" makepkg --nocheck --noconfirm' \
 && pacman -U --noconfirm "/home/pkgbuilder/qtkeychain-qt6/qtkeychain-qt6-${QTKEYCHAIN_VERSION}-1-x86_64.pkg.tar.zst" \
 && userdel -r pkgbuilder \
 && sed -i 's/^SigLevel.*/SigLevel = Required DatabaseOptional/' /etc/pacman.conf \
 && pacman -Q sqlite libsodium qtkeychain-qt6 \
 && pacman -Scc --noconfirm

# 更新した全共有ライブラリが GLIBC_2.38 以下であることをビルド時に検証する。
# Dockerfile の行の継続は1行につなぐので、Python の複文（for・if）は書けない。sh のループで確かめる
RUN bad=0; \
    for lib in /usr/lib/libssl.so.3 /usr/lib/libcrypto.so.3 /usr/lib/libcurl.so.4 \
               /usr/lib/libpng16.so.16 /usr/lib/libmpg123.so.0 /usr/lib/libFLAC.so.14 \
               /usr/lib/libsndfile.so.1 /usr/lib/libkrb5.so.3 /usr/lib/libpcre2-8.so.0 /usr/lib/libglib-2.0.so.0 \
               /usr/lib/libsqlite3.so.0 /usr/lib/libsodium.so /usr/lib/libqt6keychain.so.1; do \
      [ -e "$lib" ] || { echo "missing: $lib" >&2; bad=1; continue; }; \
      mx=$(objdump -T "$lib" | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/^GLIBC_//' | sort -V | tail -n 1); \
      echo "$lib: GLIBC_${mx:-none}"; \
      if [ -n "$mx" ] && [ "$(printf '%s\n' "$mx" 2.38 | sort -V | tail -n 1)" != 2.38 ]; then \
        echo "GLIBC ceiling exceeded: $lib GLIBC_$mx" >&2; bad=1; \
      fi; \
    done; \
    [ "$bad" = 0 ]

# Rust はスナップショットの版（1.79）では shogiboardq-peer をビルドできない（1.85 以上が要る）。
# 公式配布物を SHA-256 で検証し、rustc・cargo・標準ライブラリを /usr/local へ導入する。
ARG RUST_VERSION=1.99.1
ARG RUST_SHA256=231fcae47ee950621374725b5fc3b5441d2fbda2955ac45dd7dc816d8876cfe7
RUN curl -fsSL --retry 5 -o /tmp/rust.tar.xz \
      "https://static.rust-lang.org/dist/rust-${RUST_VERSION}-x86_64-unknown-linux-gnu.tar.xz" \
 && echo "${RUST_SHA256}  /tmp/rust.tar.xz" | sha256sum -c - \
 && mkdir /tmp/rust && tar -xJf /tmp/rust.tar.xz -C /tmp/rust --strip-components=1 \
 && /tmp/rust/install.sh --prefix=/usr/local --disable-ldconfig \
      --components=rustc,cargo,rust-std-x86_64-unknown-linux-gnu \
 && rm -rf /tmp/rust /tmp/rust.tar.xz \
 && rustc --version && cargo --version
