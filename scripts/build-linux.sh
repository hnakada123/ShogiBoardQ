#!/usr/bin/env bash
#
# Linux ビルドスクリプト for ShogiBoardQ
#
# Release ビルド → linuxdeploy → AppImage / ZIP 作成を一括実行する。
# 詳細: docs/dev/linux-build-and-release.md
#
# Usage:
#   ./scripts/build-linux.sh [OPTIONS]
#
# Options:
#   --skip-appimage   配布ファイル作成をスキップ（ビルドのみ）
#   --clean           build ディレクトリを削除してからビルド
#   --help            このヘルプを表示
#
# Prerequisites:
#   - GCC / Clang（C++17 対応）
#   - Qt 6.x (Widgets, Network, Multimedia, LinguistTools)
#   - CMake 3.16+
#   - Ninja（推奨）
#   - Rust 1.85+（cargo）と libsodium 1.0.21+（P2P対局。QtKeychain は任意）

set -euo pipefail

# ──────────────────────────────────────────────
# 定数
# ──────────────────────────────────────────────

APP_NAME="ShogiBoardQ"
# ビルドディレクトリ（コンテナでのビルドなど、普段の build と分けるときは SHOGIBOARDQ_BUILD_DIR で指定する）
BUILD_DIR="${SHOGIBOARDQ_BUILD_DIR:-build}"
APPDIR="${BUILD_DIR}/AppDir"
APPIMAGE_NAME="${APP_NAME}-linux-x86_64.AppImage"
PACKAGE_DIR="${BUILD_DIR}/${APP_NAME}-linux"
ZIP_NAME="${APP_NAME}-linux.zip"
SHIDARE_EXE="${BUILD_DIR}/Shidare/shidare"
# P2P対局の通信プロセス（Rust。CMake が cargo でビルドして実行ファイルと同じフォルダに置く）
PEER_NAME="shogiboardq-peer"
PEER_EXE="${BUILD_DIR}/${PEER_NAME}"
# Shidare の定跡と評価関数（NNUE のモデル。構成のときに取得する）。ビルド時に shidare の横の book/・eval/ にコピーされる
SHIDARE_BOOK="${BUILD_DIR}/Shidare/book/shidare_book.db"
SHIDARE_EVAL="${BUILD_DIR}/Shidare/eval/shidare.nnue"
ICON_PATH="resources/icons/linux/shogiboardq.png"
DESKTOP_PATH="resources/platform/shogiboardq.desktop"

LINUXDEPLOY_URL="https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage"
LINUXDEPLOY_QT_URL="https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage"
APPIMAGETOOL_URL="https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage"
# AppImage の先頭に埋め込むランタイム。配布物を起動したときに最初に動くコードなので、appimagetool に任せて
# 毎回 continuous から取らせず、固定した版を確かめてから渡す
APPIMAGE_RUNTIME_URL="https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64"
# 取得したツールの SHA-256（2026-10-06 に取得して 2026.10 のリリースのビルドに使った continuous 版）。
# continuous は上流が差し替えるので、一致しなければ実行せずに止まる（セキュリティ監査 S18）。
# 新しい版を使うときは、上流のリリースの digest と中身を確かめてからここを更新する。
LINUXDEPLOY_SHA256="8aea8da0f7f7039d2a2cecb14657d752a222a5e1d3825caeef186c82f751cdd1"
LINUXDEPLOY_QT_SHA256="cfc1055b2b9dbc08412b579f20990b7b41a17b61beaa5847dc9477c96c9e9617"
APPIMAGETOOL_SHA256="95cbe7cce9717fce90c484e34052ee7c7f1d7635b33c12525b4776826a7d29b6"
APPIMAGE_RUNTIME_SHA256="617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46"
LINUXDEPLOY="${BUILD_DIR}/linuxdeploy-x86_64.AppImage"
LINUXDEPLOY_QT="${BUILD_DIR}/linuxdeploy-plugin-qt-x86_64.AppImage"
APPIMAGETOOL="${BUILD_DIR}/appimagetool-x86_64.AppImage"
APPIMAGE_RUNTIME="${BUILD_DIR}/runtime-x86_64"

# ──────────────────────────────────────────────
# デフォルトオプション
# ──────────────────────────────────────────────

OPT_SKIP_APPIMAGE=false
OPT_CLEAN=false

# ──────────────────────────────────────────────
# ヘルパー関数
# ──────────────────────────────────────────────

info()  { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
warn()  { printf '\033[1;33m==> WARNING:\033[0m %s\n' "$*"; }
error() { printf '\033[1;31m==> ERROR:\033[0m %s\n' "$*" >&2; }
die()   { error "$*"; exit 1; }

usage() {
    cat <<'EOF'
Usage: ./scripts/build-linux.sh [OPTIONS]

Linux 用の Release ビルド〜AppImage / ZIP 作成を一括実行するスクリプト。

Options:
  --skip-appimage   配布ファイル作成をスキップ（ビルドのみ）
  --clean           build ディレクトリを削除してからビルド
  --help            このヘルプを表示

Examples:
  # 通常ビルド + AppImage 作成
  ./scripts/build-linux.sh

  # クリーンビルド、AppImage なし
  ./scripts/build-linux.sh --clean --skip-appimage
EOF
}

# ──────────────────────────────────────────────
# 引数パース
# ──────────────────────────────────────────────

while [[ $# -gt 0 ]]; do
    case "$1" in
        --skip-appimage) OPT_SKIP_APPIMAGE=true ;;
        --clean)         OPT_CLEAN=true ;;
        --help)          usage; exit 0 ;;
        *)               die "Unknown option: $1 (--help でヘルプを表示)" ;;
    esac
    shift
done

# ──────────────────────────────────────────────
# Step 1: 前提チェック
# ──────────────────────────────────────────────

info "前提ツールを確認中..."

# cargo・pkg-config は P2P対局のビルドに使う（通信プロセスは Rust、アプリは libsodium をリンクする）
REQUIRED_TOOLS=(cmake python3 cargo pkg-config)
MISSING_TOOLS=()
for tool in "${REQUIRED_TOOLS[@]}"; do
    if ! command -v "$tool" &>/dev/null; then
        MISSING_TOOLS+=("$tool")
    fi
done

if [[ ${#MISSING_TOOLS[@]} -gt 0 ]]; then
    die "以下のツールが見つかりません: ${MISSING_TOOLS[*]}"
fi

info "cmake: $(cmake --version | head -1)"
info "cargo: $(cargo --version)"
pkg-config --exists 'libsodium >= 1.0.21' \
    || die "libsodium（1.0.21 以上、CVE-2025-69277 修正版）が見つかりません。P2P対局の配布ビルドに必要です（現在: $(pkg-config --modversion libsodium 2>/dev/null || echo 未検出)）。"
info "libsodium: $(pkg-config --modversion libsodium)"

# Ninja チェック（推奨）
if command -v ninja &>/dev/null; then
    USE_NINJA=true
    info "ninja: $(ninja --version)"
else
    USE_NINJA=false
    warn "ninja が見つかりません。make を使用します。"
    warn "高速ビルドには ninja の使用を推奨します。"
fi

# ──────────────────────────────────────────────
# Step 2: プロジェクトルートへ移動
# ──────────────────────────────────────────────

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$PROJECT_ROOT"
info "プロジェクトルート: $PROJECT_ROOT"

# ──────────────────────────────────────────────
# Step 3: クリーン（オプション）
# ──────────────────────────────────────────────

if [[ "$OPT_CLEAN" = true ]]; then
    info "build ディレクトリを削除中..."
    rm -rf "$BUILD_DIR"
fi

# ──────────────────────────────────────────────
# Step 4: CMake Configure
# ──────────────────────────────────────────────

info "CMake Configure (Release)..."

CMAKE_ARGS=(
    -B "$BUILD_DIR"
    -S .
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_INSTALL_PREFIX=/usr
    -DENABLE_P2P_DOCS_AUTOMATION=OFF
    -DENABLE_P2P_PEER_OVERRIDE=OFF
    -DFETCH_SHIDARE_NNUE=ON
)

if [[ "$USE_NINJA" = true ]]; then
    CMAKE_ARGS+=(-G Ninja)
fi

cmake "${CMAKE_ARGS[@]}"

# ──────────────────────────────────────────────
# Step 5: ビルド
# ──────────────────────────────────────────────

info "ビルド中..."

# 「バージョン情報」のビルド日時（__DATE__・__TIME__）は versiondialog.cpp をコンパイルした時刻。
# 差分ビルドでも今回の時刻になるように、そのオブジェクトだけ作り直させる
find "$BUILD_DIR" -name 'versiondialog.cpp.o' -delete

if [[ "$USE_NINJA" = true ]]; then
    ninja -C "$BUILD_DIR"
else
    cmake --build "$BUILD_DIR" --config Release -- -j"$(nproc)"
fi

# ──────────────────────────────────────────────
# Step 6: ビルド成果物の確認
# ──────────────────────────────────────────────

info "ビルド成果物を確認中..."

EXE_PATH="${BUILD_DIR}/${APP_NAME}"
if [[ ! -f "$EXE_PATH" ]]; then
    die "${EXE_PATH} が見つかりません。ビルドに失敗した可能性があります。"
fi

info "実行ファイル: $EXE_PATH"

[[ -x "$PEER_EXE" ]] || die "P2P対局の通信プロセス ${PEER_EXE} が見つかりません。"
info "通信プロセス: $PEER_EXE（$("$PEER_EXE" --version)）"
# 通信プロセスに取り込んだ Rust のライブラリのライセンス一覧（アプリに内蔵する文書）が、今の Cargo.lock と
# 合っていなければ配布物を作らない（ほかの OS だけで使うクレートの文書も確かめるので、無ければ cargo が取得する）
python3 scripts/rust_licenses.py --check \
    || die "resources/licenses/RUST-NOTICES.md が Cargo.lock と合っていません。scripts/rust_licenses.py で作り直してください。"

# 翻訳ファイルの確認
QM_COUNT=$(find "$BUILD_DIR" -maxdepth 1 -name "*.qm" 2>/dev/null | wc -l | tr -d ' ')
if [[ "$QM_COUNT" -eq 0 ]]; then
    warn ".qm 翻訳ファイルが見つかりません。"
else
    info "翻訳ファイル: ${QM_COUNT} 個の .qm ファイルを検出"
fi

if [[ "$OPT_SKIP_APPIMAGE" = true ]]; then
    info "AppImage 作成をスキップしました。"
    info "出力: $EXE_PATH"
    exit 0
fi

# 外部 USI エンジンと問題集も毎回 ZIP に同梱する。欠落した配布物は作らない。
[[ -x "$SHIDARE_EXE" ]] || die "Shidare が見つかりません: $SHIDARE_EXE"
[[ -f "$SHIDARE_BOOK" ]] || die "Shidare の定跡が見つかりません: $SHIDARE_BOOK"
[[ -f "$SHIDARE_EVAL" ]] || die "Shidare の評価関数（NNUE）が見つかりません: $SHIDARE_EVAL"
TSUME_FILES=()
for plies in 3 5 7 9 11 13 15 17 19 21 23 25 27 29 31 33 35 37 39 41 43 45 47 49 51 53 55 57 59 61 63 65 67 69; do
    collections=(data/tsumeshogi/tsume_"${plies}"ply_*.txt)
    [[ -f "${collections[0]}" ]] || die "${plies}手詰の問題集が見つかりません。"
    # 旧版などが残っていると ZIP に混ざるため、各手数1ファイルに限る。
    [[ ${#collections[@]} -eq 1 ]] || die "${plies}手詰の問題集が複数あります: ${collections[*]}"
    TSUME_FILES+=("${collections[0]}")
done

# ──────────────────────────────────────────────
# Step 7: linuxdeploy のダウンロード
# ──────────────────────────────────────────────

info "linuxdeploy を準備中..."

download_if_missing() {
    local url="$1"
    local dest="$2"
    local sha256="$3"
    if [[ ! -f "$dest" ]]; then
        info "ダウンロード中: $(basename "$dest")"
        rm -f "${dest}.part"
        curl -fSL -o "${dest}.part" "$url"
        # キャッシュへ配置する前に一時ファイルの SHA-256 を検証する
        if ! echo "${sha256}  ${dest}.part" | sha256sum -c --quiet - >/dev/null 2>&1; then
            rm -f "${dest}.part"
            die "$(basename "$dest") の SHA-256 が想定と違います（上流が差し替えた可能性があります）。中身を確かめてから build-linux.sh の値を更新してください。"
        fi
        mv "${dest}.part" "$dest"
    else
        info "キャッシュ済み: $(basename "$dest")"
        # キャッシュ済みファイルも実行前に必ず検証する
        if ! echo "${sha256}  ${dest}" | sha256sum -c --quiet - >/dev/null 2>&1; then
            die "$(basename "$dest") の SHA-256 が想定と違います（キャッシュが破損または改ざんされた可能性があります）。削除してやり直すか build-linux.sh の値を確かめてください。"
        fi
    fi
    chmod +x "$dest"
}

download_if_missing "$LINUXDEPLOY_URL" "$LINUXDEPLOY" "$LINUXDEPLOY_SHA256"
download_if_missing "$LINUXDEPLOY_QT_URL" "$LINUXDEPLOY_QT" "$LINUXDEPLOY_QT_SHA256"
download_if_missing "$APPIMAGETOOL_URL" "$APPIMAGETOOL" "$APPIMAGETOOL_SHA256"
download_if_missing "$APPIMAGE_RUNTIME_URL" "$APPIMAGE_RUNTIME" "$APPIMAGE_RUNTIME_SHA256"

# ──────────────────────────────────────────────
# Step 8: AppDir 作成 + linuxdeploy 実行
# ──────────────────────────────────────────────

info "AppImage を作成中..."

# AppDir をクリーン
rm -rf "$APPDIR"

# linuxdeploy で AppImage を作成
# Qt6 の qmake を明示指定（Qt5 が混入するのを防ぐ）
QMAKE6="$(command -v qmake6 2>/dev/null || command -v qmake-qt6 2>/dev/null || true)"
if [[ -z "$QMAKE6" ]]; then
    die "qmake6 が見つかりません。qt6-base-dev をインストールしてください。"
fi
info "qmake: $QMAKE6"

# Step 8a: フィルタ済み Qt プラグインディレクトリを作成
# KDE 画像フォーマットプラグイン (kimg_*) 等は依存ライブラリが不足している
# 場合があり、linuxdeploy-plugin-qt がエラー終了する。
# 問題のあるプラグインを除外したディレクトリを作成し、qmake ラッパー経由で
# linuxdeploy-plugin-qt に参照させる。
info "フィルタ済み Qt プラグインディレクトリを作成中..."
QT_PLUGINS_SRC="$("$QMAKE6" -query QT_INSTALL_PLUGINS)"
FILTERED_PLUGINS="$(pwd)/${BUILD_DIR}/qt-plugins-filtered"
rm -rf "$FILTERED_PLUGINS"

# 必要なプラグインのみをホワイトリストで選択
link_plugins() {
    local category="$1"
    shift
    local src_dir="$QT_PLUGINS_SRC/$category"
    [[ -d "$src_dir" ]] || return 0
    mkdir -p "$FILTERED_PLUGINS/$category"
    for name in "$@"; do
        [[ -f "$src_dir/$name" ]] && ln -s "$src_dir/$name" "$FILTERED_PLUGINS/$category/"
    done
}

# platforms: X11 のみ
link_plugins platforms libqxcb.so

# xcbglintegrations（OpenGL 統合）は同梱しない。OpenGL を使う画面部品（QOpenGLWidget 等）がないため。

# imageformats: 駒・盤の SVG、盤面画像の JPEG 保存、ウィンドウアイコンの ICO
link_plugins imageformats libqjpeg.so libqsvg.so libqico.so

# iconengines: SVG アイコン
link_plugins iconengines libqsvgicon.so

# platforminputcontexts: 日本語入力（compose, fcitx5, ibus）
link_plugins platforminputcontexts \
    libcomposeplatforminputcontextplugin.so \
    libfcitx5platforminputcontextplugin.so \
    libibusplatforminputcontextplugin.so

# platformthemes: デスクトップ統合
link_plugins platformthemes libqxdgdesktopportal.so

# tls: CSA 通信対局の「TLS（暗号化）」接続（OpenSSL バックエンド。libssl・libcrypto は依存として同梱される）。
# 証明書の読み取りだけの libqcertonlybackend.so は使わないので入れない。
link_plugins tls libqopensslbackend.so

# 詰将棋の解答履歴・解析キャッシュ
link_plugins sqldrivers libqsqlite.so

# multimedia: 駒音は QSoundEffect（libQt6Multimedia 本体）だけで再生できるため、
# ffmpeg/gstreamer バックエンドプラグインは同梱しない（数十MBの依存を回避）。
# libQt6Multimedia.so.6 は実行ファイルの依存として linuxdeploy が自動で同梱する。

# qmake ラッパーを作成（QT_INSTALL_PLUGINS をフィルタ済みパスに差し替え）
# linuxdeploy-plugin-qt が確実に見つけられるよう絶対パスを使用。パス中の特殊文字が展開されないよう printf %q で安全化する
QMAKE_WRAPPER="$(pwd)/${BUILD_DIR}/qmake-wrapper"
{
    printf '#!/bin/bash\n'
    printf 'QMAKE6_BIN=%q\n' "$QMAKE6"
    printf 'FILTERED_PLUGINS_DIR=%q\n' "$FILTERED_PLUGINS"
    cat <<'WRAPPER_EOF'
if [[ "${1:-}" == "-query" && -z "${2:-}" ]]; then
    "$QMAKE6_BIN" -query | awk -v p="$FILTERED_PLUGINS_DIR" '
        /^QT_INSTALL_PLUGINS:/ { print "QT_INSTALL_PLUGINS:" p; next }
        { print }
    '
elif [[ "${1:-}" == "-query" && "${2:-}" == "QT_INSTALL_PLUGINS" ]]; then
    printf '%s\n' "$FILTERED_PLUGINS_DIR"
else
    exec "$QMAKE6_BIN" "$@"
fi
WRAPPER_EOF
} > "$QMAKE_WRAPPER"
chmod +x "$QMAKE_WRAPPER"
export QMAKE="$QMAKE_WRAPPER"

export EXTRA_QT_PLUGINS="svg;iconengines;sqldrivers;tls"

# linuxdeploy 内蔵の strip は古く、最新の .relr.dyn セクションを
# 認識できない場合がある。linuxdeploy の strip をスキップし、
# 後からシステムの strip を手動適用する。
export NO_STRIP=true

# アイコンが 512x512 を超える場合、linuxdeploy が拒否するため
# 512x512 にリサイズしたコピーを使用する
ICON_DEPLOY="$ICON_PATH"
if command -v magick &>/dev/null; then
    ICON_SIZE=$(magick identify -format '%w' "$ICON_PATH" 2>/dev/null || true)
    if [[ -n "$ICON_SIZE" ]] && [[ "$ICON_SIZE" -gt 512 ]]; then
        ICON_DEPLOY="${BUILD_DIR}/shogiboardq.png"
        info "アイコンを 512x512 にリサイズ中..."
        magick "$ICON_PATH" -resize 512x512 "$ICON_DEPLOY"
    fi
elif command -v convert &>/dev/null; then
    ICON_SIZE=$(identify -format '%w' "$ICON_PATH" 2>/dev/null || true)
    if [[ -n "$ICON_SIZE" ]] && [[ "$ICON_SIZE" -gt 512 ]]; then
        ICON_DEPLOY="${BUILD_DIR}/shogiboardq.png"
        info "アイコンを 512x512 にリサイズ中..."
        convert "$ICON_PATH" -resize 512x512 "$ICON_DEPLOY"
    fi
else
    warn "ImageMagick が見つかりません。アイコンサイズの調整をスキップします。"
fi

# .qm ファイルを実行ファイルと同じ場所にデプロイするため、
# まず AppDir/usr/bin/ に手動コピーしてから linuxdeploy を実行
# Qt プラグインは遅延コピー前に翻訳リンクを作るため、配置先も先に作る。
# 内蔵 Shidare と定跡は AppImage 内（usr/bin/Shidare/）に同梱して登録不要で対局できるようにし、
# 問題集・外部利用向け Shidare・説明書は ZIP の外部ファイルとしても配布する。
mkdir -p "${APPDIR}/usr/bin" "${APPDIR}/usr/translations"
cp "$EXE_PATH" "${APPDIR}/usr/bin/"
# P2P対局の通信プロセスは、アプリが実行ファイルと同じフォルダから起動する
cp "$PEER_EXE" "${APPDIR}/usr/bin/"

# .qm ファイルをコピー
for qm in "$BUILD_DIR"/*.qm; do
    if [[ -f "$qm" ]]; then
        cp "$qm" "${APPDIR}/usr/bin/"
    fi
done

# Step 8b: linuxdeploy で AppDir を作成（AppImage 生成はまだしない）
info "AppDir を構築中..."
"$LINUXDEPLOY" \
    --appdir "$APPDIR" \
    --executable "${APPDIR}/usr/bin/${APP_NAME}" \
    --executable "${APPDIR}/usr/bin/${PEER_NAME}" \
    --desktop-file "$DESKTOP_PATH" \
    --icon-file "$ICON_DEPLOY" \
    --plugin qt

# Step 8c: 不要ライブラリを削除
# ホストシステムに存在するライブラリや、不要プラグインが引き込んだ
# 依存ライブラリを除去して AppImage サイズを削減する
info "不要ライブラリを削除中..."
APPDIR_LIB="${APPDIR}/usr/lib"
BEFORE_SIZE=$(du -sm "$APPDIR_LIB" | cut -f1)

# ICU データは同梱の libicuuc と同じバージョンが必要なため保持する。
# fcitx5 の入力プラグインが参照する Qt Wayland / Fcitx5 / wayland-cursor
# ライブラリも、日本語入力がホストの Qt インストールに依存しないよう保持する。

# 除外したプラグインの専用依存ライブラリ
# (libqmng, libqtiff, libqjp2, libqwebp, libqtga, libqicns 等を除外したため)
rm -f "$APPDIR_LIB"/libmng.so* "$APPDIR_LIB"/liblcms2.so*
rm -f "$APPDIR_LIB"/libtiff.so* "$APPDIR_LIB"/libjbig.so* "$APPDIR_LIB"/liblzma.so*
rm -f "$APPDIR_LIB"/libdeflate.so*
rm -f "$APPDIR_LIB"/libjasper.so*
rm -f "$APPDIR_LIB"/libwebp.so* "$APPDIR_LIB"/libwebpdemux.so* "$APPDIR_LIB"/libwebpmux.so*
rm -f "$APPDIR_LIB"/libsharpyuv.so*

AFTER_SIZE=$(du -sm "$APPDIR_LIB" | cut -f1)
info "ライブラリ削減: ${BEFORE_SIZE}MB → ${AFTER_SIZE}MB（$((BEFORE_SIZE - AFTER_SIZE))MB 削減）"

# linuxdeploy-plugin-qt が配置する Qt 標準の翻訳（全言語の qtbase_*.qm / qtmultimedia_*.qm）
# は使わない。標準ダイアログの訳は実行ファイルのリソースに内蔵し、アプリの訳は usr/bin から読む。
rm -rf "${APPDIR}/usr/translations"

# 内蔵 USI エンジン Shidare と定跡・評価関数（アプリが実行ファイルと同じフォルダの Shidare/ から起動する）
mkdir -p "${APPDIR}/usr/bin/Shidare/book" "${APPDIR}/usr/bin/Shidare/eval"
install -m755 "$SHIDARE_EXE" "${APPDIR}/usr/bin/Shidare/shidare"
cp "$SHIDARE_BOOK" "${APPDIR}/usr/bin/Shidare/book/"
cp "$SHIDARE_EVAL" "${APPDIR}/usr/bin/Shidare/eval/"

# 同梱の追加駒セット（アプリが ../share/shogiboardq/pieces/ から読み込む）
[[ -d "${BUILD_DIR}/pieces" ]] || die "同梱の駒画像フォルダが見つかりません: ${BUILD_DIR}/pieces"
mkdir -p "${APPDIR}/usr/share/shogiboardq"
cp -R "${BUILD_DIR}/pieces" "${APPDIR}/usr/share/shogiboardq/pieces"

# 同梱の定跡学習コースパック（アプリが ../share/shogiboardq/courses/ から読み込む）
[[ -d "${BUILD_DIR}/courses" ]] || die "同梱の定跡学習コースフォルダが見つかりません: ${BUILD_DIR}/courses"
cp -R "${BUILD_DIR}/courses" "${APPDIR}/usr/share/shogiboardq/courses"

# 付属の詰将棋問題集（アプリが ../share/shogiboardq/tsumeshogi/ から開く。配布物の data/tsumeshogi にも置く）
mkdir -p "${APPDIR}/usr/share/shogiboardq/tsumeshogi"
cp "${TSUME_FILES[@]}" "${APPDIR}/usr/share/shogiboardq/tsumeshogi/"

# Step 8d: システムの strip で AppDir 内のバイナリをストリップ
info "AppDir 内のバイナリをストリップ中..."
find "$APPDIR" -type f \( -name '*.so*' -o -executable \) -print0 | \
    while IFS= read -r -d '' file; do
        if file "$file" | grep -q 'ELF'; then
            strip --strip-unneeded "$file" 2>/dev/null || true
        fi
    done

# Step 8e: AppRun をラッパースクリプトに置き換え
# 同梱の Qt とホスト側の Qt プラグインが混在しないよう、検索先を固定する。
info "AppRun ラッパースクリプトを作成中..."
rm -f "$APPDIR/AppRun"
cat > "$APPDIR/AppRun" <<'APPRUN_EOF'
#!/bin/bash
HERE="$(dirname "$(readlink -f "$0")")"

# ホスト側の LD_LIBRARY_PATH による DT_RUNPATH 上書き・異版ライブラリ混入を防ぐ
unset LD_LIBRARY_PATH
# アプリは Fusion スタイルを使用するため、ホストのテーマやプラグイン指定を遮断する
unset QT_QPA_PLATFORMTHEME QT_STYLE_OVERRIDE
# Qt プラグインは同梱のものを使用し、別バージョンの Qt の読み込みを防ぐ
export QT_PLUGIN_PATH="${HERE}/usr/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="${HERE}/usr/plugins/platforms"
# 同梱の OpenSSL には同梱の設定を読ませる。システムの設定はディストリビューションの OpenSSL 向けで、
# 上流の OpenSSL は Fedora の設定（暗号ポリシー）を読めず、通信対局の TLS が使えなくなる。
export OPENSSL_CONF="${HERE}/usr/share/ShogiBoardQ/openssl.cnf"

exec "${HERE}/usr/bin/ShogiBoardQ" "$@"
APPRUN_EOF
chmod +x "$APPDIR/AppRun"
mkdir -p "${APPDIR}/usr/share/ShogiBoardQ"
cat > "${APPDIR}/usr/share/ShogiBoardQ/openssl.cnf" <<'OPENSSL_EOF'
# Settings of the OpenSSL bundled with ShogiBoardQ (AppRun sets OPENSSL_CONF to this file).
# Intentionally empty: OpenSSL's built-in defaults apply. The system's openssl.cnf is written for the
# distribution's own OpenSSL and is not read (upstream OpenSSL cannot read Fedora's crypto-policy settings).
OPENSSL_EOF

# Step 8f: appimagetool で AppImage を生成
# linuxdeploy --output appimage は依存ライブラリを再デプロイしてしまうため、
# クリーンアップ済みの AppDir をそのままパッケージングする appimagetool を使用
info "Qt・同梱ライブラリのライセンスと対応ソース情報を同梱中..."
[[ -f "${APPDIR}/usr/plugins/sqldrivers/libqsqlite.so" ]] || die "SQLite ドライバーが配布物にありません。"
[[ -f "${APPDIR}/usr/plugins/tls/libqopensslbackend.so" ]] || die "TLS プラグイン（OpenSSL バックエンド）が配布物にありません。"
# P2P対局: 通信プロセスと libsodium。通信プロセスはストリップした後も起動できることを確かめる
[[ -x "${APPDIR}/usr/bin/${PEER_NAME}" ]] || die "P2P対局の通信プロセスが配布物にありません。"
"${APPDIR}/usr/bin/${PEER_NAME}" --version >/dev/null || die "配布物の通信プロセスを起動できません。"
compgen -G "${APPDIR}/usr/lib/libsodium.so*" >/dev/null || die "libsodium が配布物にありません。"
# 内蔵 Shidare: ストリップした後も起動できることと定跡があることを確かめる
[[ -x "${APPDIR}/usr/bin/Shidare/shidare" ]] || die "内蔵 Shidare が配布物にありません。"
"${APPDIR}/usr/bin/Shidare/shidare" --version >/dev/null || die "配布物の内蔵 Shidare を起動できません。"
[[ -f "${APPDIR}/usr/bin/Shidare/book/shidare_book.db" ]] || die "内蔵 Shidare の定跡が配布物にありません。"
# 評価関数（NNUE）は無くても起動し、黙って手作りの評価関数で動くので、読み込んだことを応答で確かめる
SHIDARE_READY=$(printf 'usi\nisready\nquit\n' | "${APPDIR}/usr/bin/Shidare/shidare")
[[ "$SHIDARE_READY" == *"info string evaluation NNUE "* ]] || die "配布物の内蔵 Shidare が評価関数（NNUE）を読み込みません。"
[[ -f "${APPDIR}/usr/share/shogiboardq/pieces/deep_ebony/Sente_fu45.svg" \
    && -f "${APPDIR}/usr/share/shogiboardq/pieces/picture_sushi/sente_fu.png" ]] \
    || die "同梱の駒画像が配布物にありません。"
[[ -f "${APPDIR}/usr/share/shogiboardq/pieces/fonts/YujiSyuku-Regular.ttf" \
    && -f "${APPDIR}/usr/share/shogiboardq/pieces/fonts/YujiSyuku-OFL.txt" ]] \
    || die "駒の制作に使う同梱の楷書体（とライセンスの本文）が配布物にありません。"
[[ -f "${APPDIR}/usr/share/shogiboardq/courses/castle_mino/course.json" \
    && -f "${APPDIR}/usr/share/shogiboardq/courses/castle_mino/i18n/ja.json" ]] \
    || die "同梱の定跡学習コースが配布物にありません。"
[[ "$(find "${APPDIR}/usr/share/shogiboardq/tsumeshogi" -name 'tsume_*ply_*.txt' | wc -l)" -eq "${#TSUME_FILES[@]}" ]] \
    || die "付属の詰将棋問題集が AppImage にありません。"
# Qt の文書は同梱するモジュールの分だけ入れる（WebEngine など使わないモジュールの分は入れない）。
# qtwayland: Qt 6.9 以前は日本語入力（fcitx5）が使う Qt Wayland Client がこのモジュールにある。
# qttranslations: 標準ダイアログの訳（qtbase_*.qm）を実行ファイルに内蔵している。
python3 scripts/qt_licenses.py stage --build-dir "$BUILD_DIR" \
    --notices "${SHOGIBOARDQ_QT_LICENSE_DIR:-${BUILD_DIR}/qt-licenses}" \
    --destination "${APPDIR}/usr/share/licenses/ShogiBoardQ" \
    --modules qtbase qtmultimedia qtsvg qttranslations qtwayland
# Qt 以外の同梱ライブラリ（Arch Linux のパッケージ）のライセンス本文と一覧。
# 「バージョン情報」の「同梱ライブラリのライセンス一覧」で表示する。
python3 scripts/bundled_licenses.py --appdir "$APPDIR" --qt-plugins "$QT_PLUGINS_SRC" \
    --destination "${APPDIR}/usr/share/licenses/ShogiBoardQ"
[[ -f "${APPDIR}/usr/share/licenses/ShogiBoardQ/RUST-NOTICES.md" ]] \
    || die "P2P対局のライブラリのライセンス一覧（RUST-NOTICES.md）が配布物にありません。"

info "AppImage を生成中..."
"$APPIMAGETOOL" --runtime-file "$APPIMAGE_RUNTIME" "$APPDIR" "$APPIMAGE_NAME"

# ──────────────────────────────────────────────
# Step 9: 検証
# ──────────────────────────────────────────────

if [[ ! -f "$APPIMAGE_NAME" ]]; then
    die "AppImage の作成に失敗しました。"
fi

APPIMAGE_SIZE=$(du -h "$APPIMAGE_NAME" | cut -f1)
info "AppImage サイズ: $APPIMAGE_SIZE"

# 問題集と通常対局用エンジンを、ZIP 展開後すぐファイル選択できるよう外にも配置する。
info "AppImage・問題集・Shidare を含む ZIP を作成中..."
rm -rf "$PACKAGE_DIR"
mkdir -p "$PACKAGE_DIR/data/tsumeshogi" "$PACKAGE_DIR/Shidare/book" "$PACKAGE_DIR/Shidare/eval"
cp "$APPIMAGE_NAME" "$PACKAGE_DIR/"
cp "${TSUME_FILES[@]}" data/tsumeshogi/README.md "$PACKAGE_DIR/data/tsumeshogi/"
cp Shidare/README.md "$PACKAGE_DIR/Shidare/"
install -m755 "$SHIDARE_EXE" "$PACKAGE_DIR/Shidare/shidare"
strip --strip-unneeded "$PACKAGE_DIR/Shidare/shidare"
# Shidare は実行ファイルの横の book/shidare_book.db を定跡、eval/shidare.nnue を評価関数として読む。
cp "$SHIDARE_BOOK" "$PACKAGE_DIR/Shidare/book/"
cp "$SHIDARE_EVAL" "$PACKAGE_DIR/Shidare/eval/"
cp resources/platform/README-linux.md "$PACKAGE_DIR/README.md"
cp LICENSE "$PACKAGE_DIR/"
# docs、検証 JSON、licenses は ZIP の外部ファイルに含めない。
python3 - "$PACKAGE_DIR" "$ZIP_NAME" <<'PYTHON_EOF'
from pathlib import Path
import sys
import zipfile

package = Path(sys.argv[1])
with zipfile.ZipFile(sys.argv[2], "w", compression=zipfile.ZIP_DEFLATED) as archive:
    for path in sorted(package.rglob("*")):
        if path.is_file():
            archive.write(path, path.relative_to(package.parent))
PYTHON_EOF

# ──────────────────────────────────────────────
# 完了
# ──────────────────────────────────────────────

info "ビルド完了!"
info "実行ファイル: $EXE_PATH"
info "AppImage:     $APPIMAGE_NAME"
info "ZIP:          $ZIP_NAME"
