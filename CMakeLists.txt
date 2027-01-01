cmake_minimum_required(VERSION 3.16...3.28)

# アプリケーションバージョン (CalVer: YYYY.MM.DD)
# CMake の project VERSION / バンドル埋め込み / APP_VERSION マクロで共通利用する。
# リリースする日にだけ、その日の日付に上げる（docs/dev/versioning.md）。
set(APP_VERSION "2027.01.01.1")

project(ShogiBoardQ VERSION ${APP_VERSION} LANGUAGES CXX)

# 単一構成ジェネレータで CMAKE_BUILD_TYPE 未指定のときは RelWithDebInfo を既定にし、
# 無最適化ビルド（-O0）による極端な性能低下を防ぐ
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING
        "Build type (Debug, Release, RelWithDebInfo, MinSizeRel)" FORCE)
endif()

# ==== LTO（Link-Time Optimization / IPO）設定 ====
option(ENABLE_LTO "Enable Link-Time Optimization (IPO/LTO) for Release/RelWithDebInfo builds" OFF)
if(ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT _sbq_ipo_supported OUTPUT _sbq_ipo_error)
    if(_sbq_ipo_supported)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
    else()
        message(WARNING "ENABLE_LTO requested, but IPO/LTO is not supported: ${_sbq_ipo_error}")
    endif()
endif()

# ==== Sanitizer 設定 ====
# ENABLE_HARDENING（_FORTIFY_SOURCE の抑止）および Shidare サブモジュールにも反映させるため先に評価する
option(ENABLE_SANITIZERS "Enable AddressSanitizer and UBSan" OFF)

if(ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize=vptr -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined -fno-sanitize=vptr)
endif()

# ==== 実行ファイルの堅牢化 ====
# スタックの保護・FORTIFY・制御フローの保護・PIE・RELRO（セキュリティ監査 S16 / M22）。
# 配布する実行ファイル（同梱の Shidare も）に付けるので、Shidare を組み込む前に設定する。
# ディストリビューションが同じフラグを足しても同じ値になる
option(ENABLE_HARDENING "Build with stack protector, FORTIFY_SOURCE, CET, PIE and full RELRO" ON)

if(ENABLE_HARDENING)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    include(CheckPIESupported)
    check_pie_supported()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-fstack-protector-strong)
        # FORTIFY は最適化される構成（Release / RelWithDebInfo / MinSizeRel）でのみ有効化する
        # （未最適化や空の CMAKE_BUILD_TYPE で付けると警告・誤検知になる。サニタイザーとは併用しない）
        if(NOT ENABLE_SANITIZERS)
            add_compile_options(
                $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-U_FORTIFY_SOURCE>
                $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-D_FORTIFY_SOURCE=3>
            )
        endif()
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i.86)$"
                AND NOT (APPLE AND CMAKE_OSX_ARCHITECTURES MATCHES "arm64"))
            add_compile_options(-fcf-protection=full)
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|ARM64|arm64)$")
            add_compile_options(-mbranch-protection=standard)
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_compile_options(-fstack-clash-protection)
            add_link_options(-Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)
        endif()
    elseif(MSVC)
        add_compile_options(/guard:cf)
        add_link_options(/guard:cf)
        if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64|arm64)$")
            add_link_options(/CETCOMPAT)
        endif()
    endif()
endif()

# Shidare is built both as a USI engine and as the embedded tsume solver.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Shidare/CMakeLists.txt")
    message(FATAL_ERROR
        "Shidare submodule is missing. Run from the repository root: "
        "git submodule update --init --recursive")
endif()
# ShogiBoardQ 側で _FORTIFY_SOURCE（=3 またはサニタイザー時の抑止）を一元管理している場合は、
# Shidare 側の -D_FORTIFY_SOURCE=2 重複追加を抑止して再定義警告・レベル低下・サニタイザー競合を防ぐ。
if(ENABLE_HARDENING OR ENABLE_SANITIZERS)
    set(SHIDARE_COMPILER_PREDEFINES_FORTIFY TRUE CACHE INTERNAL
        "Managed by ShogiBoardQ hardening/sanitizer configuration" FORCE)
endif()
include(cmake/ShidareNnue.cmake)
add_subdirectory(Shidare)
# Shidare の版（画面に出す内蔵エンジンの版）は構成のときに version.h から読む。サブモジュールを更新したら
# 構成からやり直さないと、差分ビルドのアプリに前の版が残る
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Shidare/src/version.h")

# 詰み探索は Debug でも最適化する。最適化しないと数十倍遅く、判定時間を決めた探索（詰将棋の応手の判定・逆算生成）が
# 時間内に終わらない。アプリ本体の側は最適化せずにデバッグできる
if(NOT MSVC)
    foreach(shidare_target IN ITEMS shidare_core shidare_tsume)
        target_compile_options(${shidare_target} PRIVATE $<$<CONFIG:Debug>:-O2>)
    endforeach()
endif()

# ==== Qt auto features ====
set(CMAKE_AUTOUIC ON)
# .ui ファイルはソースと同じディレクトリに配置
# 他のディレクトリから ui_*.h をインクルードする場合のための検索パス
set(CMAKE_AUTOUIC_SEARCH_PATHS
    src/app
    src/dialogs
    src/dialogs/engine
    src/dialogs/kifu
    src/dialogs/match
    src/dialogs/tsume
)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ==== compile_commands.json 生成 (clang-tidy, cppcheck 用) ====
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ==== clang-tidy 設定 ====
option(ENABLE_CLANG_TIDY "Enable clang-tidy static analysis" OFF)

if(ENABLE_CLANG_TIDY)
    find_program(CLANG_TIDY_EXE NAMES "clang-tidy")
    if(CLANG_TIDY_EXE)
        message(STATUS "clang-tidy found: ${CLANG_TIDY_EXE}")
        # チェック内容は .clang-tidy ファイルで管理。
        # 一部環境で GCC 由来の -mno-direct-extern-access が clang-tidy 実行時に
        # 未対応フラグとして失敗するため、ラッパー経由で除去する。
        set(CLANG_TIDY_WRAPPER "${CMAKE_SOURCE_DIR}/scripts/clang_tidy_wrapper.sh")
        if(EXISTS "${CLANG_TIDY_WRAPPER}")
            set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_WRAPPER};${CLANG_TIDY_EXE}")
        else()
            set(CMAKE_CXX_CLANG_TIDY ${CLANG_TIDY_EXE})
        endif()
    else()
        message(WARNING "clang-tidy not found, static analysis disabled")
    endif()
endif()

# ==== cppcheck 設定 ====
option(ENABLE_CPPCHECK "Enable cppcheck static analysis" OFF)
option(ENABLE_CPPCHECK_UNUSED_FUNCTION "Enable noisy cppcheck unusedFunction checks" OFF)

if(ENABLE_CPPCHECK)
    find_program(CPPCHECK_EXE NAMES "cppcheck")
    if(CPPCHECK_EXE)
        message(STATUS "cppcheck found: ${CPPCHECK_EXE}")
        set(_cppcheck_enable "warning,style,performance,portability")
        if(ENABLE_CPPCHECK_UNUSED_FUNCTION)
            set(_cppcheck_enable "${_cppcheck_enable},unusedFunction")
        endif()
        set(CMAKE_CXX_CPPCHECK
            ${CPPCHECK_EXE};
            --enable=${_cppcheck_enable};
            --inconclusive;
            --inline-suppr;
            --suppress=missingIncludeSystem;
            --suppress=unmatchedSuppression;
            --suppress=unknownMacro;
            --suppress=syntaxError:*elidelabel.h;
            --suppress=syntaxError:*_autogen/*;
            --quiet
        )
        unset(_cppcheck_enable)
    else()
        message(WARNING "cppcheck not found, static analysis disabled")
    endif()
endif()

# ==== -Werror 設定 ====
option(ENABLE_WERROR "Treat compiler warnings as errors" OFF)

# ==== コンパイラ警告オプション ====
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wsign-conversion
        -Wnon-virtual-dtor
        -Woverloaded-virtual
        -Wformat=2
        -Wimplicit-fallthrough
        # 未使用系
        -Wunused
        -Wunused-function
        -Wunused-variable
        -Wunused-parameter
    )
    # Qt6のqCDebug/qCInfo/qCWarningマクロはstream構文（<< "..."）で
    # variadic引数が空になるため、C++17では警告が出る。Qt側のマクロ設計の問題。
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_compile_options(-Wno-gnu-zero-variadic-macro-arguments)
    endif()
    # GCC 固有の追加警告
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        add_compile_options(
            -Wduplicated-cond
            -Wduplicated-branches
            -Wlogical-op
            -Wuseless-cast
            -Wold-style-cast
        )
    endif()
    # -Wnull-dereference は GCC の最適化（特にインライン展開）により
    # Qt ヘッダやメンバ変数アクセスで誤検知が多発するため無効化
    if(ENABLE_WERROR)
        add_compile_options(-Werror)
    endif()
endif()

# ==== Qt6 自動検出 ====
# CMAKE_PREFIX_PATH が未設定の場合、一般的なインストールパスから Qt6 を探す
if(NOT CMAKE_PREFIX_PATH AND NOT Qt6_DIR AND NOT DEFINED ENV{QTDIR})
    # 探索候補のベースディレクトリ
    if(APPLE)
        set(_qt_platform_suffix "macos")
    elseif(WIN32)
        set(_qt_platform_suffix "msvc*")
    else()
        set(_qt_platform_suffix "gcc_64")
    endif()

    # Qt インストーラの標準パス
    set(_qt_search_roots
        "$ENV{HOME}/Qt"        # macOS / Linux
        "C:/Qt"                # Windows
        "D:/Qt"                # Windows (別ドライブ)
    )

    foreach(_root ${_qt_search_roots})
        file(GLOB _qt_versions "${_root}/6.*")
        if(_qt_versions)
            # バージョン番号でソートして最新を選択
            list(SORT _qt_versions COMPARE NATURAL ORDER DESCENDING)
            foreach(_ver_dir ${_qt_versions})
                file(GLOB _qt_platform_dirs "${_ver_dir}/${_qt_platform_suffix}")
                if(_qt_platform_dirs)
                    list(GET _qt_platform_dirs 0 _qt_dir)
                    set(CMAKE_PREFIX_PATH "${_qt_dir}")
                    message(STATUS "Auto-detected Qt6: ${_qt_dir}")
                    break()
                endif()
            endforeach()
            if(CMAKE_PREFIX_PATH)
                break()
            endif()
        endif()
    endforeach()

    unset(_qt_platform_suffix)
    unset(_qt_search_roots)
    unset(_qt_versions)
    unset(_qt_platform_dirs)
    unset(_qt_dir)
endif()

# ==== Qt6 packages ====
find_package(Qt6 6.7 REQUIRED COMPONENTS Widgets LinguistTools Network Concurrent Multimedia Sql)

# ==== Translations (.ts) ====
set(TS_FILES
    resources/translations/ShogiBoardQ_ja_JP.ts
    resources/translations/ShogiBoardQ_en.ts
    resources/translations/ShogiBoardQ_zh_CN.ts
    resources/translations/ShogiBoardQ_zh_TW.ts
)

# ==== UI (.ui) ====
set(UI_FILES
    src/app/mainwindow.ui
    src/dialogs/engine/changeenginesettingsdialog.ui
    src/dialogs/engine/engineregistrationdialog.ui
    src/dialogs/kifu/kifuanalysisdialog.ui
    src/dialogs/match/csagamedialog.ui
    src/dialogs/match/startgamedialog.ui
    src/dialogs/promotedialog.ui
    src/dialogs/tsume/tsumeshogisearchdialog.ui
    src/dialogs/versiondialog.ui
)

# ==== Sources (機能別ディレクトリ構造) ====
# ソースファイル一覧の更新: ./scripts/update-sources.sh

set(SRC_COMMON
    src/common/appactivitystate.cpp
    src/common/appactivitystate.h
    src/common/asynctaskrunner.h
    src/common/automationmeta.h
    src/common/boundedcache.h
    src/common/boundedfile.h
    src/common/branchtreeitemroles.h
    src/common/errorbus.cpp
    src/common/errorbus.h
    src/common/executabledirectory.cpp
    src/common/executabledirectory.h
    src/common/logcategories.cpp
    src/common/logcategories.h
    src/common/packpathguard.cpp
    src/common/packpathguard.h
    src/common/privatefileio.cpp
    src/common/privatefileio_atomic.cpp
    src/common/privatefileio.h
    src/common/recentfilelist.h
    src/common/securememory.cpp
    src/common/securememory.h
    src/common/systemspec.cpp
    src/common/systemspec.h
    src/common/texttruncate.h
    src/common/threadtypes.h
)

set(SRC_CORE
    src/core/boardconstants.h
    src/core/boardcoordinates.h
    src/core/boardlocation.h
    src/core/enginemovevalidator.cpp
    src/core/enginemovevalidator.h
    src/core/fmvattacks.cpp
    src/core/fmvattacks.h
    src/core/moveeffects.cpp
    src/core/moveeffects.h
    src/core/fmvbitboard81.h
    src/core/fmvconverter.cpp
    src/core/fmvconverter.h
    src/core/fmvlegalcore.cpp
    src/core/fmvlegalcore.h
    src/core/fmvlegalcore_internal.h
    src/core/fmvmovegeneration.cpp
    src/core/fmvposition.cpp
    src/core/fmvposition.h
    src/core/fmvtypes.h
    src/core/handicaps.h
    src/core/jishogicalculator.cpp
    src/core/jishogicalculator.h
    src/core/legalmovestatus.h
    src/core/matchplayers.h
    src/core/piecerules.h
    src/core/positionvalidator.cpp
    src/core/positionvalidator.h
    src/core/pvtext.cpp
    src/core/pvtext.h
    src/core/recordtime.h
    src/core/sfenutils.h
    src/core/sfenvalidator.cpp
    src/core/sfenvalidator.h
    src/core/shogiboard.cpp
    src/core/shogiboard.h
    src/core/shogiclock.cpp
    src/core/shogiclock.h
    src/core/shogimove.h
    src/core/shoginotation.h
    src/core/shogiposition.cpp
    src/core/shogiposition.h
    src/core/shogitypes.h
    src/core/terminaltype.cpp
    src/core/terminaltype.h
    src/core/timecontrol.h
    src/core/usimove.h
    src/core/usiposition.cpp
    src/core/usiposition.h
    src/core/usiscore.cpp
    src/core/usiscore.h
)

set(SRC_SERVICES
    src/services/analysissettings.cpp
    src/services/analysissettings.h
    src/services/appidentity.h
    src/services/applicationtranslations.cpp
    src/services/applicationtranslations.h
    src/services/apppaths.h
    src/services/appsettings.h
    src/services/boardsquaresize.h
    src/services/builtinengines.cpp
    src/services/builtinengines.h
    src/services/engineentry.h
    src/services/engineoption.h
    src/services/engineprofilestore.cpp
    src/services/logsettings.h
    src/services/engineprofilestore.h
    src/services/engineselectionsettings.cpp
    src/services/engineselectionsettings.h
    src/services/enginestrengthpreset.cpp
    src/services/strengthadvisor.cpp
    src/services/strengthadvisor.h
    src/services/enginestrengthpreset.h
    src/services/gamesettings.cpp
    src/services/gamesettings.h
    src/services/notationstyle.cpp
    src/services/notationstyle.h
    src/services/ownplayernames.cpp
    src/services/ownplayernames.h
    src/services/registeredengines.cpp
    src/services/registeredengines.h
    src/services/setting.h
    src/services/settingkey.h
    src/services/settingscommon.cpp
    src/services/settingscommon.h
    src/services/settingsmigrator.cpp
    src/services/settingsmigrator.h
    src/services/settingsnotifier.cpp
    src/services/settingsnotifier.h
    src/services/settingsstore.cpp
    src/services/settingsstore.h
)

set(SRC_SERVICES_SQL
    src/services/sql/privatesqlitedb.cpp
    src/services/sql/privatesqlitedb.h
)

set(SRC_JOSEKI_STUDY
    src/kifu/joseki/study/josekibookstudysource.cpp
    src/kifu/joseki/study/josekibookstudysource.h
    src/kifu/joseki/study/josekicoursecatalog.cpp
    src/kifu/joseki/study/josekicoursecatalog.h
    src/kifu/joseki/study/josekicourselibrary.cpp
    src/kifu/joseki/study/josekicourselibrary.h
    src/kifu/joseki/study/josekicoursepackstorage.cpp
    src/kifu/joseki/study/josekicoursepackstorage.h
    src/kifu/joseki/study/josekicourseparser.cpp
    src/kifu/joseki/study/josekicourseparser.h
    src/kifu/joseki/study/josekicoursetext.cpp
    src/kifu/joseki/study/josekicoursetext.h
    src/kifu/joseki/study/josekicoursetypes.h
    src/kifu/joseki/study/josekiopeningdetector.cpp
    src/kifu/joseki/study/josekiopeningdetector.h
    src/kifu/joseki/study/josekirefutationreplay.cpp
    src/kifu/joseki/study/josekirefutationreplay.h
    src/kifu/joseki/study/josekireview.cpp
    src/kifu/joseki/study/josekireview.h
    src/kifu/joseki/study/josekistudyprogressrepository.cpp
    src/kifu/joseki/study/josekistudyprogressrepository.h
    src/kifu/joseki/study/josekidrillrun.cpp
    src/kifu/joseki/study/josekidrillrun.h
    src/kifu/joseki/study/josekiguidedline.cpp
    src/kifu/joseki/study/josekiguidedline.h
    src/kifu/joseki/study/josekistudysession.cpp
    src/kifu/joseki/study/josekistudysession.h
    src/kifu/joseki/study/josekistudysource.h
)

set(SRC_KIFU_LIBRARY
    src/kifu/library/kifulibraryfolders.cpp
    src/kifu/library/kifulibraryfolders.h
    src/kifu/library/kifulibraryrepository.cpp
    src/kifu/library/kifulibraryrepository.h
    src/kifu/library/kifulibraryscanner.cpp
    src/kifu/library/kifulibraryscanner.h
    src/kifu/library/kifulibrarysession.cpp
    src/kifu/library/kifulibrarysession.h
    src/kifu/library/kifulibrarytypes.h
    src/kifu/review/mistakedeck.cpp
    src/kifu/review/mistakedeck.h
    src/kifu/review/mistakequestion.h
)

set(SRC_KIFU
    src/kifu/formats/bodcodec.cpp
    src/kifu/formats/bodcodec.h
    src/kifu/formats/bodtextgenerator.cpp
    src/kifu/formats/bodtextgenerator.h
    src/kifu/formats/csaexporter.cpp
    src/kifu/formats/csaexporter.h
    src/kifu/formats/csaformatter.cpp
    src/kifu/formats/csaformatter.h
    src/kifu/formats/csalexer.cpp
    src/kifu/formats/csalexer.h
    src/kifu/formats/csatosfenconverter.cpp
    src/kifu/formats/csatosfenconverter.h
    src/kifu/formats/jkfcodec.cpp
    src/kifu/formats/jkfcodec.h
    src/kifu/formats/jkfexporter.cpp
    src/kifu/formats/jkfexporter.h
    src/kifu/formats/jkfformatter.cpp
    src/kifu/formats/jkfformatter.h
    src/kifu/formats/jkftosfenconverter.cpp
    src/kifu/formats/jkftosfenconverter.h
    src/kifu/formats/ki2exporter.cpp
    src/kifu/formats/ki2exporter.h
    src/kifu/formats/ki2lexer.cpp
    src/kifu/formats/ki2lexer.h
    src/kifu/formats/ki2movenotation.cpp
    src/kifu/formats/ki2movenotation.h
    src/kifu/formats/kifexporter.cpp
    src/kifu/formats/kifexporter.h
    src/kifu/formats/kiflexer.cpp
    src/kifu/formats/kiflexer.h
    src/kifu/formats/kiflinebuilder.cpp
    src/kifu/formats/kiflinebuilder.h
    src/kifu/formats/kifmovegrammar.cpp
    src/kifu/formats/kifmovegrammar.h
    src/kifu/formats/kiftextparser.cpp
    src/kifu/formats/kiftextparser.h
    src/kifu/formats/kifuexportcommon.cpp
    src/kifu/formats/kifuexportcommon.h
    src/kifu/formats/kifunodereplay.cpp
    src/kifu/formats/kifunodereplay.h
    src/kifu/formats/parsecommon.cpp
    src/kifu/formats/parsecommon.h
    src/kifu/formats/sfencsapositionconverter.cpp
    src/kifu/formats/sfencsapositionconverter.h
    src/kifu/formats/terminalcodes.cpp
    src/kifu/formats/terminalcodes.h
    src/kifu/formats/usencodec.cpp
    src/kifu/formats/usencodec.h
    src/kifu/formats/usenexporter.cpp
    src/kifu/formats/usenexporter.h
    src/kifu/formats/usentosfenconverter.cpp
    src/kifu/formats/usentosfenconverter.h
    src/kifu/formats/usiexporter.cpp
    src/kifu/formats/usiexporter.h
    src/kifu/formats/usitosfenconverter.cpp
    src/kifu/formats/usitosfenconverter.h
    src/kifu/joseki/aperybookcodec.cpp
    src/kifu/joseki/aperybookcodec.h
    src/kifu/joseki/cachedontheflybooksource.h
    src/kifu/joseki/enginebookencoding.h
    src/kifu/joseki/josekibook.cpp
    src/kifu/joseki/josekibook.h
    src/kifu/joseki/josekibookfile.cpp
    src/kifu/joseki/josekibookfile.h
    src/kifu/joseki/josekibookresults.h
    src/kifu/joseki/josekibookio.cpp
    src/kifu/joseki/josekibookio.h
    src/kifu/joseki/josekibookregistry.cpp
    src/kifu/joseki/josekibookregistry.h
    src/kifu/joseki/josekibooksession.cpp
    src/kifu/joseki/josekibooksession.h
    src/kifu/joseki/josekibooksource.cpp
    src/kifu/joseki/josekibooksource.h
    src/kifu/joseki/josekibookundohistory.cpp
    src/kifu/joseki/josekibookundohistory.h
    src/kifu/joseki/josekibookview.cpp
    src/kifu/joseki/josekibookview.h
    src/kifu/joseki/josekiimport.cpp
    src/kifu/joseki/josekiimport.h
    src/kifu/joseki/josekilines.cpp
    src/kifu/joseki/josekilines.h
    src/kifu/joseki/josekimovepicker.cpp
    src/kifu/joseki/josekimovepicker.h
    src/kifu/joseki/josekiplayoptions.h
    src/kifu/joseki/josekisettings.cpp
    src/kifu/joseki/josekisettings.h
    src/kifu/joseki/josekitree.cpp
    src/kifu/joseki/josekitree.h
    src/kifu/joseki/josekitypes.h
    src/kifu/joseki/packedsfen.cpp
    src/kifu/joseki/packedsfen.h
    src/kifu/joseki/sbkmove.cpp
    src/kifu/joseki/sbkmove.h
    src/kifu/joseki/shogiguibookcodec.cpp
    src/kifu/joseki/shogiguibookcodec.h
    src/kifu/joseki/yaneuraoubinbookcodec.cpp
    src/kifu/joseki/yaneuraoubinbookcodec.h
    src/kifu/joseki/yaneuraoubinbookformat.cpp
    src/kifu/joseki/yaneuraoubinbookformat.h
    src/kifu/joseki/yaneuraoubinbookonthefly.cpp
    src/kifu/joseki/yaneuraoubinbookonthefly.h
    src/kifu/joseki/yaneuraoubookcodec.cpp
    src/kifu/joseki/yaneuraoubookcodec.h
    src/kifu/joseki/yaneuraoubookonthefly.cpp
    src/kifu/joseki/yaneuraoubookonthefly.h
    src/kifu/joseki/yaneuraoubookparser.cpp
    src/kifu/joseki/yaneuraoubookparser.h
    src/kifu/model/gameinfo.cpp
    src/kifu/model/gameinfo.h
    src/kifu/model/gameinfokeys.h
    src/kifu/model/kifmovetext.h
    src/kifu/model/kifparsetypes.h
    src/kifu/model/kifubranchnode.cpp
    src/kifu/model/kifubranchnode.h
    src/kifu/model/kifubranchtree.cpp
    src/kifu/model/kifubranchtree.h
    src/kifu/model/kifuencoding.h
    src/kifu/model/kifuexportmetadata.h
    src/kifu/model/movejudgement.cpp
    src/kifu/model/movejudgement.h
    src/kifu/model/moverecord.h
    src/kifu/model/recordentry.h
    src/kifu/model/recordline.h
    src/kifu/text/gamedatetext.cpp
    src/kifu/text/gamedatetext.h
    src/kifu/text/kifutextdecoder.cpp
    src/kifu/text/kifutextdecoder.h
    src/kifu/text/shiftjiscodec.cpp
    src/kifu/text/shiftjiscodec.h
    src/kifu/text/timecontroltext.cpp
    src/kifu/text/timecontroltext.h
    src/kifu/analysiscomment.cpp
    src/kifu/analysiscomment.h
    src/kifu/kifubranchtreebuilder.cpp
    src/kifu/kifubranchtreebuilder.h
    src/kifu/kifudocument.cpp
    src/kifu/kifudocument.h
    src/kifu/kifuexport.cpp
    src/kifu/kifuexport.h
    src/kifu/kifurecordsnapshot.cpp
    src/kifu/kifurecordsnapshot.h
    src/kifu/kifufilefilter.cpp
    src/kifu/kifufilefilter.h
    src/kifu/kifuformat.cpp
    src/kifu/kifuformat.h
    src/kifu/kifuformatregistry.cpp
    src/kifu/kifuformatregistry.h
    src/kifu/kifuloader.cpp
    src/kifu/kifuloader.h
    src/kifu/kifuloadparser.cpp
    src/kifu/kifuloadparser.h
    src/kifu/kifunavigationstate.cpp
    src/kifu/kifunavigationstate.h
    src/kifu/kifupresentation.cpp
    src/kifu/kifupresentation.h
    src/kifu/coachsnapshot.h
    src/kifu/movelesson.cpp
    src/kifu/movelesson.h
    src/kifu/kifusavefile.cpp
    src/kifu/kifusavefile.h
    src/kifu/livegamesession.cpp
    src/kifu/livegamesession.h
    src/kifu/positioncollectionfile.cpp
    src/kifu/positioncollectionfile.h
)

set(SRC_ENGINE
    src/engine/enginemovedelay.h
    src/engine/engineprocessmanager.cpp
    src/engine/engineprocessmanager.h
    src/engine/builtinenginedefaults.cpp
    src/engine/builtinenginedefaults.h
    src/engine/engineregistrationhandler.cpp
    src/engine/engineregistrationhandler.h
    src/engine/engineresourceadvisor.cpp
    src/engine/engineresourceadvisor.h
    src/engine/engineresourcepolicy.cpp
    src/engine/engineresourcepolicy.h
    src/engine/engineresourcetext.cpp
    src/engine/engineresourcetext.h
    src/engine/enginesearchstatus.h
    src/engine/engineslots.cpp
    src/engine/engineslots.h
    src/engine/matchtimesource.cpp
    src/engine/matchtimesource.h
    src/engine/mateoracle.cpp
    src/engine/mateoracle.h
    src/engine/thinkinginfoformatter.cpp
    src/engine/thinkinginfoformatter.h
    src/engine/thinkinginforow.h
    src/engine/usi.cpp
    src/engine/usi.h
    src/engine/usienginesession.cpp
    src/engine/usienginesession.h
    src/engine/usigotime.cpp
    src/engine/usigotime.h
    src/engine/usiinfo.h
    src/engine/usilineparser.cpp
    src/engine/usilineparser.h
    src/engine/usimatchhandler.cpp
    src/engine/usimatchhandler.h
    src/engine/usimessages.h
    src/engine/usiprotocolmachine.cpp
    src/engine/usiprotocolmachine.h
)

set(SRC_GAME
    src/game/consecutivegameseries.cpp
    src/game/consecutivegameseries.h
    src/game/enginevsenginestrategy.cpp
    src/game/enginevsenginestrategy.h
    src/game/gameboard.cpp
    src/game/gameboard.h
    src/game/gamechannel.cpp
    src/game/gamechannel.h
    src/game/gamechannels.cpp
    src/game/gamechannels.h
    src/game/gamemodestrategy.h
    src/game/gamestartoptionsbuilder.cpp
    src/game/gamestartoptionsbuilder.h
    src/game/humanvsenginestrategy.cpp
    src/game/humanvsenginestrategy.h
    src/game/humanvshumanstrategy.cpp
    src/game/humanvshumanstrategy.h
    src/game/livematchdriver.cpp
    src/game/livematchdriver.h
    src/game/matchautosave.h
    src/game/matchcoordinator.cpp
    src/game/matchcoordinator.h
    src/game/matchending.cpp
    src/game/matchending.h
    src/game/matchengineseat.cpp
    src/game/matchengineseat.h
    src/game/matchrecordsink.h
    src/game/nyugyokujudgement.cpp
    src/game/nyugyokujudgement.h
    src/game/sennichitedetector.cpp
    src/game/sennichitedetector.h
    src/game/startgamedialogdata.h
    src/game/startoptions.h
    src/game/timecontrolvalidator.cpp
    src/game/timecontrolvalidator.h
)

set(SRC_ANALYSIS
    src/analysis/analysisoptions.h
    src/analysis/analysissession.cpp
    src/analysis/analysissession.h
    src/analysis/coachsession.cpp
    src/analysis/coachsession.h
    src/analysis/engineanalysisrunner.cpp
    src/analysis/engineanalysisrunner.h
    src/analysis/josekideviationanalyzer.cpp
    src/analysis/josekideviationanalyzer.h
    src/analysis/josekistudycoordinator.cpp
    src/analysis/josekistudycoordinator.h
    src/analysis/kifuanalysissession.cpp
    src/analysis/kifuanalysissession.h
    src/analysis/matesearchposition.h
)

set(SRC_TSUME_SOLVER
    src/tsume/common/tsumegeneratorlimits.h
    src/tsume/common/tsumeshogisettings.cpp
    src/tsume/common/tsumeshogisettings.h
    src/tsume/solver/asyncmatebackend.cpp
    src/tsume/solver/asyncmatebackend.h
    src/tsume/solver/matebackend.h
    src/tsume/solver/matequeryloop.h
    src/tsume/solver/tsumecertificationpipeline.cpp
    src/tsume/solver/tsumecertificationpipeline.h
    src/tsume/solver/tsumecertificationserializer.cpp
    src/tsume/solver/tsumecertificationserializer.h
    src/tsume/solver/tsumecomputescheduler.cpp
    src/tsume/solver/tsumecomputescheduler.h
    src/tsume/solver/tsumedefensesearch.cpp
    src/tsume/solver/tsumedefensesearch.h
    src/tsume/solver/tsumeevaluation.h
    src/tsume/solver/tsumeimmunefilter.cpp
    src/tsume/solver/tsumeimmunefilter.h
    src/tsume/solver/tsumelocalsolver.cpp
    src/tsume/solver/tsumelocalsolver.h
    src/tsume/solver/tsumematecache.cpp
    src/tsume/solver/tsumematecache.h
    src/tsume/solver/tsumemateengineclient.cpp
    src/tsume/solver/tsumemateengineclient.h
    src/tsume/solver/tsumemateoutcome.h
    src/tsume/solver/tsumepositionops.cpp
    src/tsume/solver/tsumepositionops.h
    src/tsume/solver/tsumeshogiverifier.cpp
    src/tsume/solver/tsumeshogiverifier.h
    src/tsume/solver/tsumesolutionsearch.cpp
    src/tsume/solver/tsumesolutionsearch.h
    src/tsume/solver/tsumethreadbudget.h
    src/tsume/solver/tsumeverificationjob.cpp
    src/tsume/solver/tsumeverificationjob.h
)

set(SRC_TSUME_PLAY
    src/tsume/play/tsumeanalysisservice.cpp
    src/tsume/play/tsumeanalysisservice.h
    src/tsume/play/tsumebundledcollections.cpp
    src/tsume/play/tsumebundledcollections.h
    src/tsume/play/tsumecollection.cpp
    src/tsume/play/tsumecollection.h
    src/tsume/play/tsumecollectionsession.cpp
    src/tsume/play/tsumecollectionsession.h
    src/tsume/play/tsumeevaluationcache.cpp
    src/tsume/play/tsumeevaluationcache.h
    src/tsume/play/tsumegamesession.cpp
    src/tsume/play/tsumegamesession.h
    src/tsume/play/tsumehint.cpp
    src/tsume/play/tsumehint.h
    src/tsume/play/tsumekifuexport.cpp
    src/tsume/play/tsumekifuexport.h
    src/tsume/play/tsumelinereplay.cpp
    src/tsume/play/tsumelinereplay.h
    src/tsume/play/tsumepiecerole.cpp
    src/tsume/play/tsumepiecerole.h
    src/tsume/play/tsumeplaycoordinator.cpp
    src/tsume/play/tsumeplaycoordinator.h
    src/tsume/play/tsumeprogressrepository.cpp
    src/tsume/play/tsumeprogressrepository.h
    src/tsume/play/tsumereplybatchevaluator.cpp
    src/tsume/play/tsumereplybatchevaluator.h
    src/tsume/play/tsumereplysurvey.cpp
    src/tsume/play/tsumereplysurvey.h
    src/tsume/play/tsumesqlitedb.cpp
    src/tsume/play/tsumesqlitedb.h
    resources/tsumeshogi.qrc
)

set(SRC_TSUME_GEN
    src/tsume/gen/tsumecollectionwriter.cpp
    src/tsume/gen/tsumecollectionwriter.h
    src/tsume/gen/retrogradefrontier.cpp
    src/tsume/gen/retrogradefrontier.h
    src/tsume/gen/retrogradevisitedset.h
    src/tsume/gen/tsumediversityregistry.cpp
    src/tsume/gen/tsumediversityregistry.h
    src/tsume/gen/tsumeeditboard.cpp
    src/tsume/gen/tsumeeditboard.h
    src/tsume/gen/tsumeeditrandom.h
    src/tsume/gen/tsumeedittypes.h
    src/tsume/gen/tsumeexonops.cpp
    src/tsume/gen/tsumeexonops.h
    src/tsume/gen/tsumeexonsplicer.cpp
    src/tsume/gen/tsumeexonsplicer.h
    src/tsume/gen/tsumefirstmovecheck.cpp
    src/tsume/gen/tsumefirstmovecheck.h
    src/tsume/gen/tsumegenerationrequest.h
    src/tsume/gen/tsumegenerationinput.cpp
    src/tsume/gen/tsumegenerationinput.h
    src/tsume/gen/tsumegeneratorrunner.cpp
    src/tsume/gen/tsumegeneratorrunner.h
    src/tsume/gen/tsumelineio.cpp
    src/tsume/gen/tsumelineio.h
    src/tsume/gen/tsumelinemetrics.cpp
    src/tsume/gen/tsumelinemetrics.h
    src/tsume/gen/tsumemutationpatterns.cpp
    src/tsume/gen/tsumemutationpatterns.h
    src/tsume/gen/tsumepositionedits.cpp
    src/tsume/gen/tsumepositionedits.h
    src/tsume/gen/tsumeproblemline.cpp
    src/tsume/gen/tsumeproblemline.h
    src/tsume/gen/tsumeretrogradebeam.cpp
    src/tsume/gen/tsumeretrogradebeam.h
    src/tsume/gen/tsumeretrogradebeamserializer.cpp
    src/tsume/gen/tsumeretrogradebeamserializer.h
    src/tsume/gen/tsumeretrogradecheckpoint.cpp
    src/tsume/gen/tsumeretrogradecheckpoint.h
    src/tsume/gen/tsumeretrogradecheckpointmanager.cpp
    src/tsume/gen/tsumeretrogradecheckpointmanager.h
    src/tsume/gen/tsumeretrogradegenerator.cpp
    src/tsume/gen/tsumeretrogradegenerator.h
    src/tsume/gen/tsumeretrogradeops.cpp
    src/tsume/gen/tsumeretrogradeops.h
    src/tsume/gen/tsumeretrogradeportfolio.cpp
    src/tsume/gen/tsumeretrogradeportfolio.h
    src/tsume/gen/tsumeretrogradequerycache.cpp
    src/tsume/gen/tsumeretrogradequerycache.h
    src/tsume/gen/tsumeretrogradescreener.cpp
    src/tsume/gen/tsumeretrogradescreener.h
    src/tsume/gen/tsumeretrogradesettings.h
    src/tsume/gen/tsumeshogiexportheaderbuilder.cpp
    src/tsume/gen/tsumeshogiexportheaderbuilder.h
    src/tsume/gen/tsumeshogigenerator.cpp
    src/tsume/gen/tsumeshogigenerator.h
    src/tsume/gen/tsumeshogipositiongenerator.cpp
    src/tsume/gen/tsumeshogipositiongenerator.h
    src/tsume/gen/tsumesplicerunner.cpp
    src/tsume/gen/tsumesplicerunner.h
)

set(SRC_HEADLESS
    src/headless/automationendpoint.cpp
    src/headless/automationendpoint.h
    src/headless/automationmethodspecs.cpp
    src/headless/automationmethodspecs.h
    src/headless/coachingjson.cpp
    src/headless/coachingjson.h
    src/headless/errorkinds.cpp
    src/headless/errorkinds.h
    src/headless/fieldspec.h
    src/headless/inputpath.cpp
    src/headless/inputpath.h
    src/headless/kifuconversionservice.cpp
    src/headless/kifuconversionservice.h
    src/headless/outputpath.cpp
    src/headless/outputpath.h
    src/headless/paramspec.cpp
    src/headless/paramspec.h
    src/headless/pathpolicy.cpp
    src/headless/pathpolicy.h
    src/headless/recordjson.cpp
    src/headless/recordjson.h
)

set(SRC_NETWORK
    src/network/coachchat.cpp
    src/network/coachchat.h
    src/network/csa/csaclient.cpp
    src/network/csa/csaclient.h
    src/network/csa/csagamechannel.cpp
    src/network/csa/csagamechannel.h
    src/network/csa/csagamecoordinator.cpp
    src/network/csa/csagamecoordinator.h
    src/network/csa/csagameprogress.cpp
    src/network/csa/csagameprogress.h
    src/network/csa/csagameseries.cpp
    src/network/csa/csagameseries.h
    src/network/csa/csagamesummary.cpp
    src/network/csa/csagamesummary.h
    src/network/csa/csagamesummaryreader.cpp
    src/network/csa/csagamesummaryreader.h
    src/network/csa/csalogin.cpp
    src/network/csa/csalogin.h
    src/network/csa/csamoveconverter.cpp
    src/network/csa/csamoveconverter.h
    src/network/csa/csaprotocolsession.cpp
    src/network/csa/csaprotocolsession.h
    src/network/csa/csatypes.h
    src/network/csa/csaverdictwait.cpp
    src/network/csa/csaverdictwait.h
    src/network/csa/linesockettransport.cpp
    src/network/csa/linesockettransport.h
    src/network/networkengineplayer.cpp
    src/network/networkengineplayer.h
    src/network/networksettings.h
)

set(SRC_STYLE
    src/style/appearancesettings.cpp
    src/style/appearancesettings.h
    src/style/appearancestate.h
    src/style/applicationfonts.cpp
    src/style/applicationfonts.h
    src/style/applicationrendering.cpp
    src/style/applicationrendering.h
    src/style/applicationstyle.cpp
    src/style/applicationstyle.h
    src/style/apptheme.cpp
    src/style/apptheme.h
    src/style/boardappearance.cpp
    src/style/boardappearance.h
    src/style/boardappearancecatalog.cpp
    src/style/boardappearancecatalog.h
    src/style/boardcolorpresets.cpp
    src/style/boardcolorpresets.h
    src/style/boardcolors.h
    src/style/boardvisuals.h
    src/style/custompiecepack.cpp
    src/style/custompiecepack.h
    src/style/custompiecetemplate.cpp
    src/style/imagefilewriter.cpp
    src/style/imagefilewriter.h
    src/style/movefont.h
    src/style/piecebundledfont.cpp
    src/style/piecebundledfont.h
    src/style/piececatalogmeta.cpp
    src/style/piececatalogmeta.h
    src/style/piecefontresolver.cpp
    src/style/piecefontresolver.h
    src/style/piecegraingenerator.cpp
    src/style/piecegraingenerator.h
    src/style/pieceimageface.cpp
    src/style/pieceimageface.h
    src/style/pieceimageprovider.cpp
    src/style/pieceimageprovider.h
    src/style/pieceimagesource.cpp
    src/style/pieceimagesource.h
    src/style/piecelettering.cpp
    src/style/piecelettering.h
    src/style/piecepackrepository.cpp
    src/style/piecepackrepository.h
    src/style/piecesetgenerator.cpp
    src/style/piecesetgenerator.h
    src/style/piecesetrecipe.cpp
    src/style/piecesetrecipe.h
    src/style/piecestandardshape.cpp
    src/style/piecestandardshape.h
    src/style/piecestylecatalog.cpp
    src/style/piecestylecatalog.h
    src/style/piecesurfacepainter.cpp
    src/style/piecesurfacepainter.h
    src/style/piecesvgserializer.cpp
    src/style/piecesvgserializer.h
    src/style/plaintooltip.cpp
    src/style/plaintooltip.h
    src/style/safepackstorage.cpp
    src/style/safepackstorage.h
    src/style/safesvg.cpp
    src/style/safesvg.h
    src/style/tablestyles.h
    src/style/themecolors.cpp
    src/style/themecolors.h
    src/style/themeicons.cpp
    src/style/themeicons.h
)

set(SRC_MODELS
    src/models/enginestatusmodel.cpp
    src/models/enginestatusmodel.h
    src/models/evaluationseries.cpp
    src/models/evaluationseries.h
    src/models/gameinfoeditmodel.cpp
    src/models/gameinfoeditmodel.h
    src/models/josekitablemodel.cpp
    src/models/josekitablemodel.h
    src/models/kifuanalysisfilter.h
    src/models/kifuanalysisfilterproxymodel.cpp
    src/models/kifuanalysisfilterproxymodel.h
    src/models/kifuanalysislistmodel.cpp
    src/models/kifuanalysislistmodel.h
    src/models/kifuanalysisrow.h
    src/models/kifubranchlistmodel.cpp
    src/models/kifubranchlistmodel.h
    src/models/kifurecordlistmodel.cpp
    src/models/kifurecordlistmodel.h
    src/models/notationtextcache.h
    src/models/scoretext.cpp
    src/models/scoretext.h
    src/models/shogienginethinkingmodel.cpp
    src/models/shogienginethinkingmodel.h
    src/models/shogiinforecord.cpp
    src/models/shogiinforecord.h
    src/models/tsumegeneratorresultsmodel.cpp
    src/models/tsumegeneratorresultsmodel.h
    src/models/tsumepiecerolemodel.cpp
    src/models/tsumepiecerolemodel.h
    src/models/tsumereplylistmodel.cpp
    src/models/tsumereplylistmodel.h
)

set(SRC_WIDGETS
    src/widgets/actionbinding.cpp
    src/widgets/actionbinding.h
    src/widgets/appdialog.cpp
    src/widgets/appdialog.h
    src/widgets/appnotice.cpp
    src/widgets/appnotice.h
    src/widgets/apptooltipfilter.cpp
    src/widgets/apptooltipfilter.h
    src/widgets/boardicon.h
    src/widgets/contentheightlistwidget.h
    src/widgets/collapsiblegroupbox.cpp
    src/widgets/collapsiblegroupbox.h
    src/widgets/colorswatchbutton.cpp
    src/widgets/colorswatchbutton.h
    src/widgets/columnwidthmemory.cpp
    src/widgets/columnwidthmemory.h
    src/widgets/concealcover.cpp
    src/widgets/concealcover.h
    src/widgets/countspinbox.cpp
    src/widgets/countspinbox.h
    src/widgets/dialogcontentfit.cpp
    src/widgets/dialogcontentfit.h
    src/widgets/dialogfontscale.cpp
    src/widgets/dialogfontscale.h
    src/widgets/dialogfooterlayout.cpp
    src/widgets/dialogfooterlayout.h
    src/widgets/dialoglayout.cpp
    src/widgets/dialoglayout.h
    src/widgets/dialogutils.cpp
    src/widgets/dialogutils.h
    src/widgets/editactions.cpp
    src/widgets/editactions.h
    src/widgets/elidelabel.cpp
    src/widgets/elidelabel.h
    src/widgets/engineselector.cpp
    src/widgets/engineselector.h
    src/widgets/filepickerrow.cpp
    src/widgets/filepickerrow.h
    src/widgets/flowlayout.cpp
    src/widgets/flowlayout.h
    src/widgets/fontsizecontrol.cpp
    src/widgets/fontsizecontrol.h
    src/widgets/fontsizehelper.cpp
    src/widgets/fontsizehelper.h
    src/widgets/globaltooltip.cpp
    src/widgets/globaltooltip.h
    src/widgets/itemtextcutter.cpp
    src/widgets/itemtextcutter.h
    src/widgets/itemtextdelegate.cpp
    src/widgets/itemtextdelegate.h
    src/widgets/itemtextpainter.cpp
    src/widgets/itemtextpainter.h
    src/widgets/kifumovedelegate.h
    src/widgets/longlongspinbox.cpp
    src/widgets/longlongspinbox.h
    src/widgets/numericrightaligncommadelegate.h
    src/widgets/paginationbar.cpp
    src/widgets/paginationbar.h
    src/widgets/panelbutton.cpp
    src/widgets/panelbutton.h
    src/widgets/pvmovestrip.cpp
    src/widgets/pvmovestrip.h
    src/widgets/pvtextdelegate.h
    src/widgets/recentfilesmenu.cpp
    src/widgets/recentfilesmenu.h
    src/widgets/settingsformbinding.cpp
    src/widgets/settingsformbinding.h
    src/widgets/sliderspinbox.cpp
    src/widgets/sliderspinbox.h
    src/widgets/soundequalizerbox.cpp
    src/widgets/soundequalizerbox.h
    src/widgets/stepbuttons.cpp
    src/widgets/stepbuttons.h
    src/widgets/tablebuttondelegate.h
    src/widgets/tablemodelutils.h
    src/widgets/timecontroleditor.cpp
    src/widgets/timecontroleditor.h
    src/widgets/timecontrolpanel.cpp
    src/widgets/timecontrolpanel.h
    src/widgets/toolbarwidth.h
    src/widgets/unsavedchangesprompt.cpp
    src/widgets/unsavedchangesprompt.h
    src/widgets/wrappedlabel.cpp
    src/widgets/wrappedlabel.h
    src/widgets/panels/analysisresultspanel.cpp
    src/widgets/panels/analysisresultspanel.h
    src/widgets/panels/branchnodeitem.cpp
    src/widgets/panels/branchnodeitem.h
    src/widgets/panels/branchtreelayout.cpp
    src/widgets/panels/branchtreelayout.h
    src/widgets/panels/branchtreeview.cpp
    src/widgets/panels/branchtreeview.h
    src/widgets/panels/commenteditorpanel.cpp
    src/widgets/panels/commenteditorpanel.h
    src/widgets/panels/considerationpanel.cpp
    src/widgets/panels/considerationpanel.h
    src/widgets/panels/csalogpanel.cpp
    src/widgets/panels/csalogpanel.h
    src/widgets/panels/engineinfowidget.cpp
    src/widgets/panels/engineinfowidget.h
    src/widgets/panels/evaluationchartrange.cpp
    src/widgets/panels/evaluationchartrange.h
    src/widgets/panels/evaluationchartview.cpp
    src/widgets/panels/evaluationchartview.h
    src/widgets/panels/evaluationchartwidget.cpp
    src/widgets/panels/evaluationchartwidget.h
    src/widgets/panels/gameinfopane.cpp
    src/widgets/panels/gameinfopane.h
    src/widgets/panels/josekipositionbar.cpp
    src/widgets/panels/josekipositionbar.h
    src/widgets/panels/josekistatusbar.cpp
    src/widgets/panels/josekistatusbar.h
    src/widgets/panels/josekitableview.cpp
    src/widgets/panels/josekitableview.h
    src/widgets/panels/josekitoolbar.cpp
    src/widgets/panels/josekitoolbar.h
    src/widgets/panels/josekitreebreadcrumbbar.cpp
    src/widgets/panels/josekitreebreadcrumbbar.h
    src/widgets/panels/josekitreebutton.h
    src/widgets/panels/josekitreediagram.cpp
    src/widgets/panels/josekitreediagram.h
    src/widgets/panels/josekitreenavigationbar.cpp
    src/widgets/panels/josekitreenavigationbar.h
    src/widgets/panels/josekitreenodeitem.cpp
    src/widgets/panels/josekitreenodeitem.h
    src/widgets/panels/josekitreepreviewpane.cpp
    src/widgets/panels/josekitreepreviewpane.h
    src/widgets/panels/josekitreerows.cpp
    src/widgets/panels/josekitreerows.h
    src/widgets/panels/josekitreesearch.cpp
    src/widgets/panels/josekitreesearch.h
    src/widgets/panels/josekitreetoolbar.cpp
    src/widgets/panels/josekitreetoolbar.h
    src/widgets/panels/josekitreeview.cpp
    src/widgets/panels/josekitreeview.h
    src/widgets/panels/josekitreewindow.cpp
    src/widgets/panels/josekitreewindow.h
    src/widgets/panels/josekiwindow.cpp
    src/widgets/panels/josekiwindow.h
    src/widgets/panels/kifuanalysiscontrolbar.cpp
    src/widgets/panels/kifuanalysiscontrolbar.h
    src/widgets/panels/kifuanalysisdelegates.cpp
    src/widgets/panels/kifuanalysisdelegates.h
    src/widgets/panels/kifuanalysisdetailview.cpp
    src/widgets/panels/kifuanalysisdetailview.h
    src/widgets/panels/kifuanalysisfilterbar.cpp
    src/widgets/panels/kifuanalysisfilterbar.h
    src/widgets/panels/kifuanalysissplitter.cpp
    src/widgets/panels/kifuanalysissplitter.h
    src/widgets/panels/kifuanalysisstyle.cpp
    src/widgets/panels/kifuanalysisstyle.h
    src/widgets/panels/kifuanalysissummaryview.cpp
    src/widgets/panels/kifuanalysissummaryview.h
    src/widgets/panels/kifuanalysistableview.cpp
    src/widgets/panels/kifuanalysistableview.h
    src/widgets/panels/logpanel.cpp
    src/widgets/panels/logpanel.h
    src/widgets/panels/menubuttonface.cpp
    src/widgets/panels/menubuttonface.h
    src/widgets/panels/menubuttonwidget.cpp
    src/widgets/panels/menubuttonwidget.h
    src/widgets/panels/menufavoritedrag.cpp
    src/widgets/panels/menufavoritedrag.h
    src/widgets/panels/menuwindow.cpp
    src/widgets/panels/menuwindow.h
    src/widgets/panels/pvtableview.cpp
    src/widgets/panels/pvtableview.h
    src/widgets/panels/recordhighlightdelegate.cpp
    src/widgets/panels/recordhighlightdelegate.h
    src/widgets/panels/gameresultpanel.cpp
    src/widgets/panels/gameresultpanel.h
    src/widgets/panels/recordpane.cpp
    src/widgets/panels/recordpane.h
    src/widgets/panels/shogitreegraphicsview.cpp
    src/widgets/panels/shogitreegraphicsview.h
    src/widgets/panels/thinkingpanel.cpp
    src/widgets/panels/thinkingpanel.h
    src/widgets/panels/thinkingtableview.cpp
    src/widgets/panels/thinkingtableview.h
    src/widgets/panels/treenodedrawing.cpp
    src/widgets/panels/treenodedrawing.h
    src/widgets/panels/usilogpanel.cpp
    src/widgets/panels/usilogpanel.h
)

set(SRC_BOARD_RENDER
    src/views/render/boardgeometry.cpp
    src/views/render/boardgeometry.h
    src/views/render/boardoverlays.h
    src/views/render/boardrenderer.cpp
    src/views/render/boardrenderer.h
    src/views/render/boardstaticlayer.cpp
    src/views/render/boardstaticlayer.h
    src/views/render/boardsurfacepainter.cpp
    src/views/render/boardsurfacepainter.h
    src/views/render/piecepainter.cpp
    src/views/render/piecepainter.h
    src/views/render/playercardlayout.cpp
    src/views/render/playercardlayout.h
)

set(SRC_VIEWS
    src/views/boardchromewidget.cpp
    src/views/boardchromewidget.h
    src/views/boardresizegrip.cpp
    src/views/boardresizegrip.h
    src/views/boardviewerwidget.cpp
    src/views/boardviewerwidget.h
    src/views/playercard.cpp
    src/views/playercard.h
    src/views/scaledboardpreviewwidget.cpp
    src/views/scaledboardpreviewwidget.h
    src/views/shogiview.cpp
    src/views/shogiview.h
    src/views/shogiviewhighlighting.cpp
    src/views/shogiviewhighlighting.h
)

set(SRC_BOARD
    src/board/boardinputroute.h
    src/board/boardinteractioncontroller.cpp
    src/board/boardinteractioncontroller.h
    src/board/positioneditrules.cpp
    src/board/positioneditrules.h
    src/board/positioneditsession.cpp
    src/board/positioneditsession.h
)

set(SRC_DIALOGS
    src/dialogs/match/coachsettings.h
    src/dialogs/match/coachboard.cpp
    src/dialogs/match/coachboard.h
    src/dialogs/match/coachchatpanel.cpp
    src/dialogs/match/coachchatpanel.h
    src/dialogs/match/coachdialog.cpp
    src/dialogs/match/coachdialog.h
    src/dialogs/match/coachlessonpanel.cpp
    src/dialogs/match/coachlessonpanel.h
    src/dialogs/match/coachstatuspresenter.cpp
    src/dialogs/match/coachstatuspresenter.h
    src/dialogs/promotedialog.cpp
    src/dialogs/promotedialog.h
    src/dialogs/versiondialog.cpp
    src/dialogs/versiondialog.h
    src/dialogs/engine/changeenginesettingsdialog.cpp
    src/dialogs/engine/changeenginesettingsdialog.h
    src/dialogs/engine/enginedialogsettings.h
    src/dialogs/engine/engineoptiondescriptions.cpp
    src/dialogs/engine/engineoptiondescriptions.h
    src/dialogs/engine/engineoptionrow.cpp
    src/dialogs/engine/engineoptionrow.h
    src/dialogs/engine/enginerecommendationpanel.cpp
    src/dialogs/engine/enginerecommendationpanel.h
    src/dialogs/engine/engineregistrationdialog.cpp
    src/dialogs/engine/engineregistrationdialog.h
    src/dialogs/engine/enginesettingschangesbar.cpp
    src/dialogs/engine/enginesettingschangesbar.h
    src/dialogs/engine/enginesettingsoptionhandler.cpp
    src/dialogs/engine/enginesettingsoptionhandler.h
    src/dialogs/joseki/josekianalysisregisterdialog.cpp
    src/dialogs/joseki/josekianalysisregisterdialog.h
    src/dialogs/joseki/josekibookmergedialog.cpp
    src/dialogs/joseki/josekibookmergedialog.h
    src/dialogs/joseki/josekicoursedetailpane.cpp
    src/dialogs/joseki/josekicoursedetailpane.h
    src/dialogs/joseki/josekicoursedialog.cpp
    src/dialogs/joseki/josekicoursedialog.h
    src/dialogs/joseki/josekicoursetexts.cpp
    src/dialogs/joseki/josekicoursetexts.h
    src/dialogs/joseki/josekicourselistdelegate.cpp
    src/dialogs/joseki/josekicourselistdelegate.h
    src/dialogs/joseki/josekidrillstrip.cpp
    src/dialogs/joseki/josekidrillstrip.h
    src/dialogs/joseki/josekibookdrillsetupdialog.cpp
    src/dialogs/joseki/josekibookdrillsetupdialog.h
    src/dialogs/joseki/josekiexpanddialog.cpp
    src/dialogs/joseki/josekiexpanddialog.h
    src/dialogs/joseki/josekiimportdialog.cpp
    src/dialogs/joseki/josekiimportdialog.h
    src/dialogs/joseki/josekimergedialog.cpp
    src/dialogs/joseki/josekimergedialog.h
    src/dialogs/joseki/josekimoveboard.cpp
    src/dialogs/joseki/josekimoveboard.h
    src/dialogs/joseki/josekimovedialog.cpp
    src/dialogs/joseki/josekimovedialog.h
    src/dialogs/joseki/josekimoveinputwidget.cpp
    src/dialogs/joseki/josekimoveinputwidget.h
    src/dialogs/joseki/josekiplayoptionsdialog.cpp
    src/dialogs/joseki/josekiplayoptionsdialog.h
    src/dialogs/joseki/josekistudyboard.cpp
    src/dialogs/joseki/josekistudyboard.h
    src/dialogs/joseki/josekistudydialog.cpp
    src/dialogs/joseki/josekistudydialog.h
    src/dialogs/joseki/josekistudypanels.cpp
    src/dialogs/joseki/josekistudypanels.h
    src/dialogs/joseki/josekistudysidepanel.cpp
    src/dialogs/joseki/josekistudysidepanel.h
    src/dialogs/joseki/josekistudystatuspresenter.cpp
    src/dialogs/joseki/josekistudystatuspresenter.h
    src/dialogs/joseki/josekistudytopbar.cpp
    src/dialogs/joseki/josekistudytopbar.h
    src/dialogs/kifu/kifuanalysisdialog.cpp
    src/dialogs/kifu/kifuanalysisdialog.h
    src/dialogs/kifu/kifuanalysishelpdialog.cpp
    src/dialogs/kifu/kifuanalysishelpdialog.h
    src/dialogs/kifu/kifulibrarydialog.cpp
    src/dialogs/kifu/kifulibrarydialog.h
    src/dialogs/kifu/kifulibrarystatswidget.cpp
    src/dialogs/kifu/kifulibrarystatswidget.h
    src/dialogs/kifu/kifulibrarytablemodel.cpp
    src/dialogs/kifu/kifulibrarytablemodel.h
    src/dialogs/kifu/kifupastedialog.cpp
    src/dialogs/kifu/kifupastedialog.h
    src/dialogs/kifu/kifusavedialogs.cpp
    src/dialogs/kifu/kifusavedialogs.h
    src/dialogs/kifu/mistakereviewdialog.cpp
    src/dialogs/kifu/mistakereviewdialog.h
    src/dialogs/kifu/pvboarddialog.cpp
    src/dialogs/kifu/pvboarddialog.h
    src/dialogs/kifu/pvline.cpp
    src/dialogs/kifu/pvline.h
    src/dialogs/kifu/sfencollectiondialog.cpp
    src/dialogs/kifu/sfencollectiondialog.h
    src/dialogs/match/csagamedialog.cpp
    src/dialogs/match/csagamedialog.h
    src/dialogs/match/csawaitingdialog.cpp
    src/dialogs/match/csawaitingdialog.h
    src/dialogs/match/jishogiscoredialog.cpp
    src/dialogs/match/jishogiscoredialog.h
    src/dialogs/match/playersetupwidget.cpp
    src/dialogs/match/playersetupwidget.h
    src/dialogs/match/startgamedialog.cpp
    src/dialogs/match/startgamedialog.h
    src/dialogs/settings/appearancedetailstab.cpp
    src/dialogs/settings/appearancedetailstab.h
    src/dialogs/settings/appearancepiecetab.cpp
    src/dialogs/settings/appearancepiecetab.h
    src/dialogs/settings/boardappearancedialog.cpp
    src/dialogs/settings/boardappearancedialog.h
    src/dialogs/settings/boardappearancepreview.cpp
    src/dialogs/settings/boardappearancepreview.h
    src/dialogs/settings/boardappearancesamples.cpp
    src/dialogs/settings/boardappearancesamples.h
    src/dialogs/settings/boardpreviewpane.cpp
    src/dialogs/settings/boardpreviewpane.h
    src/dialogs/settings/byoyomisoundsettingsdialog.cpp
    src/dialogs/settings/byoyomisoundsettingsdialog.h
    src/dialogs/settings/custompiecemetadatadialog.cpp
    src/dialogs/settings/custompiecemetadatadialog.h
    src/dialogs/settings/evaluationchartsettingsdialog.cpp
    src/dialogs/settings/evaluationchartsettingsdialog.h
    src/dialogs/settings/fontsettingsdialog.cpp
    src/dialogs/settings/fontsettingsdialog.h
    src/dialogs/settings/shortcutlistdialog.cpp
    src/dialogs/settings/shortcutlistdialog.h
    src/dialogs/settings/piececreatorbasictab.cpp
    src/dialogs/settings/piececreatorbasictab.h
    src/dialogs/settings/piececreatordialog.cpp
    src/dialogs/settings/piececreatordialog.h
    src/dialogs/settings/piececreatorsurfacetab.cpp
    src/dialogs/settings/piececreatorsurfacetab.h
    src/dialogs/settings/pieceimagepanel.cpp
    src/dialogs/settings/pieceimagepanel.h
    src/dialogs/settings/pieceimageplacementview.cpp
    src/dialogs/settings/pieceimageplacementview.h
    src/dialogs/settings/piecesoundsettingsdialog.cpp
    src/dialogs/settings/piecesoundsettingsdialog.h
    src/dialogs/tsume/tsumecollectiondialog.cpp
    src/dialogs/tsume/tsumecollectiondialog.h
    src/dialogs/tsume/tsumecollectiondialog_ui.cpp
    src/dialogs/tsume/tsumecollectionhomebar.cpp
    src/dialogs/tsume/tsumecollectionhomebar.h
    src/dialogs/tsume/tsumecollectionloader.cpp
    src/dialogs/tsume/tsumecollectionloader.h
    src/dialogs/tsume/tsumecollectionsettingspanel.cpp
    src/dialogs/tsume/tsumecollectionsettingspanel.h
    src/dialogs/tsume/tsumegeneratorprogressformatter.cpp
    src/dialogs/tsume/tsumegeneratorprogressformatter.h
    src/dialogs/tsume/tsumehintcontrol.cpp
    src/dialogs/tsume/tsumehintcontrol.h
    src/dialogs/tsume/tsumepiecerolewindow.cpp
    src/dialogs/tsume/tsumepiecerolewindow.h
    src/dialogs/tsume/tsumeplaydialog.cpp
    src/dialogs/tsume/tsumeplaydialog.h
    src/dialogs/tsume/tsumeplaydialog_ui.cpp
    src/dialogs/tsume/tsumeplaystatuspresenter.cpp
    src/dialogs/tsume/tsumeplaystatuspresenter.h
    src/dialogs/tsume/tsumepositionpreview.cpp
    src/dialogs/tsume/tsumepositionpreview.h
    src/dialogs/tsume/tsumeproblemcard.cpp
    src/dialogs/tsume/tsumeproblemcard.h
    src/dialogs/tsume/tsumeprogressfilterbar.cpp
    src/dialogs/tsume/tsumeprogressfilterbar.h
    src/dialogs/tsume/tsumekifuexportbar.cpp
    src/dialogs/tsume/tsumekifuexportbar.h
    src/dialogs/tsume/tsumereplaycontrols.cpp
    src/dialogs/tsume/tsumereplaycontrols.h
    src/dialogs/tsume/tsumereplaypresenter.cpp
    src/dialogs/tsume/tsumereplaypresenter.h
    src/dialogs/tsume/tsumereviewwindows.cpp
    src/dialogs/tsume/tsumereviewwindows.h
    src/dialogs/tsume/tsumereplylistwindow.cpp
    src/dialogs/tsume/tsumereplylistwindow.h
    src/dialogs/tsume/tsumestatusbar.cpp
    src/dialogs/tsume/tsumestatusbar.h
    src/dialogs/tsume/tsumeshogigeneratordialog.cpp
    src/dialogs/tsume/tsumeshogigeneratordialog.h
    src/dialogs/tsume/tsumeshogigeneratorsettingspanel.cpp
    src/dialogs/tsume/tsumeshogigeneratorsettingspanel.h
    src/dialogs/tsume/tsumeshogisearchdialog.cpp
    src/dialogs/tsume/tsumeshogisearchdialog.h
)

set(SRC_AUDIO
    src/audio/config/byoyomisoundcue.h
    src/audio/config/piecesoundtone.h
    src/audio/config/soundequalizer.h
    src/audio/config/soundsettings.h
    src/audio/byoyomisoundcache.cpp
    src/audio/byoyomisoundcache.h
    src/audio/byoyomisoundplayer.cpp
    src/audio/byoyomisoundplayer.h
    src/audio/piecesoundplayer.cpp
    src/audio/piecesoundplayer.h
    src/audio/piecesoundprocessor.cpp
    src/audio/piecesoundprocessor.h
)

set(SRC_UI
    src/ui/controllers/coachcontroller.cpp
    src/ui/controllers/coachcontroller.h
    src/ui/controllers/boardmovecontroller.cpp
    src/ui/controllers/boardmovecontroller.h
    src/ui/controllers/boardsynccontroller.cpp
    src/ui/controllers/boardsynccontroller.h
    src/ui/controllers/branchtreeeditcontroller.cpp
    src/ui/controllers/branchtreeeditcontroller.h
    src/ui/controllers/colorschemecontroller.cpp
    src/ui/controllers/colorschemecontroller.h
    src/ui/controllers/commentcontroller.cpp
    src/ui/controllers/commentcontroller.h
    src/ui/controllers/considerationuicontroller.cpp
    src/ui/controllers/considerationuicontroller.h
    src/ui/controllers/csagameuicontroller.cpp
    src/ui/controllers/csagameuicontroller.h
    src/ui/controllers/debugscreenshotshortcut.cpp
    src/ui/controllers/debugscreenshotshortcut.h
    src/ui/controllers/dialoglauncher.cpp
    src/ui/controllers/dialoglauncher.h
    src/ui/controllers/imageexportcontroller.cpp
    src/ui/controllers/imageexportcontroller.h
    src/ui/controllers/josekibookcontroller.cpp
    src/ui/controllers/josekibookcontroller.h
    src/ui/controllers/josekimoveeditservice.cpp
    src/ui/controllers/josekimoveeditservice.h
    src/ui/controllers/josekiregistrationcontroller.cpp
    src/ui/controllers/josekiregistrationcontroller.h
    src/ui/controllers/josekicoursepackcontroller.cpp
    src/ui/controllers/josekicoursepackcontroller.h
    src/ui/controllers/josekistudyuicontroller.cpp
    src/ui/controllers/josekistudyuicontroller.h
    src/ui/controllers/josekitreebrowsestate.cpp
    src/ui/controllers/josekitreebrowsestate.h
    src/ui/controllers/josekitreebuildcoordinator.cpp
    src/ui/controllers/josekitreebuildcoordinator.h
    src/ui/controllers/josekitreekifubridge.cpp
    src/ui/controllers/josekitreekifubridge.h
    src/ui/controllers/josekitreewindowcontroller.cpp
    src/ui/controllers/josekitreewindowcontroller.h
    src/ui/controllers/josekiwindowcontroller.cpp
    src/ui/controllers/josekiwindowcontroller.h
    src/ui/controllers/kifuanalysiscommentcontroller.cpp
    src/ui/controllers/kifuanalysiscommentcontroller.h
    src/ui/controllers/kifuanalysiscontroller.cpp
    src/ui/controllers/kifuanalysiscontroller.h
    src/ui/controllers/kifuclipboardcontroller.cpp
    src/ui/controllers/kifuclipboardcontroller.h
    src/ui/controllers/kifufilecontroller.cpp
    src/ui/controllers/kifufilecontroller.h
    src/ui/controllers/kifulibraryuicontroller.cpp
    src/ui/controllers/kifulibraryuicontroller.h
    src/ui/controllers/kifumistakedrillcontroller.cpp
    src/ui/controllers/kifumistakedrillcontroller.h
    src/ui/controllers/kifunavigationcontroller.cpp
    src/ui/controllers/kifunavigationcontroller.h
    src/ui/controllers/languagecontroller.cpp
    src/ui/controllers/languagecontroller.h
    src/ui/controllers/localgameresulttext.cpp
    src/ui/controllers/localgameresulttext.h
    src/ui/controllers/localgameuicontroller.cpp
    src/ui/controllers/localgameuicontroller.h
    src/ui/controllers/mainwindowactions.cpp
    src/ui/controllers/mainwindowactions.h
    src/ui/controllers/mainwindowappearancecontroller.cpp
    src/ui/controllers/mainwindowappearancecontroller.h
    src/ui/controllers/matchcommandcontroller.cpp
    src/ui/controllers/matchcommandcontroller.h
    src/ui/controllers/matchrecordsession.cpp
    src/ui/controllers/matchrecordsession.h
    src/ui/controllers/menuwindowcontroller.cpp
    src/ui/controllers/menuwindowcontroller.h
    src/ui/controllers/mistakequestions.cpp
    src/ui/controllers/mistakequestions.h
    src/ui/controllers/mistakereviewcontroller.cpp
    src/ui/controllers/mistakereviewcontroller.h
    src/ui/controllers/pendingdocumenteditors.h
    src/ui/controllers/pvboardcontroller.cpp
    src/ui/controllers/pvboardcontroller.h
    src/ui/controllers/pvvariationcontroller.cpp
    src/ui/controllers/pvvariationcontroller.h
    src/ui/controllers/recentkifucontroller.cpp
    src/ui/controllers/recentkifucontroller.h
    src/ui/controllers/screenshotservice.cpp
    src/ui/controllers/screenshotservice.h
    src/ui/controllers/sessionresetcoordinator.cpp
    src/ui/controllers/sessionresetcoordinator.h
    src/ui/controllers/settingsresetcontroller.cpp
    src/ui/controllers/settingsresetcontroller.h
    src/ui/controllers/tsumesearchuicontroller.cpp
    src/ui/controllers/tsumesearchuicontroller.h
    src/ui/controllers/uisettingsmigrator.cpp
    src/ui/controllers/uisettingsmigrator.h
    src/ui/controllers/usicommandcontroller.cpp
    src/ui/controllers/usicommandcontroller.h
    src/ui/docks/docklayoutmanager.cpp
    src/ui/docks/docklayoutmanager.h
    src/ui/docks/dockregistry.cpp
    src/ui/docks/dockregistry.h
    src/ui/docks/docksettings.cpp
    src/ui/docks/docksettings.h
    src/ui/docks/floatingdockwidget.cpp
    src/ui/docks/floatingdockwidget.h
    src/ui/policy/appcapabilities.h
    src/ui/policy/mainwindowactionpolicy.cpp
    src/ui/policy/mainwindowactionpolicy.h
    src/ui/policy/operationpolicy.cpp
    src/ui/policy/operationpolicy.h
    src/ui/policy/uistatepolicymanager.cpp
    src/ui/policy/uistatepolicymanager.h
    src/ui/presenters/boardarrowactions.cpp
    src/ui/presenters/boardarrowactions.h
    src/ui/presenters/candidatearrowpresenter.cpp
    src/ui/presenters/candidatearrowpresenter.h
    src/ui/presenters/enginedisplaypresenter.cpp
    src/ui/presenters/enginedisplaypresenter.h
    src/ui/presenters/evaluationgraphpresenter.cpp
    src/ui/presenters/evaluationgraphpresenter.h
    src/ui/presenters/gameresultpresenter.cpp
    src/ui/presenters/gameresultpresenter.h
    src/ui/presenters/josekiopeningpresenter.cpp
    src/ui/presenters/josekiopeningpresenter.h
    src/ui/presenters/josekitreetextformatter.cpp
    src/ui/presenters/josekitreetextformatter.h
    src/ui/presenters/kifuanalysisrowpresenter.cpp
    src/ui/presenters/kifuanalysisrowpresenter.h
    src/ui/presenters/kifudisplaypresenter.cpp
    src/ui/presenters/kifudisplaypresenter.h
    src/ui/presenters/notificationpresenter.cpp
    src/ui/presenters/notificationpresenter.h
    src/ui/presenters/playerinfopresenter.cpp
    src/ui/presenters/playerinfopresenter.h
    src/ui/presenters/thinkingconcealpresenter.cpp
    src/ui/presenters/thinkingconcealpresenter.h
    src/ui/presenters/timedisplaypresenter.cpp
    src/ui/presenters/timedisplaypresenter.h
    src/ui/presenters/usimodelbinding.cpp
    src/ui/presenters/usimodelbinding.h
)

set(SRC_AUTOMATION
    src/automation/automationactionpolicy.cpp
    src/automation/automationactionpolicy.h
    src/automation/automationcommands.cpp
    src/automation/automationcommands.h
    src/automation/automationcommands_action.cpp
    src/automation/automationcommands_app.cpp
    src/automation/automationcommands_board.cpp
    src/automation/automationcommands_branch.cpp
    src/automation/automationcommands_clipboard.cpp
    src/automation/automationcommands_dialog.cpp
    src/automation/automationcommands_dock.cpp
    src/automation/automationcommands_kifu.cpp
    src/automation/automationcommands_menu.cpp
    src/automation/automationcommands_position.cpp
    src/automation/automationcommands_screenshot.cpp
    src/automation/automationcommands_ui.cpp
    src/automation/automationcommands_widget.cpp
    src/automation/automationcontext.h
    src/automation/automationdispatcher.cpp
    src/automation/automationdispatcher.h
    src/automation/automationinput.cpp
    src/automation/automationinput.h
    src/automation/automationinteractions.cpp
    src/automation/automationinteractions.h
    src/automation/automationparams.h
    src/automation/automationselectorregistry.cpp
    src/automation/automationselectorregistry.h
    src/automation/automationserver.cpp
    src/automation/automationserver.h
    src/automation/automationwidgetadapters.cpp
    src/automation/automationwidgetadapters.h
    src/automation/automationwidgetadapters_app.cpp
    src/automation/automationwidgetadapters_internal.h
    src/automation/automationwidgetadapters_read.cpp
    src/automation/automationwidgetadapters_write.cpp
    src/automation/automationwidgets.cpp
    src/automation/automationwidgets.h
)

set(SRC_APP
    src/app/applicationlogging.cpp
    src/app/applicationlogging.h
    src/app/appsettingsmigration.cpp
    src/app/appsettingsmigration.h
    src/app/mainwindow.cpp
    src/app/mainwindow.h
    src/app/mainwindowcomposer.cpp
    src/app/mainwindowcomposer.h
    src/app/mainwindowcomposer_automation.cpp
    src/app/modules/analysismodule.cpp
    src/app/modules/analysismodule.h
    src/app/modules/appcoreservices.cpp
    src/app/modules/appcoreservices.h
    src/app/modules/boardmodule.cpp
    src/app/modules/boardmodule.h
    src/app/modules/josekimodule.cpp
    src/app/modules/josekimodule.h
    src/app/modules/matchmodule.cpp
    src/app/modules/matchmodule.h
    src/app/modules/recordmodule.cpp
    src/app/modules/recordmodule.h
    src/app/modules/shellmodule.cpp
    src/app/modules/shellmodule.h
)

set(SRC_CLI
    src/cli/boardimagerenderer.cpp
    src/cli/boardimagerenderer.h
    src/cli/cliargs.cpp
    src/cli/cliargs.h
    src/cli/cliasyncjobloop.h
    src/cli/clicommands.h
    src/cli/clicommands_basic.cpp
    src/cli/clicommands_coaching.cpp
    src/cli/clicommands_engine.cpp
    src/cli/clicommands_p2p.cpp
    src/cli/clicommands_splice.cpp
    src/cli/clicommands_tsume.cpp
    src/cli/clicommandspecs.cpp
    src/cli/clicommandspecs.h
    src/cli/clicommandspecs_parse.cpp
    src/cli/clicontrolprotocol.cpp
    src/cli/clicontrolprotocol.h
    src/cli/clieventstream.h
    src/cli/clioutput.cpp
    src/cli/clioutput.h
    src/cli/clistopwatcher.cpp
    src/cli/clistopwatcher.h
    src/cli/enginecatalog.cpp
    src/cli/enginecatalog.h
    src/cli/main.cpp
    src/cli/matesearchrunner.cpp
    src/cli/matesearchrunner.h
    src/cli/sfenvalidationjson.cpp
    src/cli/sfenvalidationjson.h
    src/cli/tsumeclifields.cpp
    src/cli/tsumeclifields.h
    src/cli/tsumeclihelpers.h
    src/cli/tsumeverificationrunner.cpp
    src/cli/tsumeverificationrunner.h
)
# ==== P2P対局（docs/dev/p2p-game-spec.md） ====
# 既定は ON で、libsodium と Rust（cargo）が要る（QtKeychain は任意）。-DENABLE_P2P_PLAY=OFF にすると、それらを
# 要求せず、P2P の部品も通信プロセスも作らない。
option(ENABLE_P2P_PLAY "Build P2P play (requires libsodium and a Rust toolchain)" ON)
set(SRC_P2P_PROTOCOL)
set(SRC_P2P_CLI)
set(SRC_P2P_NETWORK)
set(SRC_P2P_GUI)
# P2P対局に要るものが見つからないときは、入れ方と、P2P対局なしでビルドする方法を添えて止める
function(sbq_p2p_requirement_missing WHAT HOW)
    message(FATAL_ERROR
        "P2P play: ${WHAT} was not found.\n"
        "  ${HOW}\n"
        "  To build without P2P play, configure with -DENABLE_P2P_PLAY=OFF.")
endfunction()
if(ENABLE_P2P_PLAY)
    if(MSVC)
        # Windows（MSVC）には pkg-config がないので、libsodium の公式のビルド済みの配布物（libsodium-*-msvc.zip）を
        # 展開したフォルダを SODIUM_ROOT で受け取る（include/ と x64/Release/v143/dynamic/ などがある）。
        # DLL はアプリの隣に置く
        set(SODIUM_ROOT "" CACHE PATH "Folder of the prebuilt libsodium for MSVC (contains include/ and x64/)")
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64")
            set(_sodium_arch ARM64)
        else()
            set(_sodium_arch x64)
        endif()
        find_path(SODIUM_INCLUDE_DIR sodium.h HINTS ${SODIUM_ROOT}/include)
        find_library(SODIUM_IMPORT_LIBRARY libsodium
            HINTS ${SODIUM_ROOT}/${_sodium_arch}/Release/v143/dynamic ${SODIUM_ROOT}/${_sodium_arch}/Release/v142/dynamic
                  ${SODIUM_ROOT}/lib)
        if(SODIUM_IMPORT_LIBRARY)
            get_filename_component(_sodium_lib_dir ${SODIUM_IMPORT_LIBRARY} DIRECTORY)
            find_file(SODIUM_RUNTIME_DLL libsodium.dll HINTS ${_sodium_lib_dir} ${SODIUM_ROOT}/bin)
        endif()
        if(NOT SODIUM_INCLUDE_DIR OR NOT SODIUM_IMPORT_LIBRARY OR NOT SODIUM_RUNTIME_DLL)
            sbq_p2p_requirement_missing("libsodium 1.0.18 or later"
                "Extract the official prebuilt libsodium-<version>-msvc.zip and pass its libsodium folder with -DSODIUM_ROOT=<folder>.")
        endif()
        add_library(PkgConfig::SODIUM SHARED IMPORTED)
        set_target_properties(PkgConfig::SODIUM PROPERTIES
            IMPORTED_IMPLIB ${SODIUM_IMPORT_LIBRARY}
            IMPORTED_LOCATION ${SODIUM_RUNTIME_DLL}
            INTERFACE_INCLUDE_DIRECTORIES ${SODIUM_INCLUDE_DIR})
    else()
        find_package(PkgConfig)
        if(NOT PkgConfig_FOUND)
            sbq_p2p_requirement_missing("pkg-config (to find libsodium)"
                "Install pkg-config (pkgconf) and libsodium (libsodium-dev on Debian and Ubuntu).")
        endif()
        pkg_check_modules(SODIUM IMPORTED_TARGET libsodium>=1.0.18)
        if(NOT SODIUM_FOUND)
            sbq_p2p_requirement_missing("libsodium 1.0.18 or later"
                "Install libsodium (libsodium-dev on Debian and Ubuntu, libsodium on Arch Linux and Homebrew).")
        endif()
        if(SODIUM_VERSION VERSION_LESS "1.0.21")
            message(WARNING "System libsodium ${SODIUM_VERSION} is older than 1.0.21 (CVE-2025-69277 affects < 1.0.21). "
                            "Use libsodium >= 1.0.21 for release builds.")
        endif()
    endif()
    # OS の鍵の保管庫。無ければプレイヤー鍵はパスフレーズで暗号化したファイルにだけ置ける
    find_package(Qt6Keychain CONFIG QUIET)
    find_program(CARGO_EXECUTABLE cargo)
    if(NOT CARGO_EXECUTABLE)
        sbq_p2p_requirement_missing("a Rust toolchain (cargo, Rust 1.85 or later)"
            "Install Rust from https://rustup.rs/ or from your package manager.")
    endif()

    # 表示名の文字の表は protocol/ の1つだけを、通信プロセス（Rust）と同じ内容で取り込む
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/protocol/displayname-v1.txt SBQ_DISPLAYNAME_TABLE)
    configure_file(cmake/p2pdisplaynametable.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/p2pdisplaynametable.h @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS protocol/displayname-v1.txt)
    # ビルドの使用期限（実装仕様 3.1節）。起点は構成した時刻（SOURCE_DATE_EPOCH があればそれ）で、ここで
    # 1回だけ決めて通信プロセスの cargo にも渡す（SBQ_P2P_BUILD_EPOCH）。使用期限日数や LAN ポート等の
    # 固定定数は protocol/schema.json から生成される p2pschema_generated.h / schema_generated.rs を単一正本とする
    string(TIMESTAMP SBQ_P2P_BUILD_EPOCH "%s" UTC)
    configure_file(cmake/p2pbuildinfo.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/p2pbuildinfo.h @ONLY)

    set(SRC_P2P_PROTOCOL
        src/game/p2p/p2pcbor.cpp
        src/game/p2p/p2pcbor.h
        src/game/p2p/p2pcontrolchannel.cpp
        src/game/p2p/p2pcontrolchannel.h
        src/game/p2p/p2pdisplayname.cpp
        src/game/p2p/p2pdisplayname.h
        src/game/p2p/p2pevidence.cpp
        src/game/p2p/p2pevidence.h
        src/game/p2p/p2pevidenceverifier.cpp
        src/game/p2p/p2pevidenceverifier.h
        src/game/p2p/p2pframes.cpp
        src/game/p2p/p2pframes.h
        src/game/p2p/p2pfriend.cpp
        src/game/p2p/p2pfriend.h
        src/game/p2p/p2pgamerules.cpp
        src/game/p2p/p2pgamerules.h
        src/game/p2p/p2pmatch.cpp
        src/game/p2p/p2pmatch.h
        src/game/p2p/p2pmatchresync.cpp
        src/game/p2p/p2pmatchtimer.h
        src/game/p2p/p2presultnegotiator.cpp
        src/game/p2p/p2presultnegotiator.h
        src/game/p2p/p2pnegotiation.cpp
        src/game/p2p/p2pnegotiation.h
        src/game/p2p/p2pprotocol.cpp
        src/game/p2p/p2pprotocol.h
        src/game/p2p/p2precordkinds.cpp
        src/game/p2p/p2precordkinds.h
        src/game/p2p/p2pschema_generated.h
        src/game/p2p/p2psettlement.h
        src/game/p2p/p2psignature.cpp
        src/game/p2p/p2psignature.h
        src/game/p2p/p2psignedline.cpp
        src/game/p2p/p2psignedline.h
    )
    set(SRC_P2P_CLI
        src/cli/matchverificationservice.cpp
        src/cli/matchverificationservice.h
    )
    set(SRC_P2P_NETWORK
        src/network/p2p/lobby/p2pbuildexpiry.cpp
        src/network/p2p/lobby/p2pbuildexpiry.h
        src/network/p2p/lobby/p2pfriendpresence.cpp
        src/network/p2p/lobby/p2pfriendpresence.h
        src/network/p2p/lobby/p2plobbyservice.cpp
        src/network/p2p/lobby/p2plobbyservice.h
        src/network/p2p/match/p2pclockmonitor.cpp
        src/network/p2p/match/p2pclockmonitor.h
        src/network/p2p/match/p2penginetiming.cpp
        src/network/p2p/match/p2penginetiming.h
        src/network/p2p/match/p2pgamechannel.cpp
        src/network/p2p/match/p2pgamechannel.h
        src/network/p2p/match/p2pgamecoordinator.cpp
        src/network/p2p/match/p2pgamecoordinator.h
        src/network/p2p/peer/p2ptransport.h
        src/network/p2p/peer/peerconfinement.h
        src/network/p2p/peer/peeripc.cpp
        src/network/p2p/peer/peeripc.h
        src/network/p2p/peer/peeripc_detail.h
        src/network/p2p/peer/peeripc_generated.cpp
        src/network/p2p/peer/peeripcschema_generated.h
        src/network/p2p/peer/peerprocess.cpp
        src/network/p2p/peer/peerprocess.h
        src/network/p2p/storage/p2pevidenceservice.cpp
        src/network/p2p/storage/p2pevidenceservice.h
        src/network/p2p/storage/p2pidentitycodec.cpp
        src/network/p2p/storage/p2pidentitycodec.h
        src/network/p2p/storage/p2pidentitystore.cpp
        src/network/p2p/storage/p2pidentitystore.h
        src/network/p2p/storage/p2pknownpeers.cpp
        src/network/p2p/storage/p2pknownpeers.h
        src/network/p2p/storage/p2pownerfile.cpp
        src/network/p2p/storage/p2pownerfile.h
        src/network/p2p/storage/p2pplayerprofile.cpp
        src/network/p2p/storage/p2pplayerprofile.h
        src/network/p2p/storage/p2pplayerslot.h
        src/network/p2p/storage/p2precordstore.cpp
        src/network/p2p/storage/p2precordstore.h
    )
    if(WIN32)
        list(APPEND SRC_P2P_NETWORK src/network/p2p/peer/peerconfinement_win.cpp)
    else()
        list(APPEND SRC_P2P_NETWORK src/network/p2p/peer/peerconfinement_posix.cpp)
    endif()
    set(SRC_P2P_GUI
        src/dialogs/p2p/p2pacceptinvitebox.cpp
        src/dialogs/p2p/p2pacceptinvitebox.h
        src/dialogs/p2p/p2pchoicecard.cpp
        src/dialogs/p2p/p2pchoicecard.h
        src/dialogs/p2p/p2pconditionsbox.cpp
        src/dialogs/p2p/p2pconditionsbox.h
        src/dialogs/p2p/p2pconfirmdialog.cpp
        src/dialogs/p2p/p2pconfirmdialog.h
        src/dialogs/p2p/p2pconnectionpanel.cpp
        src/dialogs/p2p/p2pconnectionpanel.h
        src/dialogs/p2p/p2pcreateinvitebox.cpp
        src/dialogs/p2p/p2pcreateinvitebox.h
        src/dialogs/p2p/p2pgamepanel.cpp
        src/dialogs/p2p/p2pgamepanel.h
        src/dialogs/p2p/p2phistorypanel.cpp
        src/dialogs/p2p/p2phistorypanel.h
        src/dialogs/p2p/p2pidentitydialog.cpp
        src/dialogs/p2p/p2pidentitydialog.h
        src/dialogs/p2p/p2pinviteclipboard.cpp
        src/dialogs/p2p/p2pinviteclipboard.h
        src/dialogs/p2p/p2pinvitepanel.cpp
        src/dialogs/p2p/p2pinvitepanel.h
        src/dialogs/p2p/p2ppeerspanel.cpp
        src/dialogs/p2p/p2ppeerspanel.h
        src/dialogs/p2p/p2psettingspanel.cpp
        src/dialogs/p2p/p2psettingspanel.h
        src/dialogs/p2p/p2pstatusstrip.cpp
        src/dialogs/p2p/p2pstatusstrip.h
        src/dialogs/p2p/p2pwindow.cpp
        src/dialogs/p2p/p2pwindow.h
        src/dialogs/p2p/p2pwindowtext.cpp
        src/dialogs/p2p/p2pwindowtext.h
        src/ui/controllers/p2pgameuicontroller.cpp
        src/ui/controllers/p2pgameuicontroller.h
        src/ui/controllers/p2poffercontroller.cpp
        src/ui/controllers/p2poffercontroller.h
        src/ui/controllers/p2precordscontroller.cpp
        src/ui/controllers/p2precordscontroller.h
    )
endif()

# ==== Application Icon ====
# Windows用リソースファイル
if(WIN32)
    set(APP_ICON_RESOURCE_WINDOWS "${CMAKE_CURRENT_SOURCE_DIR}/resources/platform/app.rc")
endif()

# macOS用アイコン
if(APPLE)
    set(MACOSX_BUNDLE_ICON_FILE shogiboardq.icns)
    set(APP_ICON_MACOS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/shogiboardq.icns")
    set_source_files_properties(${APP_ICON_MACOS} PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
endif()

# ==== 共通コンパイル定義・外部依存 ====
# Shift_JIS 変換: ICU なしの Qt では OS の変換機能を使う（Windows は Win32 API）
set(SBQ_ICONV_LIBS)
if(NOT WIN32)
    find_package(Iconv REQUIRED)
    list(APPEND SBQ_ICONV_LIBS Iconv::Iconv)
endif()

# リリースビルドでは qDebug() 出力を無効化
set(SBQ_COMPILE_DEFINITIONS
    $<$<NOT:$<CONFIG:Debug>>:QT_NO_DEBUG_OUTPUT>
    APP_VERSION="${APP_VERSION}"
    SBQ_SHIDARE_VERSION="${SHIDARE_VERSION}"
)
if(ENABLE_P2P_PLAY)
    list(APPEND SBQ_COMPILE_DEFINITIONS SBQ_ENABLE_P2P=1)
    if(Qt6Keychain_FOUND)
        list(APPEND SBQ_COMPILE_DEFINITIONS SBQ_HAVE_QTKEYCHAIN=1)
    endif()
endif()

# ==== ガイドの画像を撮るためのビルド（P2P対局を自動化 API から操作する） ====
# ふだんは --automation で起動すると P2P対局を作らない（ローカルのソケットから招待・対局・確定を始めさせない。
# docs/dev/p2p-game-spec.md 11章）。このオプションを付けたビルドだけ、ガイドの画像を撮るために自動化 API から
# P2P対局を操作できる。配布してはならないので、Debug 構成のみに限定しインストールもさせない
option(ENABLE_P2P_DOCS_AUTOMATION "Let the automation API drive P2P play, for guide screenshots only (Debug only, never distribute)" OFF)
if(ENABLE_P2P_DOCS_AUTOMATION)
    if(NOT ENABLE_P2P_PLAY)
        message(FATAL_ERROR "ENABLE_P2P_DOCS_AUTOMATION needs ENABLE_P2P_PLAY=ON")
    endif()
    if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE MATCHES "^[Dd][Ee][Bb][Uu][Gg]$")
        message(FATAL_ERROR "ENABLE_P2P_DOCS_AUTOMATION is for guide screenshots and is restricted to Debug builds (current: '${CMAKE_BUILD_TYPE}')")
    endif()
    message(WARNING "ENABLE_P2P_DOCS_AUTOMATION=ON: the automation API can drive P2P play in Debug builds. Do not distribute this build.")
    list(APPEND SBQ_COMPILE_DEFINITIONS
        $<$<CONFIG:Debug>:SBQ_P2P_DOCS_AUTOMATION=1>)
endif()

option(ENABLE_P2P_PEER_OVERRIDE "Allow SHOGIBOARDQ_PEER_EXECUTABLE override for local development (Debug only, never distribute)" OFF)
if(ENABLE_P2P_PEER_OVERRIDE)
    if(NOT ENABLE_P2P_PLAY)
        message(FATAL_ERROR "ENABLE_P2P_PEER_OVERRIDE needs ENABLE_P2P_PLAY=ON")
    endif()
    if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE MATCHES "^[Dd][Ee][Bb][Uu][Gg]$")
        message(FATAL_ERROR "ENABLE_P2P_PEER_OVERRIDE is restricted to Debug builds (current: '${CMAKE_BUILD_TYPE}')")
    endif()
    message(WARNING "ENABLE_P2P_PEER_OVERRIDE=ON: SHOGIBOARDQ_PEER_EXECUTABLE is enabled in Debug builds. Do not distribute this build.")
    list(APPEND SBQ_COMPILE_DEFINITIONS
        $<$<CONFIG:Debug>:SBQ_ENABLE_P2P_PEER_OVERRIDE=1>)
endif()

# ==== 層別静的ライブラリ DAG ====
# 各ターゲットは自層の include ディレクトリのみを PUBLIC 公開し、下位層への一方向依存を CMake/リンカでも強制する。

# 1. コア基盤（Qt6::Core / Concurrent のみ。GUI・Network・Sql・Shidare 非依存）
qt_add_library(sbq_core STATIC
    ${SRC_COMMON}
    ${SRC_CORE}
    ${SRC_SERVICES}
    ${SRC_KIFU}
    ${SRC_ENGINE}
    ${SRC_GAME}
)
target_include_directories(sbq_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/common
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/services
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/model
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/text
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/formats
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/joseki
    ${CMAKE_CURRENT_SOURCE_DIR}/src/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/src/game
)
target_link_libraries(sbq_core PUBLIC Qt6::Core Qt6::Concurrent ${SBQ_ICONV_LIBS})
if(WIN32)
    target_link_libraries(sbq_core PUBLIC advapi32)
endif()
target_compile_definitions(sbq_core PUBLIC ${SBQ_COMPILE_DEFINITIONS})

# 2. 通常解析（検討・棋譜解析・詰み探索 — Shidare / 詰将棋ドメイン非依存）
qt_add_library(sbq_analysis STATIC ${SRC_ANALYSIS})
target_include_directories(sbq_analysis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis)
target_link_libraries(sbq_analysis PUBLIC sbq_core sbq_joseki_study)

# 3. 詰将棋ソルバ（Shidare 詰み探索・検証器・外部クライアント）
qt_add_library(sbq_tsume_solver STATIC ${SRC_TSUME_SOLVER})
target_include_directories(sbq_tsume_solver PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tsume/common
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tsume/solver
)
target_link_libraries(sbq_tsume_solver PUBLIC sbq_core shidare_tsume Qt6::Concurrent)

# 3b. 所有者限定 SQLite 接続ヘルパ（sbq_core の Qt6::Sql 非依存を維持）
qt_add_library(sbq_sqlite STATIC ${SRC_SERVICES_SQL})
target_include_directories(sbq_sqlite PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/services/sql)
target_link_libraries(sbq_sqlite PUBLIC sbq_core Qt6::Sql)

# 3c. 定跡学習（コースパック・ドリルセッション・SQLite 進捗）
qt_add_library(sbq_joseki_study STATIC ${SRC_JOSEKI_STUDY})
target_include_directories(sbq_joseki_study PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/joseki/study)
target_link_libraries(sbq_joseki_study PUBLIC sbq_core sbq_sqlite)

# 3d. 棋譜ライブラリ（SQLite 索引・自動戦型判定・同一局面検索・個人戦績集計）と、過去の悪手の復習帳
qt_add_library(sbq_kifu_library STATIC ${SRC_KIFU_LIBRARY})
target_include_directories(sbq_kifu_library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/library
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kifu/review)
target_link_libraries(sbq_kifu_library PUBLIC sbq_core sbq_sqlite sbq_joseki_study Qt6::Sql)

# 4. 詰将棋対局・問題集・進捗（SQLite + 問題集リソース。gen 非依存）
qt_add_library(sbq_tsume_play STATIC ${SRC_TSUME_PLAY})
target_include_directories(sbq_tsume_play PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/tsume/play)
target_link_libraries(sbq_tsume_play PUBLIC sbq_core sbq_tsume_solver sbq_sqlite Qt6::Sql)

# 5. 詰将棋生成・逆算ビーム・エクソン接合（play 非依存）
qt_add_library(sbq_tsume_gen STATIC ${SRC_TSUME_GEN})
target_include_directories(sbq_tsume_gen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/tsume/gen)
target_link_libraries(sbq_tsume_gen PUBLIC sbq_core sbq_tsume_solver Qt6::Concurrent)

# 6. P2P プロトコル・暗号署名・証跡検証（ENABLE_P2P_PLAY 時のみ）
if(ENABLE_P2P_PLAY)
    qt_add_library(sbq_p2p_protocol STATIC ${SRC_P2P_PROTOCOL})
    target_include_directories(sbq_p2p_protocol PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/game/p2p
        ${CMAKE_CURRENT_BINARY_DIR}/generated
    )
    target_link_libraries(sbq_p2p_protocol PUBLIC sbq_core PkgConfig::SODIUM)
endif()

# 7. CLI・自動化 API・MCP 共通ヘッドレス層（GUI・Network・Analysis・Engine・Tsume・P2P 非依存）
qt_add_library(sbq_headless STATIC
    ${SRC_HEADLESS}
)
target_include_directories(sbq_headless PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/headless)
target_link_libraries(sbq_headless PUBLIC sbq_core)

# 8. ネットワーク・CSA・P2P 通信プロセス層
qt_add_library(sbq_network STATIC
    ${SRC_NETWORK}
    ${SRC_P2P_NETWORK}
)
target_include_directories(sbq_network PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/network
    ${CMAKE_CURRENT_SOURCE_DIR}/src/network/csa
)
target_link_libraries(sbq_network PUBLIC sbq_core Qt6::Network Qt6::Concurrent)
if(ENABLE_P2P_PLAY)
    target_include_directories(sbq_network PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/network/p2p/peer
        ${CMAKE_CURRENT_SOURCE_DIR}/src/network/p2p/storage
        ${CMAKE_CURRENT_SOURCE_DIR}/src/network/p2p/match
        ${CMAKE_CURRENT_SOURCE_DIR}/src/network/p2p/lobby
    )
    target_link_libraries(sbq_network PUBLIC sbq_p2p_protocol)
    if(Qt6Keychain_FOUND)
        target_link_libraries(sbq_network PUBLIC Qt6Keychain::Qt6Keychain)
    endif()
    if(WIN32)
        # 通信プロセスを AppContainer で起動する（src/network/p2p/peer/peerconfinement_win.cpp）
        target_link_libraries(sbq_network PUBLIC userenv advapi32)
    endif()
endif()

# 9. スタイル・書体・盤面見た目・画像書き出し
qt_add_library(sbq_style STATIC ${SRC_STYLE})
target_include_directories(sbq_style PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/style)
target_link_libraries(sbq_style PUBLIC sbq_core Qt6::Widgets)

# 10. モデル・汎用ウィジェット・チャート
qt_add_library(sbq_widgets STATIC
    ${SRC_MODELS}
    ${SRC_WIDGETS}
)
target_include_directories(sbq_widgets PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/models
    ${CMAKE_CURRENT_SOURCE_DIR}/src/widgets
    ${CMAKE_CURRENT_SOURCE_DIR}/src/widgets/panels
    ${CMAKE_CURRENT_SOURCE_DIR}/src/audio/config
)
target_link_libraries(sbq_widgets PUBLIC sbq_core sbq_style Qt6::Widgets Qt6::Concurrent)

# 11. 音声再生（Qt6::Multimedia 依存を隔離。Widgets 非依存）
qt_add_library(sbq_audio STATIC ${SRC_AUDIO})
target_include_directories(sbq_audio PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/audio
    ${CMAKE_CURRENT_SOURCE_DIR}/src/audio/config
)
target_link_libraries(sbq_audio PUBLIC sbq_core Qt6::Multimedia)

# 12. 盤面描画コア（ステートレス描画器 — CLI の render-board と GUI が共有。sbq_widgets 非依存）
qt_add_library(sbq_board_render STATIC ${SRC_BOARD_RENDER})
target_include_directories(sbq_board_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/views/render)
target_link_libraries(sbq_board_render PUBLIC sbq_core sbq_style)

# 13. 盤面描画ビュー（ShogiView 等の GUI ビュー）
qt_add_library(sbq_views STATIC ${SRC_VIEWS})
target_include_directories(sbq_views PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/views)
target_link_libraries(sbq_views PUBLIC sbq_core sbq_style sbq_board_render sbq_widgets)

# 14. アプリ GUI 層（board / dialogs / ui / automation / app + .ui）
qt_add_library(sbq_gui STATIC
    ${SRC_BOARD}
    ${SRC_DIALOGS}
    ${SRC_UI}
    ${SRC_AUTOMATION}
    ${SRC_APP}
    ${SRC_P2P_GUI}
    ${UI_FILES}
)
target_include_directories(sbq_gui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/board
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/joseki
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/kifu
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/match
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/p2p
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/settings
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs/tsume
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/controllers
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/docks
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/policy
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/presenters
    ${CMAKE_CURRENT_SOURCE_DIR}/src/automation
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app/modules
)
target_link_libraries(sbq_gui PUBLIC
    sbq_core
    sbq_analysis
    sbq_joseki_study
    sbq_kifu_library
    sbq_tsume_solver
    sbq_tsume_play
    sbq_tsume_gen
    sbq_headless
    sbq_network
    sbq_style
    sbq_widgets
    sbq_audio
    sbq_views
)
if(ENABLE_P2P_PLAY)
    target_link_libraries(sbq_gui PUBLIC sbq_p2p_protocol)
endif()

# AUTOMOC（Ninja）は既存ビルドフォルダで ENABLE_P2P_PLAY を切り替えたときに moc 一覧を取り残すことがあるため、
# 条件付き P2P ソースを含むターゲットの AUTOMOC 時刻印を不整合時だけ再生成させる
foreach(_sbq_p2p_target IN ITEMS sbq_network sbq_gui shogiboardq-cli)
    set(_sbq_autogen_dir ${CMAKE_CURRENT_BINARY_DIR}/${_sbq_p2p_target}_autogen)
    if(EXISTS ${_sbq_autogen_dir}/mocs_compilation.cpp)
        file(STRINGS ${_sbq_autogen_dir}/mocs_compilation.cpp _sbq_p2p_mocs REGEX "moc_p2p")
        if((ENABLE_P2P_PLAY AND NOT _sbq_p2p_mocs) OR (NOT ENABLE_P2P_PLAY AND _sbq_p2p_mocs))
            file(REMOVE ${_sbq_autogen_dir}/timestamp)
        endif()
    endif()
endforeach()

# 既存テスト互換の集約 INTERFACE ライブラリ
add_library(shogiboardq_static INTERFACE)
target_link_libraries(shogiboardq_static INTERFACE sbq_gui)

# ==== Executable ====
qt_add_executable(ShogiBoardQ
    MANUAL_FINALIZATION
    src/app/main.cpp
    resources/shogiboardq.qrc
    ${APP_ICON_RESOURCE_WINDOWS}
    ${APP_ICON_MACOS}
)
target_link_libraries(ShogiBoardQ PRIVATE sbq_gui)
# 内蔵 USI エンジン Shidare と定跡（および任意の NNUE モデル）をアプリと同時にビルドし、
# 実行ファイルの隣から登録不要で使えるようにする
add_dependencies(ShogiBoardQ shidare)
if(TARGET shidare_book)
    add_dependencies(ShogiBoardQ shidare_book)
endif()
if(TARGET shidare_eval)
    add_dependencies(ShogiBoardQ shidare_eval)
endif()
if(APPLE)
    # macOS .app バンドルでは実行ファイルを Contents/MacOS/、定跡・任意NNUEを Contents/Resources/Shidare/ に置く
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:shidare> $<TARGET_FILE_DIR:ShogiBoardQ>/shidare
        VERBATIM
    )
    if(TARGET shidare_book)
        add_custom_command(TARGET ShogiBoardQ POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                $<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/Shidare/book
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE_DIR:shidare>/book/shidare_book.db
                $<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/Shidare/book/shidare_book.db
            VERBATIM
        )
    endif()
    if(TARGET shidare_eval)
        add_custom_command(TARGET ShogiBoardQ POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                $<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/Shidare/eval
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE_DIR:shidare>/eval/shidare.nnue
                $<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/Shidare/eval/shidare.nnue
            VERBATIM
        )
    endif()
elseif(CMAKE_CONFIGURATION_TYPES)
    # Visual Studio 等のマルチ構成ビルドでは ShogiBoardQ と shidare の出力フォルダが分かれるため配置を揃える
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ShogiBoardQ>/Shidare
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:shidare> $<TARGET_FILE_DIR:ShogiBoardQ>/Shidare/$<TARGET_FILE_NAME:shidare>
        VERBATIM
    )
    if(TARGET shidare_book)
        add_custom_command(TARGET ShogiBoardQ POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ShogiBoardQ>/Shidare/book
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE_DIR:shidare>/book/shidare_book.db
                $<TARGET_FILE_DIR:ShogiBoardQ>/Shidare/book/shidare_book.db
            VERBATIM
        )
    endif()
    if(TARGET shidare_eval)
        add_custom_command(TARGET ShogiBoardQ POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ShogiBoardQ>/Shidare/eval
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE_DIR:shidare>/eval/shidare.nnue
                $<TARGET_FILE_DIR:ShogiBoardQ>/Shidare/eval/shidare.nnue
            VERBATIM
        )
    endif()
endif()

# ==== CLI ====
# MCP サーバー（mcp/）から使う CLI 実行ファイル（app / dialogs / ui / automation / network / tsume_play / Multimedia 非依存）
qt_add_executable(shogiboardq-cli
    ${SRC_CLI}
    ${SRC_P2P_CLI}
    resources/shogiboardq.qrc
)
target_include_directories(shogiboardq-cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/cli)
target_link_libraries(shogiboardq-cli PRIVATE
    sbq_core
    sbq_joseki_study
    sbq_analysis
    sbq_tsume_solver
    sbq_tsume_gen
    sbq_headless
    sbq_style
    sbq_board_render
)
if(ENABLE_P2P_PLAY)
    target_link_libraries(shogiboardq-cli PRIVATE sbq_p2p_protocol)
endif()
add_dependencies(shogiboardq-cli shidare)
if(TARGET shidare_book)
    add_dependencies(shogiboardq-cli shidare_book)
endif()
if(TARGET shidare_eval)
    add_dependencies(shogiboardq-cli shidare_eval)
endif()

# ==== 同梱の追加駒セット（外部 pieces/ フォルダへ配置。標準の駒のみ shogiboardq.qrc に内蔵） ====
# 画像は *.svg（Sente_|Gote_<駒ID>45.svg）か、駒パックの形で置く絵の駒 picture_* の *.png
# 駒の制作に使う同梱の楷書体（pieces/fonts/。フォントファイルとライセンス文）も同じフォルダに置く
# 入力ファイル群とスタンプファイルで依存関係を管理し、未変更時の増分ビルドでの全件走査を省く
file(GLOB_RECURSE _bundled_piece_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces/*.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces/*.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces/fonts/*.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces/fonts/*-OFL.txt"
)
set(_bundled_pieces_stamp "${CMAKE_CURRENT_BINARY_DIR}/.bundled_pieces.stamp")
add_custom_command(
    OUTPUT "${_bundled_pieces_stamp}"
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces
        -DDEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/pieces
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_pieces.cmake
    COMMAND ${CMAKE_COMMAND} -E touch "${_bundled_pieces_stamp}"
    DEPENDS
        ${_bundled_piece_inputs}
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_pieces.cmake"
    COMMENT "Syncing bundled external piece sets"
    VERBATIM
)
add_custom_target(bundled_pieces ALL DEPENDS "${_bundled_pieces_stamp}")
add_dependencies(ShogiBoardQ bundled_pieces)
add_dependencies(shogiboardq-cli bundled_pieces)
if(APPLE)
    # macOS .app バンドルでは Contents/MacOS/ に非コードのサブディレクトリを置くと codesign が失敗するため、
    # Contents/Resources/pieces に配置する
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces
            -DDEST_DIR=$<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/pieces
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_pieces.cmake
        VERBATIM
    )
elseif(CMAKE_CONFIGURATION_TYPES)
    # Visual Studio 等のマルチ構成ビルドでは実行ファイルの出力フォルダの隣にも配置する
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/resources/images/pieces
            -DDEST_DIR=$<TARGET_FILE_DIR:ShogiBoardQ>/pieces
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_pieces.cmake
        VERBATIM
    )
endif()

# ==== 同梱の定跡学習コースパック（外部 courses/ フォルダへ配置） ====
file(GLOB_RECURSE _bundled_course_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/data/courses/*/course.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/courses/*/i18n/*.json"
)
set(_bundled_courses_stamp "${CMAKE_CURRENT_BINARY_DIR}/.bundled_courses.stamp")
add_custom_command(
    OUTPUT "${_bundled_courses_stamp}"
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/data/courses
        -DDEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/courses
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_courses.cmake
    COMMAND ${CMAKE_COMMAND} -E touch "${_bundled_courses_stamp}"
    DEPENDS
        ${_bundled_course_inputs}
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_courses.cmake"
    COMMENT "Syncing bundled joseki study courses"
    VERBATIM
)
add_custom_target(bundled_courses ALL DEPENDS "${_bundled_courses_stamp}")
add_dependencies(ShogiBoardQ bundled_courses)
add_dependencies(shogiboardq-cli bundled_courses)
if(APPLE)
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/data/courses
            -DDEST_DIR=$<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/courses
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_courses.cmake
        VERBATIM
    )
elseif(CMAKE_CONFIGURATION_TYPES)
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/data/courses
            -DDEST_DIR=$<TARGET_FILE_DIR:ShogiBoardQ>/courses
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_courses.cmake
        VERBATIM
    )
endif()

# ==== 付属の詰将棋問題集（詰将棋問題一覧が、実行ファイルの近くの tsumeshogi/ から開く） ====
file(GLOB _bundled_tsume_inputs CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/tsumeshogi/tsume_*ply_1000_*.txt")
set(_bundled_tsume_stamp "${CMAKE_CURRENT_BINARY_DIR}/.bundled_tsumeshogi.stamp")
add_custom_command(
    OUTPUT "${_bundled_tsume_stamp}"
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/data/tsumeshogi
        -DDEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/tsumeshogi
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_tsumeshogi.cmake
    COMMAND ${CMAKE_COMMAND} -E touch "${_bundled_tsume_stamp}"
    DEPENDS
        ${_bundled_tsume_inputs}
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_tsumeshogi.cmake"
    COMMENT "Syncing bundled tsume collections"
    VERBATIM
)
add_custom_target(bundled_tsumeshogi ALL DEPENDS "${_bundled_tsume_stamp}")
add_dependencies(ShogiBoardQ bundled_tsumeshogi)
if(APPLE)
    set(_bundled_tsume_app_dir "$<TARGET_FILE_DIR:ShogiBoardQ>/../Resources/tsumeshogi")
elseif(CMAKE_CONFIGURATION_TYPES)
    set(_bundled_tsume_app_dir "$<TARGET_FILE_DIR:ShogiBoardQ>/tsumeshogi")
endif()
if(DEFINED _bundled_tsume_app_dir)
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/data/tsumeshogi
            -DDEST_DIR=${_bundled_tsume_app_dir}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_bundled_tsumeshogi.cmake
        VERBATIM
    )
endif()

# ==== P2P対局の通信プロセス（Rust。ENABLE_P2P_PLAY のときだけ） ====
# Cargo.lock で版を固定した依存だけを使い（--locked）、実行ファイルはアプリと同じフォルダに置く（実装仕様 10.4節）。
if(ENABLE_P2P_PLAY)
    set(SBQ_CARGO_TARGET_DIR ${CMAKE_BINARY_DIR}/cargo)
    if(WIN32)
        set(SBQ_PEER_NAME shogiboardq-peer.exe)
    else()
        set(SBQ_PEER_NAME shogiboardq-peer)
    endif()
    # 親環境の RUSTFLAGS / CARGO_ENCODED_RUSTFLAGS による .cargo/config.toml 堅牢化フラグ上書きを防ぐ（L11）。
    # macOS では、通信プロセスの最小の OS の版をアプリと同じにする（rustc は MACOSX_DEPLOYMENT_TARGET を読む）
    set(SBQ_CARGO_ENV --unset=RUSTFLAGS --unset=CARGO_ENCODED_RUSTFLAGS SBQ_P2P_BUILD_EPOCH=${SBQ_P2P_BUILD_EPOCH})
    if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
        list(APPEND SBQ_CARGO_ENV MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET})
    endif()
    add_custom_target(shogiboardq_peer ALL
        COMMAND ${CMAKE_COMMAND} -E env ${SBQ_CARGO_ENV}
            ${CARGO_EXECUTABLE} build --release --locked -p shogiboardq-peer --target-dir ${SBQ_CARGO_TARGET_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SBQ_CARGO_TARGET_DIR}/release/${SBQ_PEER_NAME} $<TARGET_FILE_DIR:ShogiBoardQ>/${SBQ_PEER_NAME}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Building the P2P communication process (shogiboardq-peer) with cargo"
        USES_TERMINAL
        VERBATIM
    )
    add_dependencies(ShogiBoardQ shogiboardq_peer)
    if(MSVC)
        add_custom_command(TARGET ShogiBoardQ POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SODIUM_RUNTIME_DLL} $<TARGET_FILE_DIR:ShogiBoardQ>
            VERBATIM)
    endif()
endif()

# .qm 生成（.ts → .qm コンパイルのみ、高速）
# qt_add_translation は lrelease のみ実行し、lupdate（ソーススキャン）をスキップする
# lupdate が必要な場合は update_translations ターゲットを使用する
qt_add_translation(QM_FILES ${TS_FILES})

# .qm ファイルをビルドターゲットとして追加
add_custom_target(translations ALL DEPENDS ${QM_FILES})
add_dependencies(ShogiBoardQ translations)

# lupdate（ソースから .ts ファイルを更新）は明示的に実行する
# 使用方法: cmake --build build --target update_translations
add_custom_target(update_translations
    COMMAND Qt6::lupdate ${CMAKE_SOURCE_DIR}/src -ts ${TS_FILES}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Running lupdate to update .ts files from source..."
    VERBATIM
)

# .qm ファイルを実行可能ファイルと同じディレクトリにコピー
foreach(QM_FILE ${QM_FILES})
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${QM_FILE}
            $<TARGET_FILE_DIR:ShogiBoardQ>
        COMMENT "Copying ${QM_FILE} to output directory"
    )
endforeach()

# Bundle the standard Qt dialog translations as well (deploy scripts may omit them).
get_filename_component(SHOGIBOARDQ_QT_TRANSLATIONS_DIR "${QT6_INSTALL_TRANSLATIONS}"
    ABSOLUTE BASE_DIR "${QT6_INSTALL_PREFIX}")
set(SHOGIBOARDQ_QT_DIALOG_TRANSLATIONS)
foreach(language ja zh_CN zh_TW)
    set(qm "${SHOGIBOARDQ_QT_TRANSLATIONS_DIR}/qtbase_${language}.qm")
    if(EXISTS "${qm}")
        list(APPEND SHOGIBOARDQ_QT_DIALOG_TRANSLATIONS "${qm}")
    endif()
endforeach()
if(SHOGIBOARDQ_QT_DIALOG_TRANSLATIONS)
    qt_add_resources(ShogiBoardQ qt_dialog_translations
        PREFIX "/translations/qt"
        BASE "${SHOGIBOARDQ_QT_TRANSLATIONS_DIR}"
        FILES ${SHOGIBOARDQ_QT_DIALOG_TRANSLATIONS})
endif()

# ==== Bundle properties ====
get_target_property(SHOGIBOARDQ_QT_LIBRARY_TYPE Qt6::Core TYPE)
configure_file(cmake/qt-build.json.in ${CMAKE_CURRENT_BINARY_DIR}/qt-build.json @ONLY)

# 通常ビルドでもオフラインでライセンスを参照できる。配布版には scripts/qt_licenses.py
# が対応する Qt ソースのメタデータと第三者ライセンスを追加する。
add_custom_command(TARGET ShogiBoardQ POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/resources/licenses $<TARGET_FILE_DIR:ShogiBoardQ>/licenses
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/qt-build.json $<TARGET_FILE_DIR:ShogiBoardQ>/licenses/BUILD.json
    VERBATIM
)

set_target_properties(ShogiBoardQ PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.hnakada123.ShogiBoardQ
    MACOSX_BUNDLE_BUNDLE_VERSION ${APP_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${APP_VERSION}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

# ==== Testing ====
option(BUILD_TESTING "Build test executables" OFF)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

# ==== Install ====
include(GNUInstallDirs)

# 撮影用のビルドはインストール・パッケージにしない（配布物に紛れ込ませない）
if(ENABLE_P2P_DOCS_AUTOMATION)
    install(CODE "message(FATAL_ERROR \"ENABLE_P2P_DOCS_AUTOMATION builds must not be installed or packaged\")")
endif()
if(ENABLE_P2P_PEER_OVERRIDE)
    install(CODE "message(FATAL_ERROR \"ENABLE_P2P_PEER_OVERRIDE builds must not be installed or packaged\")")
endif()

install(DIRECTORY resources/licenses/ DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/licenses/ShogiBoardQ)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qt-build.json
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/licenses/ShogiBoardQ RENAME BUILD.json)

# 実行ファイル
install(TARGETS ShogiBoardQ
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(TARGETS shogiboardq-cli
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
# 内蔵 USI エンジン Shidare（macOS ではバンドル内へ POST_BUILD で同梱済み）
if(NOT APPLE)
    install(TARGETS shidare RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}/Shidare)
    if(TARGET shidare_book)
        install(FILES $<TARGET_FILE_DIR:shidare>/book/shidare_book.db
            DESTINATION ${CMAKE_INSTALL_BINDIR}/Shidare/book
        )
    endif()
    if(TARGET shidare_eval)
        install(FILES $<TARGET_FILE_DIR:shidare>/eval/shidare.nnue
            DESTINATION ${CMAKE_INSTALL_BINDIR}/Shidare/eval
        )
    endif()
endif()
# P2P対局の通信プロセス（アプリと同じフォルダから起動する）
# macOS ではアプリのバンドルの中（Contents/MacOS）に作ってあるので、バンドルと一緒に入る
if(ENABLE_P2P_PLAY AND NOT APPLE)
    install(PROGRAMS $<TARGET_FILE_DIR:ShogiBoardQ>/${SBQ_PEER_NAME} DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(MSVC)
        install(FILES ${SODIUM_RUNTIME_DLL} DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()

# デスクトップエントリ
install(FILES resources/platform/shogiboardq.desktop
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
)

# Linux用アプリケーションアイコン（512x512、透明な余白を縮小）
install(FILES resources/icons/linux/shogiboardq.png
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/512x512/apps
)

# 翻訳ファイル（.qm）
install(FILES ${QM_FILES}
    DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# 同梱の追加駒セット・定跡学習コース・詰将棋問題集（macOS ではバンドルの Contents/Resources/ へ POST_BUILD で同梱済み）
if(WIN32)
    install(DIRECTORY resources/images/pieces/
        DESTINATION ${CMAKE_INSTALL_BINDIR}/pieces
        FILES_MATCHING PATTERN "*.svg"
        PATTERN "*.png"
        PATTERN "fonts/*.ttf"
        PATTERN "fonts/*-OFL.txt"
        PATTERN "wood_straight" EXCLUDE
    )
    install(DIRECTORY data/courses/
        DESTINATION ${CMAKE_INSTALL_BINDIR}/courses
        FILES_MATCHING PATTERN "*.json"
    )
    install(FILES ${_bundled_tsume_inputs} DESTINATION ${CMAKE_INSTALL_BINDIR}/data/tsumeshogi)
elseif(NOT APPLE)
    install(DIRECTORY resources/images/pieces/
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/shogiboardq/pieces
        FILES_MATCHING PATTERN "*.svg"
        PATTERN "*.png"
        PATTERN "fonts/*.ttf"
        PATTERN "fonts/*-OFL.txt"
        PATTERN "wood_straight" EXCLUDE
    )
    install(DIRECTORY data/courses/
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/shogiboardq/courses
        FILES_MATCHING PATTERN "*.json"
    )
    install(FILES ${_bundled_tsume_inputs} DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/shogiboardq/tsumeshogi)
endif()

# ==== Finalize ====
qt_finalize_executable(ShogiBoardQ)
