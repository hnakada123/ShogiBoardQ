#!/usr/bin/env bash
#
# macOS ビルドスクリプト for ShogiBoardQ
#
# Release ビルド → macdeployqt → コード署名 → DMG 作成（→ 公証）→ 配布 ZIP 作成を一括実行する。
# ZIP（ShogiBoardQ-macos.zip）には DMG・通常対局用 Shidare（定跡と評価関数を含む）・詰将棋問題集を入れる。
# 問題集と外部利用向け Shidare は DMG の外に配置し、内蔵 Shidare は .app バンドル内へ同梱する。
# P2P対局のプレイヤー鍵をキーチェーンに置くための QtKeychain は、scripts/build-qtkeychain-macos.sh が
# アプリと同じ Qt でソースからビルドし、アプリに静的に取り込む（build-qtkeychain-release/ に残して使い回す）。
# 詳細: docs/dev/macos-build-and-release.md
#
# Usage:
#   ./scripts/build-macos.sh [OPTIONS]
#
# Options:
#   --universal               Universal Binary (arm64 + x86_64) をビルド（P2P対局は入らない）
#   --deployment-target VER   最小対応 macOS バージョン（既定: 26.0）
#   --sign-identity ID        コード署名 ID（既定: "-" = アドホック署名）
#   --notarize                DMG を公証・ステープルしてから ZIP を作る（Developer ID と、環境変数
#                             NOTARY_KEYCHAIN_PROFILE（推奨）または APPLE_ID / APPLE_TEAM_ID / APPLE_APP_PASSWORD が必要）
#   --skip-dmg                DMG と ZIP の作成をスキップ（.app のみ）
#   --skip-qt-licenses        Qt ライセンス文書の追加をスキップ（ビルド同梱の簡易文書のみ）
#   --clean                   build ディレクトリを削除してからビルド
#   --help                    このヘルプを表示

set -euo pipefail

# ──────────────────────────────────────────────
# 定数
# ──────────────────────────────────────────────

APP_NAME="ShogiBoardQ"
BUILD_DIR="build"
DMG_NAME="${APP_NAME}.dmg"
PACKAGE_DIR="${BUILD_DIR}/${APP_NAME}-macos"
ZIP_NAME="${APP_NAME}-macos.zip"
SHIDARE_EXE="${BUILD_DIR}/Shidare/shidare"
# Shidare の定跡と評価関数（NNUE のモデル。構成のときに取得する）。ビルド時に shidare の横の book/・eval/ にコピーされる
SHIDARE_BOOK="${BUILD_DIR}/Shidare/book/shidare_book.db"
SHIDARE_EVAL="${BUILD_DIR}/Shidare/eval/shidare.nnue"
APP_BUNDLE="${BUILD_DIR}/${APP_NAME}.app"
# 内蔵 USI エンジン Shidare（CMake がバンドルの Contents/MacOS と Contents/Resources/Shidare の book・eval に置く）
BUNDLED_SHIDARE_EXE="${APP_BUNDLE}/Contents/MacOS/shidare"
BUNDLED_SHIDARE_BOOK="${APP_BUNDLE}/Contents/Resources/Shidare/book/shidare_book.db"
BUNDLED_SHIDARE_EVAL="${APP_BUNDLE}/Contents/Resources/Shidare/eval/shidare.nnue"
# P2P対局の通信プロセス（Rust。CMake が cargo でビルドしてバンドルの Contents/MacOS に置く）
PEER_NAME="shogiboardq-peer"
PEER_EXE="${APP_BUNDLE}/Contents/MacOS/${PEER_NAME}"
ICON_PATH="resources/icons/shogiboardq.icns"
DEFAULT_DEPLOYMENT_TARGET="26.0"
# 配布用の QtKeychain のビルド先（--clean でも消さずに使い回す。開発用の build-qtkeychain/ とは、
# 最小の macOS の版が違うので分ける）
QTKEYCHAIN_WORK_DIR="build-qtkeychain-release"

# ──────────────────────────────────────────────
# デフォルトオプション
# ──────────────────────────────────────────────

OPT_UNIVERSAL=false
OPT_SKIP_DMG=false
OPT_SKIP_QT_LICENSES=false
OPT_CLEAN=false
OPT_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-$DEFAULT_DEPLOYMENT_TARGET}"
OPT_SIGN_IDENTITY="-"
OPT_NOTARIZE=false

# ──────────────────────────────────────────────
# ヘルパー関数
# ──────────────────────────────────────────────

info()  { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
warn()  { printf '\033[1;33m==> WARNING:\033[0m %s\n' "$*"; }
error() { printf '\033[1;31m==> ERROR:\033[0m %s\n' "$*" >&2; }
die()   { error "$*"; exit 1; }

# "26" と "26.0" を同一視するため、末尾の ".0" を取り除く
normalize_version() {
    local v="$1"
    while [[ "$v" == *.0 ]]; do v="${v%.0}"; done
    printf '%s' "$v"
}

# 版 $1 が版 $2 以下か（"15.0" と "26" のような数字とピリオドの版）
version_le() {
    local a b
    a="$(normalize_version "$1")"
    b="$(normalize_version "$2")"
    [[ "$a" == "$b" ]] && return 0
    [[ "$(printf '%s\n%s\n' "$a" "$b" | sort -t. -k1,1n -k2,2n -k3,3n | head -1)" == "$a" ]]
}

usage() {
    cat <<'EOF'
Usage: ./scripts/build-macos.sh [OPTIONS]

macOS 用の Release ビルド〜DMG 作成を一括実行するスクリプト。

Options:
  --universal               Universal Binary (arm64 + x86_64) をビルド
                            （P2P対局は入らない。Homebrew の libsodium と通信プロセスが
                            ビルドした Mac のアーキテクチャだけのため）
  --deployment-target VER   最小対応 macOS バージョン
                            （既定: 環境変数 MACOSX_DEPLOYMENT_TARGET、未設定なら 26.0）
  --sign-identity ID        コード署名 ID（既定: "-" = アドホック署名）
                            Developer ID を指定すると Hardened Runtime を有効にして署名し、
                            DMG にも署名する
  --notarize                DMG を Apple の公証に提出し、公証結果をステープルしてから ZIP を作る
                            --sign-identity で Developer ID を指定し、環境変数 APPLE_ID・
                            APPLE_TEAM_ID・APPLE_APP_PASSWORD（App 用パスワード）を設定しておく
  --skip-dmg                DMG と ZIP の作成をスキップ（.app バンドルのみ生成）
  --skip-qt-licenses        Qt のライセンス文書と対応ソース情報の追加をスキップ
                            （ビルド時に同梱される簡易文書のみ。配布用は通常付けない）
  --clean                   build ディレクトリを削除してからビルド
  --help                    このヘルプを表示

Examples:
  # 通常ビルド + DMG 作成
  ./scripts/build-macos.sh

  # Universal Binary でビルド
  ./scripts/build-macos.sh --universal

  # クリーンビルド、DMG なし
  ./scripts/build-macos.sh --clean --skip-dmg

  # Developer ID で署名
  ./scripts/build-macos.sh --sign-identity "Developer ID Application: Your Name (TEAMID)"

  # Developer ID で署名し、DMG を公証してから ZIP を作る
  export APPLE_ID="your@email.com" APPLE_TEAM_ID="TEAMID" APPLE_APP_PASSWORD="app-specific-password"
  ./scripts/build-macos.sh --sign-identity "Developer ID Application: Your Name (TEAMID)" --notarize
EOF
}

# ──────────────────────────────────────────────
# 引数パース
# ──────────────────────────────────────────────

while [[ $# -gt 0 ]]; do
    case "$1" in
        --universal) OPT_UNIVERSAL=true ;;
        --deployment-target)
            [[ $# -ge 2 ]] || die "--deployment-target にはバージョンを指定してください"
            OPT_DEPLOYMENT_TARGET="$2"
            shift
            ;;
        --sign-identity)
            [[ $# -ge 2 ]] || die "--sign-identity には署名 ID を指定してください"
            OPT_SIGN_IDENTITY="$2"
            shift
            ;;
        --notarize)  OPT_NOTARIZE=true ;;
        --skip-dmg)  OPT_SKIP_DMG=true ;;
        --skip-qt-licenses) OPT_SKIP_QT_LICENSES=true ;;
        --clean)     OPT_CLEAN=true ;;
        --help)      usage; exit 0 ;;
        *)           die "Unknown option: $1 (--help でヘルプを表示)" ;;
    esac
    shift
done

# 公証はビルドの後なので、条件が揃っていないときはビルドの前に止める。
if [[ "$OPT_NOTARIZE" = true ]]; then
    [[ "$OPT_SIGN_IDENTITY" != "-" ]] \
        || die "--notarize には --sign-identity で Developer ID を指定してください（アドホック署名は公証できません）"
    [[ "$OPT_SKIP_DMG" = false ]] || die "--notarize と --skip-dmg は同時に指定できません"
    if [[ -z "${NOTARY_KEYCHAIN_PROFILE:-}" ]]; then
        for var in APPLE_ID APPLE_TEAM_ID APPLE_APP_PASSWORD; do
            [[ -n "${!var:-}" ]] || die "--notarize には環境変数 NOTARY_KEYCHAIN_PROFILE（推奨）または ${var} が必要です"
        done
    fi
fi

# ──────────────────────────────────────────────
# Step 1: 前提チェック
# ──────────────────────────────────────────────

info "前提ツールを確認中..."

REQUIRED_TOOLS=(cmake ninja macdeployqt codesign vtool python3)
if [[ "$OPT_SKIP_DMG" = false ]]; then
    REQUIRED_TOOLS+=(create-dmg)
fi
if [[ "$OPT_NOTARIZE" = true ]]; then
    REQUIRED_TOOLS+=(xcrun)
fi

MISSING_TOOLS=()
for tool in "${REQUIRED_TOOLS[@]}"; do
    if ! command -v "$tool" &>/dev/null; then
        MISSING_TOOLS+=("$tool")
    fi
done

if [[ ${#MISSING_TOOLS[@]} -gt 0 ]]; then
    die "以下のツールが見つかりません: ${MISSING_TOOLS[*]}
  brew install cmake ninja create-dmg
  Qt の macdeployqt は PATH に含まれている必要があります。"
fi

# P2P対局（既定で有効）: 通信プロセスは Rust（cargo）で作り、アプリは libsodium をリンクする。
# Universal Binary では入れない（Homebrew の libsodium と cargo の出力が、ビルドした Mac のアーキテクチャだけのため）
ENABLE_P2P=true
if [[ "$OPT_UNIVERSAL" = true ]]; then
    ENABLE_P2P=false
    warn "Universal Binary では P2P対局を入れません（-DENABLE_P2P_PLAY=OFF でビルドします）。"
else
    for tool in cargo pkg-config curl shasum; do
        command -v "$tool" &>/dev/null || die "${tool} が見つかりません。P2P対局のビルドに必要です。
  brew install rust libsodium pkg-config（curl・shasum は macOS に付属）"
    done
    pkg-config --exists 'libsodium >= 1.0.21' || die "libsodium（1.0.21 以上、CVE-2025-69277 修正版）が見つかりません（現在: $(pkg-config --modversion libsodium 2>/dev/null || echo 未検出)）。
  brew upgrade libsodium"
    info "cargo:       $(cargo --version)"
    info "libsodium:   $(pkg-config --modversion libsodium)"
fi

info "cmake:       $(cmake --version | head -1)"
info "ninja:       $(ninja --version)"
info "macdeployqt: $(command -v macdeployqt)"
info "最小 macOS:  ${OPT_DEPLOYMENT_TARGET}"
if [[ "$OPT_SIGN_IDENTITY" = "-" ]]; then
    info "署名:        アドホック署名"
else
    info "署名:        ${OPT_SIGN_IDENTITY}"
fi
if [[ "$OPT_SKIP_DMG" = false ]]; then
    info "create-dmg:  $(command -v create-dmg)"
fi
if [[ "$OPT_NOTARIZE" = true ]]; then
    if [[ -n "${NOTARY_KEYCHAIN_PROFILE:-}" ]]; then
        info "公証:        する（キーチェーンプロファイル: ${NOTARY_KEYCHAIN_PROFILE}）"
    else
        info "公証:        する（チーム: ${APPLE_TEAM_ID}）"
    fi
fi

# ──────────────────────────────────────────────
# Step 2: プロジェクトルートへ移動
# ──────────────────────────────────────────────

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$PROJECT_ROOT"
info "プロジェクトルート: $PROJECT_ROOT"

# ZIP に入れる詰将棋問題集。旧版などが残っていると ZIP に混ざるため、各手数1ファイルに限る。
TSUME_FILES=()
if [[ "$OPT_SKIP_DMG" = false ]]; then
    for plies in 3 5 7 9 11 13 15 17 19 21 23 25 27 29 31 33 35 37 39 41 43 45 47 49 51 53 55 57 59 61 63 65 67 69; do
        collections=(data/tsumeshogi/tsume_"${plies}"ply_*.txt)
        [[ -f "${collections[0]}" ]] || die "${plies}手詰の問題集が見つかりません。"
        [[ ${#collections[@]} -eq 1 ]] || die "${plies}手詰の問題集が複数あります: ${collections[*]}"
        TSUME_FILES+=("${collections[0]}")
    done
fi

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

info "CMake Configure (Release, Ninja)..."

CMAKE_ARGS=(
    -B "$BUILD_DIR"
    -S .
    -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    "-DCMAKE_OSX_DEPLOYMENT_TARGET=${OPT_DEPLOYMENT_TARGET}"
    -DENABLE_P2P_DOCS_AUTOMATION=OFF
    -DENABLE_P2P_PEER_OVERRIDE=OFF
    -DFETCH_SHIDARE_NNUE=ON
)

if [[ "$OPT_UNIVERSAL" = true ]]; then
    info "Universal Binary モード: arm64 + x86_64"
    CMAKE_ARGS+=("-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64")
fi
if [[ "$ENABLE_P2P" = true ]]; then
    CMAKE_ARGS+=(-DENABLE_P2P_PLAY=ON)
else
    CMAKE_ARGS+=(-DENABLE_P2P_PLAY=OFF)
fi

cmake "${CMAKE_ARGS[@]}"

# P2P対局: プレイヤー鍵をキーチェーンに置くための QtKeychain を、いま構成したアプリと同じ Qt でビルドし、
# その場所を渡して構成し直す（無いと、プレイヤー鍵の保管で「OSの鍵の保管庫」を選べない配布物になる）
if [[ "$ENABLE_P2P" = true ]]; then
    QT6_DIR=$(sed -n 's/^Qt6_DIR:[A-Z]*=//p' "$BUILD_DIR/CMakeCache.txt")
    [[ -n "$QT6_DIR" && -d "$QT6_DIR" ]] || die "アプリの構成から Qt の場所（Qt6_DIR）を読めません。"
    QT_PREFIX="$(cd "$QT6_DIR/../../.." && pwd)"
    info "Qt:          ${QT_PREFIX}"
    QTKEYCHAIN_ARG=$("$SCRIPT_DIR/build-qtkeychain-macos.sh" \
        --qt-prefix "$QT_PREFIX" --deployment-target "$OPT_DEPLOYMENT_TARGET" \
        --work-dir "$QTKEYCHAIN_WORK_DIR" | tail -1)
    [[ "$QTKEYCHAIN_ARG" == -DQt6Keychain_DIR=* ]] || die "QtKeychain をビルドできません。"
    cmake "${CMAKE_ARGS[@]}" "$QTKEYCHAIN_ARG"
    grep -q 'SBQ_HAVE_QTKEYCHAIN' "$BUILD_DIR/build.ninja" \
        || die "QtKeychain がアプリのビルドに組み込まれていません（${QTKEYCHAIN_ARG}）。"
fi

# ──────────────────────────────────────────────
# Step 5: ビルド
# ──────────────────────────────────────────────

info "ビルド中..."
ninja -C "$BUILD_DIR"

# ──────────────────────────────────────────────
# Step 6: ビルド成果物の確認
# ──────────────────────────────────────────────

info "ビルド成果物を確認中..."

if [[ ! -d "$APP_BUNDLE" ]]; then
    die "${APP_BUNDLE} が見つかりません。ビルドに失敗した可能性があります。"
fi

# 最小対応 macOS バージョンの確認（ビルドホストの OS バージョンになっていないか）
BINARY_MINOS=$(vtool -show-build "$APP_BUNDLE/Contents/MacOS/$APP_NAME" 2>/dev/null \
    | awk '/minos/ { print $2; exit }')
if [[ -z "$BINARY_MINOS" \
      || "$(normalize_version "$BINARY_MINOS")" != "$(normalize_version "$OPT_DEPLOYMENT_TARGET")" ]]; then
    die "実行ファイルの最小 macOS が ${BINARY_MINOS:-不明} です（期待値: ${OPT_DEPLOYMENT_TARGET}）。"
fi
info "最小 macOS: ${BINARY_MINOS}"

# 内蔵 USI エンジン Shidare（アプリが Contents/MacOS から起動し、定跡と評価関数は Contents/Resources/Shidare の book・eval から読む）
[[ -x "$BUNDLED_SHIDARE_EXE" ]] || die "バンドル内の Shidare が見つかりません: $BUNDLED_SHIDARE_EXE"
[[ -f "$BUNDLED_SHIDARE_BOOK" ]] || die "バンドル内の Shidare 定跡が見つかりません: $BUNDLED_SHIDARE_BOOK"
[[ -f "$BUNDLED_SHIDARE_EVAL" ]] || die "バンドル内の Shidare 評価関数（NNUE）が見つかりません: $BUNDLED_SHIDARE_EVAL"
BUNDLED_SHIDARE_MINOS=$(vtool -show-build "$BUNDLED_SHIDARE_EXE" 2>/dev/null | awk '/minos/ { print $2; exit }')
if [[ "$(normalize_version "${BUNDLED_SHIDARE_MINOS:-0}")" != "$(normalize_version "$OPT_DEPLOYMENT_TARGET")" ]]; then
    die "バンドル内 Shidare の最小 macOS が ${BUNDLED_SHIDARE_MINOS:-不明} です（期待値: ${OPT_DEPLOYMENT_TARGET}）。"
fi
info "内蔵 Shidare: $("$BUNDLED_SHIDARE_EXE" --version)（最小 macOS ${BUNDLED_SHIDARE_MINOS}）"

# P2P対局の通信プロセス（アプリが Contents/MacOS から起動する）。最小 macOS はアプリと同じにしてある
if [[ "$ENABLE_P2P" = true ]]; then
    [[ -x "$PEER_EXE" ]] || die "P2P対局の通信プロセス ${PEER_EXE} が見つかりません。"
    PEER_MINOS=$(vtool -show-build "$PEER_EXE" 2>/dev/null | awk '/minos/ { print $2; exit }')
    if [[ -z "$PEER_MINOS" ]] || ! version_le "$PEER_MINOS" "$OPT_DEPLOYMENT_TARGET"; then
        die "通信プロセスの最小 macOS が ${PEER_MINOS:-不明} です（${OPT_DEPLOYMENT_TARGET} 以下であること）。"
    fi
    info "通信プロセス: $("$PEER_EXE" --version)（最小 macOS ${PEER_MINOS}）"
    # 通信プロセスに取り込んだ Rust のライブラリのライセンス一覧（アプリに内蔵する文書）が、今の Cargo.lock と
    # 合っていなければ配布物を作らない
    python3 scripts/rust_licenses.py --check \
        || die "resources/licenses/RUST-NOTICES.md が Cargo.lock と合っていません。scripts/rust_licenses.py で作り直してください。"
fi

# 翻訳ファイルの確認
QM_COUNT=$(find "$APP_BUNDLE" -name "*.qm" 2>/dev/null | wc -l | tr -d ' ')
if [[ "$QM_COUNT" -eq 0 ]]; then
    warn ".qm 翻訳ファイルがバンドル内に見つかりません。"
    warn "翻訳が正しくビルドされているか確認してください。"
else
    info "翻訳ファイル: ${QM_COUNT} 個の .qm ファイルを検出"
fi

# ──────────────────────────────────────────────
# Step 7: macdeployqt
# ──────────────────────────────────────────────

info "macdeployqt でフレームワークをバンドル中..."
macdeployqt "$APP_BUNDLE" -verbose=2

# macdeployqt は、実行ファイルが QtSvg を直接リンクしていないと、SVG の画像形式プラグインを入れない。アプリは
# 標準以外の駒（SVG）を QImageReader で読むのでリンクには現れず、無いと、選んだ駒がすべて標準の駒で表示される。
# macdeployqt と同じ Qt から入れる（arm64 への縮小と署名は、ほかのプラグインと一緒に下で行う）。
SVG_PLUGIN="$APP_BUNDLE/Contents/PlugIns/imageformats/libqsvg.dylib"
if [[ ! -f "$SVG_PLUGIN" ]]; then
    QT_PLUGINS_DIR=$("$(dirname "$(command -v macdeployqt)")/qtpaths" -query QT_INSTALL_PLUGINS) \
        || die "Qt のプラグインの場所を調べられません（qtpaths）。"
    [[ -f "$QT_PLUGINS_DIR/imageformats/libqsvg.dylib" ]] \
        || die "Qt に SVG の画像形式プラグインがありません: $QT_PLUGINS_DIR/imageformats/libqsvg.dylib"
    mkdir -p "$(dirname "$SVG_PLUGIN")"
    cp "$QT_PLUGINS_DIR/imageformats/libqsvg.dylib" "$SVG_PLUGIN"
    info "SVG の画像形式プラグインを追加しました。"
fi

# ──────────────────────────────────────────────
# Step 7.5: 未使用の Qt 部品を削除（最小構成）
# ──────────────────────────────────────────────

# macdeployqt は Qt にあるプラグインを種類ごとにすべて配置し、仮想キーボードの
# プラグイン経由で Qt Quick / QML まで取り込む。ShogiBoardQ が使わないものは削除する。
#   - 仮想キーボード・QML・Qt Quick: 使用しない
#   - TLS: CSA 通信対局の「TLS（暗号化）」には macOS 標準の Security フレームワークを使う
#     SecureTransport バックエンドだけを残す（OpenSSL バックエンドは libssl を同梱しないと動かない）
#   - ネットワーク情報: 使用しない
#   - FFmpeg バックエンド: 駒音は macOS 標準の darwin バックエンドで再生できる
#   - SQL ドライバー: SQLite のみ使用
#   - 画像形式: 駒用の SVG、アイコン用の ICO と、盤面画像出力の JPEG / TIFF / WebP のみ残す
info "未使用の Qt 部品を削除中..."
CONTENTS="$APP_BUNDLE/Contents"
rm -rf \
    "$CONTENTS/PlugIns/platforminputcontexts" \
    "$CONTENTS/PlugIns/networkinformation" \
    "$CONTENTS/PlugIns/multimedia/libffmpegmediaplugin.dylib" \
    "$CONTENTS/Frameworks/"libav*.dylib \
    "$CONTENTS/Frameworks/"libsw*.dylib \
    "$CONTENTS/Frameworks/"QtQml*.framework \
    "$CONTENTS/Frameworks/QtQuick.framework" \
    "$CONTENTS/Frameworks/"QtVirtualKeyboard*.framework
find "$CONTENTS/PlugIns/tls" -name '*.dylib' ! -name 'libqsecuretransportbackend.dylib' -delete
find "$CONTENTS/PlugIns/sqldrivers" -name '*.dylib' ! -name 'libqsqlite.dylib' -delete
for plugin in gif wbmp macheif icns tga macjp2; do
    rm -f "$CONTENTS/PlugIns/imageformats/libq${plugin}.dylib"
done

# 削除後も全バイナリの依存先がバンドル内に揃っていることを確認する。
MISSING_DEPS=$(find "$CONTENTS" -type f \( -name '*.dylib' -o -path '*/Versions/A/Qt*' \
        -o -path "*/MacOS/$APP_NAME" \) -print0 \
    | xargs -0 otool -L 2>/dev/null \
    | awk '$1 ~ /^@rpath\/Qt/ { sub(/^@rpath\//, "", $1); sub(/\/.*/, "", $1); print $1 }' \
    | sort -u \
    | while read -r fw; do [[ -d "$CONTENTS/Frameworks/$fw" ]] || echo "$fw"; done)
[[ -z "$MISSING_DEPS" ]] || die "削除したフレームワークがまだ参照されています: $MISSING_DEPS"

# Universal Binary でなければ、Qt の x86_64 部分を取り除いて arm64 のみにする。
if [[ "$OPT_UNIVERSAL" = false ]]; then
    info "Qt のバイナリを arm64 のみに縮小中..."
    while IFS= read -r -d '' bin; do
        if lipo -archs "$bin" 2>/dev/null | grep -q x86_64; then
            lipo "$bin" -thin arm64 -output "$bin.thin"
            chmod "$(stat -f %Lp "$bin")" "$bin.thin"
            mv "$bin.thin" "$bin"
        fi
    done < <(find "$CONTENTS" -type f \( -perm +111 -o -name '*.dylib' \) -print0)
fi

# ──────────────────────────────────────────────
# Step 8: macdeployqt 後の検証
# ──────────────────────────────────────────────

info "バンドルを検証中..."

# Frameworks ディレクトリの確認
if [[ ! -d "$APP_BUNDLE/Contents/Frameworks" ]]; then
    die "Frameworks ディレクトリが存在しません。macdeployqt が失敗した可能性があります。"
fi

# PlugIns ディレクトリの確認
if [[ ! -d "$APP_BUNDLE/Contents/PlugIns" ]]; then
    warn "PlugIns ディレクトリが存在しません。"
fi

# 外部パスの残存チェック（バンドル内の全 Mach-O バイナリ・dylib・フレームワークを検査し、残存時は失敗させる）
EXTERNAL_DEPS=$(find "$CONTENTS" -type f \( -name '*.dylib' -o -path '*/Versions/*/Qt*' -o -path '*/MacOS/*' \) -print0 \
    | xargs -0 otool -L 2>/dev/null \
    | grep -E '(/usr/local/|/opt/homebrew/|/Users/)' \
    | grep -v '@' || true)

if [[ -n "$EXTERNAL_DEPS" ]]; then
    error "外部パスへの依存が残っています:"
    echo "$EXTERNAL_DEPS" >&2
    die "配布用バンドルに未バンドルの外部依存が含まれています。"
fi

# P2P対局: libsodium（Homebrew の動的ライブラリ）は macdeployqt が Frameworks に入れる。Homebrew の配布物は
# 新しい macOS 向けに作られていることがあるので、最小 macOS がアプリの対象より新しければ配布物にしない
if [[ "$ENABLE_P2P" = true ]]; then
    SODIUM_DYLIB=$(find "$APP_BUNDLE/Contents/Frameworks" -maxdepth 1 -name 'libsodium*.dylib' | head -1)
    [[ -n "$SODIUM_DYLIB" ]] || die "libsodium がバンドルにありません。macdeployqt の出力を確認してください。"
    SODIUM_MINOS=$(vtool -show-build "$SODIUM_DYLIB" 2>/dev/null | awk '/minos/ { print $2; exit }')
    if [[ -z "$SODIUM_MINOS" ]] || ! version_le "$SODIUM_MINOS" "$OPT_DEPLOYMENT_TARGET"; then
        die "同梱する libsodium の最小 macOS が ${SODIUM_MINOS:-不明} です（${OPT_DEPLOYMENT_TARGET} 以下であること）。
  対象の macOS 向けに作り直してください: MACOSX_DEPLOYMENT_TARGET=${OPT_DEPLOYMENT_TARGET} brew reinstall --build-from-source libsodium"
    fi
    info "libsodium:  $(basename "$SODIUM_DYLIB")（最小 macOS ${SODIUM_MINOS}）"
fi

info "Frameworks: $(ls "$APP_BUNDLE/Contents/Frameworks/" | wc -l | tr -d ' ') 個"
info "PlugIns:    $(find "$APP_BUNDLE/Contents/PlugIns" -type f 2>/dev/null | wc -l | tr -d ' ') 個"

# ──────────────────────────────────────────────
# Step 9: コード署名
# ──────────────────────────────────────────────

[[ -f "$APP_BUNDLE/Contents/PlugIns/sqldrivers/libqsqlite.dylib" ]] || die "SQLite ドライバーが配布物にありません。"
[[ -f "$APP_BUNDLE/Contents/PlugIns/imageformats/libqsvg.dylib" ]] \
    || die "SVG の画像形式プラグインが配布物にありません（標準以外の駒を表示できません）。"
[[ -f "$APP_BUNDLE/Contents/PlugIns/tls/libqsecuretransportbackend.dylib" ]] \
    || die "TLS プラグイン（SecureTransport バックエンド）が配布物にありません。"
[[ -f "$APP_BUNDLE/Contents/Resources/pieces/deep_ebony/Sente_fu45.svg" \
    && -f "$APP_BUNDLE/Contents/Resources/pieces/picture_sushi/sente_fu.png" ]] \
    || die "同梱の駒画像がバンドルにありません。"
[[ -f "$APP_BUNDLE/Contents/Resources/pieces/fonts/YujiSyuku-Regular.ttf" \
    && -f "$APP_BUNDLE/Contents/Resources/pieces/fonts/YujiSyuku-OFL.txt" ]] \
    || die "駒の制作に使う同梱の楷書体（とライセンスの本文）がバンドルにありません。"
[[ -f "$APP_BUNDLE/Contents/Resources/courses/castle_mino/course.json" \
    && -f "$APP_BUNDLE/Contents/Resources/courses/castle_mino/i18n/ja.json" ]] \
    || die "同梱の定跡学習コースがバンドルにありません。"
[[ "$(find "$APP_BUNDLE/Contents/Resources/tsumeshogi" -name 'tsume_*ply_*.txt' | wc -l | tr -d ' ')" -eq "${#TSUME_FILES[@]}" ]] \
    || die "付属の詰将棋問題集がバンドルにありません。"
if [[ "$OPT_SKIP_QT_LICENSES" = true ]]; then
    # Contents/MacOS/ に非コードのサブディレクトリがあると codesign が失敗するため、
    # 簡易文書を Contents/Resources/licenses へ移す。
    if [[ -d "$APP_BUNDLE/Contents/MacOS/licenses" ]]; then
        rm -rf "$APP_BUNDLE/Contents/Resources/licenses"
        mv "$APP_BUNDLE/Contents/MacOS/licenses" "$APP_BUNDLE/Contents/Resources/licenses"
    fi
    warn "Qt ライセンス文書の追加をスキップしました（Contents/Resources/licenses の簡易文書のみ）。"
else
    info "Qt ライセンスと対応ソース情報を同梱中..."
    # Qt の文書は同梱するモジュールの分だけ入れる。
    # 盤面画像出力用に qtimageformats の TIFF / WebP を残すため、そのモジュールの文書も入れる。
    python3 scripts/qt_licenses.py stage --build-dir "$BUILD_DIR" \
        --notices "${SHOGIBOARDQ_QT_LICENSE_DIR:-build/qt-licenses}" \
        --destination "$APP_BUNDLE/Contents/Resources/licenses" \
        --modules qtbase qtmultimedia qtsvg qttranslations qtimageformats
    # 通常ビルド用の簡易文書より配布用の完全な文書を優先する。
    rm -rf "$APP_BUNDLE/Contents/MacOS/licenses"
fi

# macdeployqt がバイナリを書き換えるため、内側から順に署名し直す（非推奨の --deep は使わない）。
# 署名しないとリンカ署名のみの状態になり、厳格な検証に通らない。
info "バンドルにコード署名中..."

SIGN_BASE_ARGS=(--force --sign "$OPT_SIGN_IDENTITY")
if [[ "$OPT_SIGN_IDENTITY" != "-" ]]; then
    SIGN_BASE_ARGS+=(--options runtime --timestamp)
fi

# 1. PlugIns / Frameworks 内の動的ライブラリを個別に署名
while IFS= read -r -d '' dylib; do
    codesign "${SIGN_BASE_ARGS[@]}" "$dylib"
done < <(find "$CONTENTS/PlugIns" "$CONTENTS/Frameworks" -type f -name '*.dylib' -print0 2>/dev/null)

# 2. Frameworks 内の各 .framework バンドルを署名
while IFS= read -r -d '' fw; do
    codesign "${SIGN_BASE_ARGS[@]}" "$fw"
done < <(find "$CONTENTS/Frameworks" -maxdepth 1 -type d -name '*.framework' -print0 2>/dev/null)

# 3. P2P対局の通信プロセスと内蔵 Shidare は、アプリ本体より先に単独で署名する
#    （アプリとは別の実行ファイルとして起動され、公証では Hardened Runtime とタイムスタンプ付きの署名が要る）。
#    権限（entitlements）は付けない
strip -x "$BUNDLED_SHIDARE_EXE"
codesign "${SIGN_BASE_ARGS[@]}" "$BUNDLED_SHIDARE_EXE"
if [[ "$ENABLE_P2P" = true ]]; then
    codesign "${SIGN_BASE_ARGS[@]}" "$PEER_EXE"
fi

# 4. アプリバンドル本体を最後に署名（--deep を使わず内側の署名を保持する）
codesign "${SIGN_BASE_ARGS[@]}" "$APP_BUNDLE"
codesign --verify --deep --strict --verbose=2 "$APP_BUNDLE" \
    || die "コード署名の検証に失敗しました。"
codesign --verify --strict "$BUNDLED_SHIDARE_EXE" || die "内蔵 Shidare のコード署名の検証に失敗しました。"
"$BUNDLED_SHIDARE_EXE" --version >/dev/null || die "署名した内蔵 Shidare を起動できません。"
# 評価関数（NNUE）は無くても起動し、黙って手作りの評価関数で動くので、読み込んだことを応答で確かめる
SHIDARE_READY=$(printf 'usi\nisready\nquit\n' | "$BUNDLED_SHIDARE_EXE")
[[ "$SHIDARE_READY" == *"info string evaluation NNUE "* ]] || die "内蔵 Shidare が評価関数（NNUE）を読み込みません。"
if [[ "$ENABLE_P2P" = true ]]; then
    codesign --verify --strict "$PEER_EXE" || die "通信プロセスのコード署名の検証に失敗しました。"
    "$PEER_EXE" --version >/dev/null || die "署名した通信プロセスを起動できません。"
fi

# ──────────────────────────────────────────────
# Step 10: DMG 作成
# ──────────────────────────────────────────────

if [[ "$OPT_SKIP_DMG" = true ]]; then
    info "DMG 作成をスキップしました。"
    info "出力: $APP_BUNDLE"
    exit 0
fi

info "DMG を作成中..."

# 既存の DMG を削除
if [[ -f "$DMG_NAME" ]]; then
    info "既存の ${DMG_NAME} を削除中..."
    rm -f "$DMG_NAME"
fi

create-dmg \
    --volname "$APP_NAME" \
    --volicon "$ICON_PATH" \
    --window-pos 200 120 \
    --window-size 600 400 \
    --icon-size 100 \
    --icon "${APP_NAME}.app" 150 190 \
    --hide-extension "${APP_NAME}.app" \
    --app-drop-link 450 190 \
    "$DMG_NAME" \
    "$APP_BUNDLE"

# Developer ID のときは DMG にも署名する（アドホック署名のときは今までどおり署名しない）。
if [[ "$OPT_SIGN_IDENTITY" != "-" ]]; then
    info "DMG にコード署名中..."
    codesign --force --sign "$OPT_SIGN_IDENTITY" --timestamp "$DMG_NAME"
    codesign --verify --strict "$DMG_NAME" || die "DMG のコード署名の検証に失敗しました。"
fi

# ──────────────────────────────────────────────
# Step 10.5: 公証（--notarize）
# ──────────────────────────────────────────────

# ZIP にはステープル済みの DMG を入れるため、ZIP を作る前に公証する。
if [[ "$OPT_NOTARIZE" = true ]]; then
    info "DMG を公証に提出中（数分かかります）..."
    # 却下されたときも ID と状態を表示できるよう、終了コードではなく JSON の status で判定する。
    # キーチェーンプロファイル（NOTARY_KEYCHAIN_PROFILE）が指定されていればプロセス引数にパスワードを出さない。
    if [[ -n "${NOTARY_KEYCHAIN_PROFILE:-}" ]]; then
        NOTARY_JSON=$(xcrun notarytool submit "$DMG_NAME" \
            --keychain-profile "$NOTARY_KEYCHAIN_PROFILE" \
            --wait --output-format json) || true
    else
        NOTARY_JSON=$(xcrun notarytool submit "$DMG_NAME" \
            --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD" \
            --wait --output-format json) || true
    fi
    notary_field() {
        python3 -c 'import json, sys
try:
    print(json.loads(sys.argv[1]).get(sys.argv[2], ""))
except ValueError:
    print("")' "$NOTARY_JSON" "$1"
    }
    NOTARY_ID=$(notary_field id)
    NOTARY_STATUS=$(notary_field status)
    if [[ "$NOTARY_STATUS" != "Accepted" ]]; then
        [[ -z "$NOTARY_JSON" ]] || printf '%s\n' "$NOTARY_JSON" >&2
        die "公証が通りませんでした（status: ${NOTARY_STATUS:-不明}）。
  理由は xcrun notarytool log ${NOTARY_ID:-<ID>} --apple-id ... --team-id ... --password ... で確認してください。"
    fi
    info "公証済み: ${NOTARY_ID}"
    xcrun stapler staple "$DMG_NAME"
    xcrun stapler validate "$DMG_NAME" || die "DMG のステープルの検証に失敗しました。"
fi

# ──────────────────────────────────────────────
# Step 11: 配布 ZIP 作成
# ──────────────────────────────────────────────

# 問題集と通常対局用エンジンは、ZIP 展開後すぐファイル選択できるよう DMG の外に配置する。
info "DMG・問題集・Shidare を含む ZIP を作成中..."
[[ -x "$SHIDARE_EXE" ]] || die "Shidare が見つかりません: $SHIDARE_EXE"
[[ -f "$SHIDARE_BOOK" ]] || die "Shidare の定跡が見つかりません: $SHIDARE_BOOK"
[[ -f "$SHIDARE_EVAL" ]] || die "Shidare の評価関数（NNUE）が見つかりません: $SHIDARE_EVAL"
SHIDARE_MINOS=$(vtool -show-build "$SHIDARE_EXE" 2>/dev/null | awk '/minos/ { print $2; exit }')
if [[ "$(normalize_version "${SHIDARE_MINOS:-0}")" != "$(normalize_version "$OPT_DEPLOYMENT_TARGET")" ]]; then
    die "Shidare の最小 macOS が ${SHIDARE_MINOS:-不明} です（期待値: ${OPT_DEPLOYMENT_TARGET}）。"
fi
rm -rf "$PACKAGE_DIR" "$ZIP_NAME"
mkdir -p "$PACKAGE_DIR/data/tsumeshogi" "$PACKAGE_DIR/Shidare/book" "$PACKAGE_DIR/Shidare/eval"
cp "$DMG_NAME" "$PACKAGE_DIR/"
cp "${TSUME_FILES[@]}" data/tsumeshogi/README.md "$PACKAGE_DIR/data/tsumeshogi/"
cp Shidare/README.md "$PACKAGE_DIR/Shidare/"
install -m755 "$SHIDARE_EXE" "$PACKAGE_DIR/Shidare/shidare"
# strip で署名が外れるため、アプリと同じ ID で署名し直す。
strip -x "$PACKAGE_DIR/Shidare/shidare"
SHIDARE_SIGN_ARGS=(--force --sign "$OPT_SIGN_IDENTITY")
if [[ "$OPT_SIGN_IDENTITY" != "-" ]]; then
    SHIDARE_SIGN_ARGS+=(--options runtime --timestamp)
fi
codesign "${SHIDARE_SIGN_ARGS[@]}" "$PACKAGE_DIR/Shidare/shidare"
codesign --verify --strict "$PACKAGE_DIR/Shidare/shidare" \
    || die "Shidare のコード署名の検証に失敗しました。"
# Shidare は実行ファイルの横の book/shidare_book.db を定跡、eval/shidare.nnue を評価関数として読む。
cp "$SHIDARE_BOOK" "$PACKAGE_DIR/Shidare/book/"
cp "$SHIDARE_EVAL" "$PACKAGE_DIR/Shidare/eval/"
cp resources/platform/README-macos.md "$PACKAGE_DIR/README.md"
cp LICENSE "$PACKAGE_DIR/"
# 拡張属性や ._ ファイルを入れない（-X）。
(cd "$BUILD_DIR" && zip -qrX "$PROJECT_ROOT/$ZIP_NAME" "$(basename "$PACKAGE_DIR")")

# ──────────────────────────────────────────────
# 完了
# ──────────────────────────────────────────────

info "ビルド完了!"
info "アプリバンドル: $APP_BUNDLE"
info "DMG ファイル:   $DMG_NAME"
info "ZIP ファイル:   $ZIP_NAME"
