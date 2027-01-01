#
# Windows ビルドスクリプト for ShogiBoardQ
#
# Release ビルド → windeployqt → ZIP 作成を一括実行する。
# ZIP には ShogiBoardQ・shogiboardq-cli・P2P対局の通信プロセス shogiboardq-peer と libsodium.dll・
# Shidare（通常対局用 USI エンジンとその定跡・評価関数）と data/tsumeshogi の詰将棋問題集（3〜69手詰の各1ファイル）を
# 同梱する。
# P2P対局のプレイヤー鍵を Windows の資格情報マネージャーに置くための QtKeychain は、
# scripts/build-qtkeychain-windows.ps1 がアプリと同じ Qt でソースからビルドし、アプリに静的に取り込む
# （build-qtkeychain-release/ に残して使い回す）。
# 詳細: docs/dev/windows-build-and-release.md
#
# Usage:
#   .\scripts\build-windows.ps1 [OPTIONS]
#
# Options:
#   -Clean       build ディレクトリを削除してからビルド
#   -SkipZip     ZIP 作成をスキップ
#   -BuildDir    ビルドディレクトリ（既定: build）
#   -DeployDir   配布用ディレクトリ（既定: deploy）
#   -ZipPath     作成する ZIP ファイル（既定: ShogiBoardQ-windows.zip）
#   -SodiumRoot  libsodium の公式のビルド済みの配布物（libsodium-<版>-msvc.zip）を展開した中の libsodium フォルダ
#                （include\ と x64\ がある。既定: 環境変数 SODIUM_ROOT）。P2P対局のビルドに使う
#   -NoP2p       P2P対局を入れずにビルドする（Rust と libsodium が要らない）
#   -Help        このヘルプを表示
#
# Prerequisites:
#   - Visual Studio 2019/2022（C++ デスクトップ開発）
#   - Qt 6.x (Widgets, Network, Multimedia, LinguistTools)
#   - CMake 3.16+
#   - Ninja（推奨）
#   - Rust 1.85+（rustup の x86_64-pc-windows-msvc）と libsodium 1.0.21+ のビルド済みの配布物（P2P対局）
#
# 実行前に以下のいずれかで環境を準備:
#   - "Developer PowerShell for VS 2022" を使用
#   - または Qt の環境変数を設定済みの PowerShell を使用

param(
    [switch]$Clean,
    [switch]$SkipZip,
    [string]$BuildDir = "build",
    [string]$DeployDir = "deploy",
    [string]$ZipPath = "ShogiBoardQ-windows.zip",
    [string]$SodiumRoot = $env:SODIUM_ROOT,
    [switch]$NoP2p,
    [switch]$Help
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# ──────────────────────────────────────────────
# 定数
# ──────────────────────────────────────────────

$APP_NAME = "ShogiBoardQ"
$CLI_NAME = "shogiboardq-cli"
# P2P対局の通信プロセス（Rust。CMake が cargo でビルドして実行ファイルと同じフォルダに置く）
$PEER_NAME = "shogiboardq-peer"
$BUILD_DIR = $BuildDir
$DEPLOY_DIR = $DeployDir
$ZIP_NAME = $ZipPath
# 同梱する詰将棋問題集の手数（各手数 data/tsumeshogi/tsume_<手数>ply_*.txt が1ファイルだけあること）
$TSUME_PLIES = @(3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 43, 45, 47, 49, 51, 53, 55, 57, 59, 61, 63, 65, 67, 69)
# 配布用の QtKeychain のビルド先（-Clean でも消さずに使い回す。開発用の build-qtkeychain/ とは分ける）
$QTKEYCHAIN_WORK_DIR = "build-qtkeychain-release"

# ──────────────────────────────────────────────
# ヘルパー関数
# ──────────────────────────────────────────────

function Write-Info($msg)  { Write-Host "==> $msg" -ForegroundColor Cyan }
function Write-Warn($msg)  { Write-Host "==> WARNING: $msg" -ForegroundColor Yellow }
function Write-Err($msg)   { Write-Host "==> ERROR: $msg" -ForegroundColor Red }

function Stop-WithError($msg) {
    Write-Err $msg
    exit 1
}

# MSVC ランタイム DLL（Microsoft.VC*.CRT）のディレクトリを探す。
# vcvarsall / Developer PowerShell が設定する VCToolsRedistDir を優先し、
# 未設定の場合は vswhere で Visual Studio のインストール先から探す。
function Find-VcRuntimeDir($arch) {
    $redistRoots = @()
    if ($env:VCToolsRedistDir) {
        $redistRoots += $env:VCToolsRedistDir
    } else {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path $vswhere) {
            $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
            if ($vsPath) {
                # バージョン番号のディレクトリ（例: 14.51.36231）を新しい順に候補とする
                $redistRoots += Get-ChildItem -Path (Join-Path $vsPath "VC\Redist\MSVC") -Directory -ErrorAction SilentlyContinue |
                    Where-Object { $_.Name -match '^\d+(\.\d+)+$' } |
                    Sort-Object { [version]$_.Name } -Descending |
                    ForEach-Object { $_.FullName }
            }
        }
    }

    foreach ($root in $redistRoots) {
        $crtDir = Get-ChildItem -Path (Join-Path $root $arch) -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending |
            Select-Object -First 1
        if ($crtDir) {
            return $crtDir.FullName
        }
    }
    return $null
}

function Show-Usage {
    @"
Usage: .\scripts\build-windows.ps1 [OPTIONS]

Windows 用の Release ビルド〜ZIP 作成を一括実行するスクリプト。

Options:
  -Clean       build ディレクトリを削除してからビルド
  -SkipZip     ZIP 作成をスキップ（deploy フォルダのみ生成）
  -BuildDir    ビルドディレクトリ（既定: build）
  -DeployDir   配布用ディレクトリ（既定: deploy）
  -ZipPath     作成する ZIP ファイル（既定: ShogiBoardQ-windows.zip）
  -SodiumRoot  libsodium のビルド済みの配布物（libsodium-<版>-msvc.zip）を展開した中の
               libsodium フォルダ（既定: 環境変数 SODIUM_ROOT）。P2P対局のビルドに使う
  -NoP2p       P2P対局を入れずにビルドする（Rust と libsodium が要らない）
  -Help        このヘルプを表示

Examples:
  # 通常ビルド + ZIP 作成
  .\scripts\build-windows.ps1

  # クリーンビルド、ZIP なし
  .\scripts\build-windows.ps1 -Clean -SkipZip

  # 版ごとのディレクトリにビルドする
  .\scripts\build-windows.ps1 -BuildDir build\msvc-release-2026.10.07 ``
      -DeployDir build\releases\2026.10.07-windows\deploy ``
      -ZipPath build\releases\2026.10.07-windows\ShogiBoardQ-windows.zip
"@
}

if ($Help) {
    Show-Usage
    exit 0
}

# ──────────────────────────────────────────────
# Step 1: 前提チェック
# ──────────────────────────────────────────────

Write-Info "前提ツールを確認中..."

# CMake
$cmakeExe = Get-Command cmake -ErrorAction SilentlyContinue
if (-not $cmakeExe) {
    Stop-WithError "cmake が見つかりません。Visual Studio または CMake をインストールしてください。"
}
Write-Info "cmake: $(cmake --version | Select-Object -First 1)"

# Ninja（オプションだが推奨）
$ninjaExe = Get-Command ninja -ErrorAction SilentlyContinue
if ($ninjaExe) {
    $generator = "Ninja"
    Write-Info "ninja: $(ninja --version)"
} else {
    Write-Warn "ninja が見つかりません。Visual Studio ジェネレータを使用します。"
    Write-Warn "Ninja の使用を推奨します: winget install Ninja-build.Ninja"
    $generator = $null
}

# MSVC コンパイラ
$clExe = Get-Command cl -ErrorAction SilentlyContinue
if (-not $clExe) {
    Write-Warn "cl.exe が見つかりません。"
    Write-Warn "Developer PowerShell for VS 2022 から実行するか、"
    Write-Warn "vcvarsall.bat を事前に実行してください。"
    if ($generator -eq "Ninja") {
        Stop-WithError "Ninja ビルドには cl.exe が PATH に必要です。"
    }
}

# windeployqt
$windeployqtExe = Get-Command windeployqt -ErrorAction SilentlyContinue
if (-not $windeployqtExe) {
    # Qt の bin ディレクトリを探す
    $qtBinCandidates = @(
        "$env:Qt6_DIR/../../bin",
        "$env:QTDIR/bin",
        "$env:QTDIR6/bin"
    )
    foreach ($candidate in $qtBinCandidates) {
        if (Test-Path "$candidate/windeployqt.exe") {
            $env:PATH = "$candidate;$env:PATH"
            $windeployqtExe = Get-Command windeployqt -ErrorAction SilentlyContinue
            break
        }
    }
    if (-not $windeployqtExe) {
        Stop-WithError "windeployqt が見つかりません。Qt の bin ディレクトリを PATH に追加してください。"
    }
}
Write-Info "windeployqt: $($windeployqtExe.Source)"

# P2P対局（既定で有効）: 通信プロセスは Rust（cargo）で作り、アプリは libsodium をリンクする
if ($NoP2p) {
    Write-Warn "P2P対局を入れずにビルドします（-NoP2p）。"
} else {
    $cargoExe = Get-Command cargo -ErrorAction SilentlyContinue
    if (-not $cargoExe) {
        Stop-WithError "cargo が見つかりません。P2P対局のビルドに必要です。https://rustup.rs/ から Rust を入れるか、-NoP2p を付けてください。"
    }
    Write-Info "cargo: $(cargo --version)"
    if (-not $SodiumRoot -or -not (Test-Path (Join-Path $SodiumRoot "include/sodium.h"))) {
        Stop-WithError "libsodium が見つかりません。公式のビルド済みの配布物（libsodium-<版>-msvc.zip）を展開し、中の libsodium フォルダを -SodiumRoot（または環境変数 SODIUM_ROOT）で指定するか、-NoP2p を付けてください。"
    }
    $SodiumRoot = (Resolve-Path $SodiumRoot).Path
    $sodiumVersionHeader = Join-Path $SodiumRoot "include/sodium/version.h"
    if (-not (Test-Path $sodiumVersionHeader)) {
        Stop-WithError "libsodium のバージョンヘッダが見つかりません: $sodiumVersionHeader"
    }
    $sodiumVerMatch = Select-String -Path $sodiumVersionHeader -Pattern '#define\s+SODIUM_VERSION_STRING\s+"([0-9]+\.[0-9]+\.[0-9]+)"' | Select-Object -First 1
    if (-not $sodiumVerMatch) {
        Stop-WithError "libsodium のバージョンを $sodiumVersionHeader から読み取れません。"
    }
    $sodiumVer = [version]$sodiumVerMatch.Matches[0].Groups[1].Value
    if ($sodiumVer -lt [version]"1.0.21") {
        Stop-WithError "libsodium $sodiumVer は 1.0.21 未満です（CVE-2025-69277 修正版 1.0.21 以上を使用してください）。"
    }
    Write-Info "libsodium: $sodiumVer ($SodiumRoot)"
}

# MSVC ランタイム DLL（配布先に Visual C++ 再頒布可能パッケージがなくても起動できるよう同梱する）
$targetArch = if ($env:VSCMD_ARG_TGT_ARCH) { $env:VSCMD_ARG_TGT_ARCH } else { "x64" }
$vcRuntimeDir = Find-VcRuntimeDir $targetArch
if (-not $vcRuntimeDir) {
    Stop-WithError "MSVC ランタイム DLL（Microsoft.VC*.CRT）が見つかりません。Developer PowerShell for VS から実行してください。"
}
Write-Info "MSVC ランタイム: $vcRuntimeDir"

# ──────────────────────────────────────────────
# Step 2: プロジェクトルートへ移動
# ──────────────────────────────────────────────

$SCRIPT_DIR = Split-Path -Parent $MyInvocation.MyCommand.Path
$PROJECT_ROOT = Split-Path -Parent $SCRIPT_DIR
Set-Location $PROJECT_ROOT
Write-Info "プロジェクトルート: $PROJECT_ROOT"

# ──────────────────────────────────────────────
# Step 3: クリーン（オプション）
# ──────────────────────────────────────────────

if ($Clean) {
    Write-Info "build ディレクトリを削除中..."
    if (Test-Path $BUILD_DIR) {
        Remove-Item -Recurse -Force $BUILD_DIR
    }
    if (Test-Path $DEPLOY_DIR) {
        Remove-Item -Recurse -Force $DEPLOY_DIR
    }
}

# ──────────────────────────────────────────────
# Step 4: CMake Configure
# ──────────────────────────────────────────────

Write-Info "CMake Configure (Release)..."

$cmakeArgs = @(
    "-B", $BUILD_DIR,
    "-S", ".",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DENABLE_P2P_DOCS_AUTOMATION=OFF",
    "-DENABLE_P2P_PEER_OVERRIDE=OFF",
    "-DFETCH_SHIDARE_NNUE=ON"
)

if ($generator) {
    $cmakeArgs += @("-G", $generator)
}

if ($NoP2p) {
    $cmakeArgs += "-DENABLE_P2P_PLAY=OFF"
} else {
    $cmakeArgs += @("-DENABLE_P2P_PLAY=ON", "-DSODIUM_ROOT=$SodiumRoot")
}

cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) {
    Stop-WithError "CMake Configure に失敗しました。"
}

# P2P対局: プレイヤー鍵を資格情報マネージャーに置くための QtKeychain を、いま構成したアプリと同じ Qt でビルドし、
# その場所を渡して構成し直す（無いと、プレイヤー鍵の保管で「OSの鍵の保管庫」を選べない配布物になる）
if (-not $NoP2p) {
    $cachePath = Join-Path $BUILD_DIR "CMakeCache.txt"
    $qt6DirLine = Select-String -Path $cachePath -Pattern '^Qt6_DIR:[A-Z]*=(.+)$' | Select-Object -First 1
    if (-not $qt6DirLine -or -not (Test-Path $qt6DirLine.Matches[0].Groups[1].Value)) {
        Stop-WithError "アプリの構成から Qt の場所（Qt6_DIR）を読めません。"
    }
    $qtPrefix = (Resolve-Path (Join-Path $qt6DirLine.Matches[0].Groups[1].Value "..\..\..")).Path
    Write-Info "Qt: $qtPrefix"
    $qtKeychainArg = & (Join-Path $SCRIPT_DIR "build-qtkeychain-windows.ps1") -QtPrefix $qtPrefix -WorkDir $QTKEYCHAIN_WORK_DIR |
        Select-Object -Last 1
    if ($LASTEXITCODE -ne 0 -or "$qtKeychainArg" -notlike "-DQt6Keychain_DIR=*") {
        Stop-WithError "QtKeychain をビルドできません。"
    }
    cmake @cmakeArgs $qtKeychainArg
    if ($LASTEXITCODE -ne 0) {
        Stop-WithError "CMake Configure に失敗しました。"
    }
    $qtKeychainFound = Select-String -Path $cachePath -Pattern '^Qt6Keychain_DIR:[A-Z]*=' |
        Where-Object { $_.Line -notmatch 'NOTFOUND$' }
    if (-not $qtKeychainFound) {
        Stop-WithError "QtKeychain がアプリのビルドに組み込まれていません（$qtKeychainArg）。"
    }
}

# ──────────────────────────────────────────────
# Step 5: ビルド
# ──────────────────────────────────────────────

Write-Info "ビルド中..."

if ($generator -eq "Ninja") {
    ninja -C $BUILD_DIR
} else {
    cmake --build $BUILD_DIR --config Release
}

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "ビルドに失敗しました。"
}

# ──────────────────────────────────────────────
# Step 6: ビルド成果物の確認
# ──────────────────────────────────────────────

Write-Info "ビルド成果物を確認中..."

# exe の検索（Ninja: build/ 直下、VS: build/Release/）
$exePath = $null
$searchPaths = @(
    "$BUILD_DIR/${APP_NAME}.exe",
    "$BUILD_DIR/Release/${APP_NAME}.exe"
)
foreach ($path in $searchPaths) {
    if (Test-Path $path) {
        $exePath = $path
        break
    }
}

if (-not $exePath) {
    Stop-WithError "${APP_NAME}.exe が見つかりません。ビルドに失敗した可能性があります。"
}

Write-Info "実行ファイル: $exePath"

$exeDir = Split-Path -Parent $exePath

# shogiboardq-cli（MCP サーバーが呼び出す CLI）
$cliPath = Join-Path $exeDir "${CLI_NAME}.exe"
if (-not (Test-Path $cliPath)) {
    Stop-WithError "${CLI_NAME}.exe が見つかりません: $cliPath"
}

# P2P対局の通信プロセスと libsodium.dll（どちらもビルドがアプリの隣に置く）
$peerPath = Join-Path $exeDir "${PEER_NAME}.exe"
$sodiumDllPath = Join-Path $exeDir "libsodium.dll"
if (-not $NoP2p) {
    foreach ($path in @($peerPath, $sodiumDllPath)) {
        if (-not (Test-Path $path)) {
            Stop-WithError "P2P対局のファイルが見つかりません: $path"
        }
    }
    Write-Info "通信プロセス: $peerPath"
    # 通信プロセスに取り込んだ Rust のライブラリのライセンス一覧（アプリに内蔵する文書）が、今の Cargo.lock と
    # 合っていなければ配布物を作らない（Python があるときだけ確かめる。試験 tst_rust_licenses でも確かめる）
    $pythonExe = Get-Command python -ErrorAction SilentlyContinue
    if ($pythonExe) {
        python scripts/rust_licenses.py --check
        if ($LASTEXITCODE -ne 0) {
            Stop-WithError "resources/licenses/RUST-NOTICES.md が Cargo.lock と合っていません。scripts/rust_licenses.py で作り直してください。"
        }
    } else {
        Write-Warn "python が見つからないので、RUST-NOTICES.md と Cargo.lock の照合を省きます。"
    }
}

# Shidare（Ninja: build/Shidare/、VS: build/Shidare/Release/）
$shidarePath = $null
foreach ($path in @("$BUILD_DIR/Shidare/shidare.exe", "$BUILD_DIR/Shidare/Release/shidare.exe")) {
    if (Test-Path $path) {
        $shidarePath = $path
        break
    }
}
if (-not $shidarePath) {
    Stop-WithError "Shidare（shidare.exe）が見つかりません。"
}
Write-Info "Shidare: $shidarePath"

# Shidare の定跡。ビルド時に shidare.exe の横の book/ にコピーされる。
# Shidare は実行ファイル横の book/shidare_book.db を読むため、配布物でも Shidare/book/ に置く。
$shidareBookPath = Join-Path (Split-Path -Parent $shidarePath) "book/shidare_book.db"
if (-not (Test-Path $shidareBookPath)) {
    Stop-WithError "Shidare の定跡（shidare_book.db）が見つかりません: $shidareBookPath"
}
Write-Info "Shidare 定跡: $shidareBookPath"
# Shidare の評価関数（NNUE のモデル）。構成のときに取得し、ビルド時に shidare.exe の横の eval/ にコピーされる。
$shidareEvalPath = Join-Path (Split-Path -Parent $shidarePath) "eval/shidare.nnue"
if (-not (Test-Path $shidareEvalPath)) {
    Stop-WithError "Shidare の評価関数（shidare.nnue）が見つかりません: $shidareEvalPath"
}
Write-Info "Shidare 評価関数: $shidareEvalPath"

# 詰将棋問題集。旧版などが残っていると ZIP に混ざるため、各手数1ファイルに限る。
$tsumeFiles = @()
foreach ($plies in $TSUME_PLIES) {
    $collections = @(Get-ChildItem -Path "data/tsumeshogi" -Filter "tsume_${plies}ply_*.txt" -File -ErrorAction SilentlyContinue)
    if ($collections.Count -eq 0) {
        Stop-WithError "${plies}手詰の問題集が見つかりません。"
    }
    if ($collections.Count -gt 1) {
        Stop-WithError "${plies}手詰の問題集が複数あります: $($collections.Name -join ', ')"
    }
    $tsumeFiles += $collections[0]
}
Write-Info "問題集: $($tsumeFiles.Name -join ', ')"

# 翻訳ファイルの確認
$qmFiles = Get-ChildItem -Path $exeDir -Filter "*.qm" -ErrorAction SilentlyContinue
if ($qmFiles) {
    Write-Info "翻訳ファイル: $(@($qmFiles).Count) 個の .qm ファイルを検出"
} else {
    Write-Warn ".qm 翻訳ファイルが見つかりません。"
}

# ──────────────────────────────────────────────
# Step 7: deploy ディレクトリ作成
# ──────────────────────────────────────────────

Write-Info "deploy ディレクトリを作成中..."

if (Test-Path $DEPLOY_DIR) {
    Remove-Item -Recurse -Force $DEPLOY_DIR
}
New-Item -ItemType Directory -Path $DEPLOY_DIR | Out-Null

# exe をコピー
Copy-Item $exePath $DEPLOY_DIR
Copy-Item $cliPath $DEPLOY_DIR
# P2P対局の通信プロセスと libsodium.dll は、アプリと同じフォルダに置く（アプリがそこから起動・読み込みする）
if (-not $NoP2p) {
    Copy-Item $peerPath $DEPLOY_DIR
    Copy-Item $sodiumDllPath $DEPLOY_DIR
}

# Shidare と問題集。ZIP 展開後すぐ利用できるよう exe の横に置く。
$deployShidareDir = Join-Path $DEPLOY_DIR "Shidare"
$deployTsumeDir = Join-Path $DEPLOY_DIR "data/tsumeshogi"
$deployShidareBookDir = Join-Path $deployShidareDir "book"
$deployShidareEvalDir = Join-Path $deployShidareDir "eval"
New-Item -ItemType Directory -Path $deployShidareDir, $deployShidareBookDir, $deployShidareEvalDir, $deployTsumeDir | Out-Null
Copy-Item $shidarePath $deployShidareDir
Copy-Item $shidareBookPath $deployShidareBookDir
Copy-Item $shidareEvalPath $deployShidareEvalDir
foreach ($tsume in $tsumeFiles) {
    Copy-Item $tsume.FullName $deployTsumeDir
}

# ライセンス（アプリ内蔵の表示とあわせて、ルートの LICENSE を収録する）
Copy-Item "LICENSE" $DEPLOY_DIR

# .qm ファイルをコピー
if ($qmFiles) {
    foreach ($qm in $qmFiles) {
        Copy-Item $qm.FullName $DEPLOY_DIR
    }
}

# 同梱の追加駒セット（アプリ・CLI が実行ファイルと同じフォルダの pieces/ から読み込む）
$piecesSrcDir = Join-Path $exeDir "pieces"
foreach ($pieceFile in @("deep_ebony/Sente_fu45.svg", "picture_sushi/sente_fu.png")) {
    if (-not (Test-Path (Join-Path $piecesSrcDir $pieceFile))) {
        Stop-WithError "同梱の駒画像が見つかりません: $piecesSrcDir/$pieceFile"
    }
}
# 駒の制作に使う同梱の楷書体（と、ライセンスの本文）
foreach ($fontFile in @("fonts/YujiSyuku-Regular.ttf", "fonts/YujiSyuku-OFL.txt")) {
    if (-not (Test-Path (Join-Path $piecesSrcDir $fontFile))) {
        Stop-WithError "駒の制作に使う同梱の楷書体が見つかりません: $piecesSrcDir/$fontFile"
    }
}
Copy-Item -Recurse -Force $piecesSrcDir (Join-Path $DEPLOY_DIR "pieces")

# 同梱の定跡学習コースパック（アプリ・CLI が実行ファイルと同じフォルダの courses/ から読み込む）
$coursesSrcDir = Join-Path $exeDir "courses"
foreach ($courseFile in @("castle_mino/course.json", "castle_mino/i18n/ja.json")) {
    if (-not (Test-Path (Join-Path $coursesSrcDir $courseFile))) {
        Stop-WithError "同梱の定跡学習コースが見つかりません: $coursesSrcDir/$courseFile"
    }
}
Copy-Item -Recurse -Force $coursesSrcDir (Join-Path $DEPLOY_DIR "courses")

# ──────────────────────────────────────────────
# Step 8: windeployqt
# ──────────────────────────────────────────────

Write-Info "windeployqt で Qt DLL をデプロイ中..."

$deployExePath = Join-Path $DEPLOY_DIR "${APP_NAME}.exe"
# --no-compiler-runtime: vc_redist.x64.exe を同梱せず、次のステップでランタイム DLL を直接コピーする
$deployCliPath = Join-Path $DEPLOY_DIR "${CLI_NAME}.exe"
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime $deployExePath $deployCliPath

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "windeployqt に失敗しました。"
}

# shogiboardq-cli は画面の無い環境でも盤面を描画できるよう offscreen プラットフォームを既定にする。
# windeployqt は qoffscreen.dll をコピーしないため、Qt のプラグインディレクトリから追加する。
$qtPluginsDir = Join-Path (Split-Path -Parent (Split-Path -Parent $windeployqtExe.Source)) "plugins"
$offscreenPlugin = Join-Path $qtPluginsDir "platforms/qoffscreen.dll"
if (-not (Test-Path $offscreenPlugin)) {
    Stop-WithError "qoffscreen.dll が見つかりません: $offscreenPlugin"
}
Copy-Item $offscreenPlugin (Join-Path $DEPLOY_DIR "platforms")

# ──────────────────────────────────────────────
# Step 8.5: MSVC ランタイム DLL のコピー
# ──────────────────────────────────────────────

Write-Info "MSVC ランタイム DLL をコピー中..."

$runtimeDlls = Get-ChildItem -Path $vcRuntimeDir -Filter "*.dll"
if (-not $runtimeDlls) {
    Stop-WithError "$vcRuntimeDir に DLL がありません。"
}
foreach ($dll in $runtimeDlls) {
    Copy-Item $dll.FullName $DEPLOY_DIR
}
Write-Info "MSVC ランタイム DLL: $(@($runtimeDlls).Count) 個をコピー"

# Shidare は別ディレクトリにあり exe の横の DLL しか探さないため、Shidare/ にも置く。
# shidare.exe が読み込むのは次の3個だけなので、それ以外は置かない。
$shidareRuntimeDlls = @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll")
foreach ($dll in $shidareRuntimeDlls) {
    $src = Join-Path $vcRuntimeDir $dll
    if (-not (Test-Path $src)) {
        Stop-WithError "$vcRuntimeDir に $dll がありません。"
    }
    Copy-Item $src $deployShidareDir
}

# ──────────────────────────────────────────────
# Step 9: デプロイ後の検証
# ──────────────────────────────────────────────

if (-not (Test-Path "$DEPLOY_DIR/sqldrivers/qsqlite.dll")) { Stop-WithError "SQLite ドライバーが配布物にありません。" }
# Windows 配布では外部のライセンス文書・Shidare ソースを収録しない。
# アプリ内蔵のライセンス表示は維持する。
foreach ($excluded in @("licenses", "Shidare/source")) {
    if (Test-Path (Join-Path $DEPLOY_DIR $excluded)) {
        Stop-WithError "Windows 配布物に収録対象外の $excluded が含まれています。"
    }
}

Write-Info "デプロイを検証中..."

$deployedFiles = Get-ChildItem -Path $DEPLOY_DIR -Recurse -File
# @() で配列化する（StrictMode では単一要素のとき .Count が参照できないため）
$dllCount = @($deployedFiles | Where-Object { $_.Extension -eq ".dll" }).Count
$exeCount = @($deployedFiles | Where-Object { $_.Extension -eq ".exe" }).Count
$qmCount  = @($deployedFiles | Where-Object { $_.Extension -eq ".qm" }).Count

Write-Info "ファイル数: exe=$exeCount, dll=$dllCount, qm=$qmCount"

# 必須 DLL の確認
$requiredDlls = @("Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll", "Qt6Multimedia.dll", "Qt6Sql.dll")
$missingDlls = @()
foreach ($dll in $requiredDlls) {
    if (-not (Test-Path (Join-Path $DEPLOY_DIR $dll))) {
        $missingDlls += $dll
    }
}

if ($missingDlls.Count -gt 0) {
    Write-Warn "以下の DLL が見つかりません: $($missingDlls -join ', ')"
    Write-Warn "windeployqt の出力を確認してください。"
} else {
    Write-Info "必須 Qt DLL: すべて存在を確認"
}

# MSVC ランタイム DLL の確認（欠けていると VC++ 再頒布可能パッケージのない環境で起動できない）
$requiredRuntimeDlls = @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll")
$missingRuntimeDlls = @()
foreach ($dll in $requiredRuntimeDlls) {
    if (-not (Test-Path (Join-Path $DEPLOY_DIR $dll))) {
        $missingRuntimeDlls += $dll
    }
}

if ($missingRuntimeDlls.Count -gt 0) {
    Stop-WithError "以下の MSVC ランタイム DLL が見つかりません: $($missingRuntimeDlls -join ', ')"
} else {
    Write-Info "MSVC ランタイム DLL: すべて存在を確認"
}

# P2P対局の通信プロセスと libsodium.dll の確認
if (-not $NoP2p) {
    foreach ($name in @("${PEER_NAME}.exe", "libsodium.dll")) {
        if (-not (Test-Path (Join-Path $DEPLOY_DIR $name))) {
            Stop-WithError "P2P対局のファイルが配布物にありません: $name"
        }
    }
    Write-Info "P2P対局（${PEER_NAME}.exe・libsodium.dll）: OK"
}

# Shidare・問題集の確認
foreach ($dll in $shidareRuntimeDlls) {
    if (-not (Test-Path (Join-Path $deployShidareDir $dll))) {
        Stop-WithError "Shidare 用の MSVC ランタイム DLL が見つかりません: $dll"
    }
}
if (-not (Test-Path (Join-Path $deployShidareBookDir "shidare_book.db"))) {
    Stop-WithError "Shidare の定跡が配布物にありません。"
}
if (-not (Test-Path (Join-Path $deployShidareEvalDir "shidare.nnue"))) {
    Stop-WithError "Shidare の評価関数が配布物にありません。"
}
$deployedTsumeCount = @(Get-ChildItem -Path $deployTsumeDir -Filter "tsume_*ply_*.txt" -File).Count
if ($deployedTsumeCount -ne $TSUME_PLIES.Count) {
    Stop-WithError "問題集の数が $($TSUME_PLIES.Count) ではありません: $deployedTsumeCount"
}
Write-Info "Shidare・定跡・評価関数・問題集: OK（問題集 $deployedTsumeCount ファイル）"

# platforms プラグインの確認
if (-not (Test-Path (Join-Path $DEPLOY_DIR "platforms"))) {
    Write-Warn "platforms プラグインディレクトリが見つかりません。"
} else {
    Write-Info "platforms プラグイン: OK"
}

# ──────────────────────────────────────────────
# Step 10: ZIP 作成
# ──────────────────────────────────────────────

if ($SkipZip) {
    Write-Info "ZIP 作成をスキップしました。"
    Write-Info "出力: $DEPLOY_DIR"
    exit 0
}

Write-Info "ZIP を作成中..."

if (Test-Path $ZIP_NAME) {
    Write-Info "既存の ${ZIP_NAME} を削除中..."
    Remove-Item -Force $ZIP_NAME
}

Compress-Archive -Path "$DEPLOY_DIR\*" -DestinationPath $ZIP_NAME

if (-not (Test-Path $ZIP_NAME)) {
    Stop-WithError "ZIP ファイルの作成に失敗しました。"
}

$zipSize = (Get-Item $ZIP_NAME).Length / 1MB
Write-Info ("ZIP ファイルサイズ: {0:N1} MB" -f $zipSize)

# ──────────────────────────────────────────────
# 完了
# ──────────────────────────────────────────────

Write-Info "ビルド完了!"
Write-Info "デプロイ先:   $DEPLOY_DIR"
Write-Info "ZIP ファイル: $ZIP_NAME"
