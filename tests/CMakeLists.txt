# ==== Test Suite for ShogiBoardQ ====
find_package(Qt6 REQUIRED COMPONENTS Test Widgets Network Sql)

# 配布文書の生成は Python で実装されているため、同じ実装を直接検証する。
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME tst_qt_licenses
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_qt_licenses.py)
    set_tests_properties(tst_qt_licenses PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    add_test(NAME tst_bundled_licenses
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_bundled_licenses.py)
    set_tests_properties(tst_bundled_licenses PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    # P2P対局の通信プロセスに取り込む Rust のライブラリのライセンス一覧（内蔵の文書が Cargo.lock と合っているか）
    add_test(NAME tst_rust_licenses
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_rust_licenses.py)
    set_tests_properties(tst_rust_licenses PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1" TIMEOUT 120)
    # P2P プロトコル・IPC スキーマ単一正本（protocol/schema.json）と C++/Rust 生成ファイルの同期確認
    add_test(NAME tst_p2p_schema_sync
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_p2p_schema_sync.py)
    set_tests_properties(tst_p2p_schema_sync PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
endif()

# Common source root
set(SRC ${CMAKE_SOURCE_DIR}/src)

# マルチ構成ジェネレータ（Visual Studio）でも Release/ 等に分けず、テストと mock 実行ファイルを
# fixtures と同じディレクトリへ出力する（applicationDirPath() から fixtures や mock を探すため）
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>")

# Common include directories for all tests
set(TEST_INCLUDES
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${SRC}
    ${SRC}/core
    ${SRC}/game
    ${SRC}/kifu
    ${SRC}/kifu/model
    ${SRC}/kifu/formats
    ${SRC}/kifu/joseki
    ${SRC}/board
    ${SRC}/common
    ${SRC}/style
    ${SRC}/models
    ${SRC}/services
    ${SRC}/audio
    ${SRC}/ui
    ${SRC}/ui/controllers
    ${SRC}/ui/docks
    ${SRC}/ui/policy
    ${SRC}/ui/presenters
    ${SRC}/views
    ${SRC}/widgets
    ${SRC}/dialogs
    ${SRC}/analysis
    ${SRC}/tsume/solver
    ${SRC}/tsume/play
    ${SRC}/tsume/gen
    ${SRC}/engine
    ${SRC}/network
    ${SRC}/app
)

# Common link libraries
set(TEST_LIBS Qt6::Test Qt6::Widgets Qt6::Network Qt6::Concurrent)
if(NOT WIN32)
    list(APPEND TEST_LIBS Iconv::Iconv)  # shiftjiscodec.cpp
endif()

# Settings sources (全ドメイン設定ファイル)
set(SETTINGS_SOURCES
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
    ${SRC}/services/analysissettings.cpp
    ${SRC}/style/appearancesettings.cpp
    ${SRC}/style/piecestylecatalog.cpp
    ${SRC}/services/docksettings.cpp
    ${SRC}/services/gamesettings.cpp
    ${SRC}/services/josekisettings.cpp
    ${SRC}/services/tsumeshogisettings.cpp
    ${SRC}/services/engineselectionsettings.cpp
    ${SRC}/services/builtinengines.cpp
    ${SRC}/services/registeredengines.cpp
    ${SRC}/services/engineprofilestore.cpp
    ${SRC}/services/settingsmigrator.cpp
    ${SRC}/common/executabledirectory.cpp
)

# Copy fixtures to build directory
file(COPY fixtures DESTINATION ${CMAKE_CURRENT_BINARY_DIR})

# 共通ソース: EngineMoveValidator + 依存ファイル
set(EMV_SOURCES
    ${SRC}/core/enginemovevalidator.cpp
    ${SRC}/core/fmvattacks.cpp
    ${SRC}/core/fmvbitboard81.cpp
    ${SRC}/core/fmvconverter.cpp
    ${SRC}/core/fmvlegalcore.cpp
    ${SRC}/core/fmvmovegeneration.cpp
    ${SRC}/core/fmvposition.cpp
)

# 局面の値（Position）は core のほぼすべての部品が使うので、どのテストにもつなぐ
add_library(position_test STATIC ${SRC}/core/shogiposition.cpp ${SRC}/core/usiposition.cpp)
target_include_directories(position_test PRIVATE ${TEST_INCLUDES})
target_link_libraries(position_test PRIVATE Qt6::Core)

add_library(kifupresentation_test STATIC
    ${SRC}/kifu/model/gameinfo.cpp
    ${SRC}/kifu/model/kifubranchnode.cpp
    ${SRC}/kifu/kifupresentation.cpp
    ${SRC}/kifu/model/timecontroltext.cpp
    ${SRC}/kifu/formats/ki2movenotation.cpp
    ${SRC}/services/notationstyle.cpp
    ${EMV_SOURCES}
    ${SRC}/core/pvtext.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp)
target_include_directories(kifupresentation_test PRIVATE ${TEST_INCLUDES})
target_link_libraries(kifupresentation_test PRIVATE Qt6::Core position_test)

add_library(applicationfonts_test STATIC ${SRC}/style/applicationfonts.cpp)
target_include_directories(applicationfonts_test PRIVATE ${TEST_INCLUDES})
target_link_libraries(applicationfonts_test PRIVATE Qt6::Widgets)

# 画面を出さずに試験する（offscreen）ときの環境変数。Windows の offscreen は書体を Qt の lib/fonts からしか
# 探さず、書体が1つも無いまま文字の幅を測るので、Windows の書体のフォルダを渡す（既定の書体は offscreen_test_font.cpp）
set(SHOGI_TEST_OFFSCREEN_ENV "QT_QPA_PLATFORM=offscreen")
if(WIN32)
    if(DEFINED ENV{WINDIR})
        file(TO_CMAKE_PATH "$ENV{WINDIR}/Fonts" _shogi_windows_font_dir)
    else()
        set(_shogi_windows_font_dir "C:/Windows/Fonts")
    endif()
    string(APPEND SHOGI_TEST_OFFSCREEN_ENV ";QT_QPA_FONTDIR=${_shogi_windows_font_dir}")
endif()

# ---- Helper macro to add a test ----
macro(add_shogi_test NAME)
    add_executable(${NAME} ${ARGN} ${CMAKE_CURRENT_SOURCE_DIR}/offscreen_test_font.cpp)
    target_include_directories(${NAME} PRIVATE ${TEST_INCLUDES})
    target_compile_definitions(${NAME} PRIVATE SHOGIBOARDQ_TESTING=1 SBQ_HAYANAGI_VERSION="${HAYANAGI_VERSION}")
    target_link_libraries(${NAME} PRIVATE ${TEST_LIBS} kifupresentation_test applicationfonts_test position_test)
    set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
    add_test(NAME ${NAME} COMMAND ${NAME})
    # ヘッドレスCI環境でもWidgetsテストを実行できるようにする
    set_tests_properties(${NAME} PROPERTIES
        ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};SHOGIBOARDQ_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/${NAME};XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/${NAME}"
    )
endmacro()

# ============================================================
# Unit 1: Core Data Structures
# ============================================================
add_shogi_test(tst_coredatastructures tst_coredatastructures.cpp)
target_link_libraries(tst_coredatastructures PRIVATE shogiboardq_static)

# ============================================================
# Unit 1b: ErrorBus (severity levels)
# ============================================================
add_shogi_test(tst_errorbus
    tst_errorbus.cpp
    ${SRC}/common/errorbus.cpp
)

# ============================================================
# Unit 1c: ExecutableDirectory（リンクから起動したときの実行ファイルのフォルダ）
# ============================================================
add_shogi_test(tst_executabledirectory
    tst_executabledirectory.cpp
    ${SRC}/common/executabledirectory.cpp
)

# ============================================================
# Unit 2: ShogiBoard
# ============================================================
add_shogi_test(tst_shogiboard
    tst_shogiboard.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# ============================================================
# Unit 2b: ShogiMove
# ============================================================
add_shogi_test(tst_shogimove
    tst_shogimove.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/core/shogiboard.cpp
)

# ============================================================
# Unit 2b2: USI の指し手の値型と表示座標
# ============================================================
add_shogi_test(tst_usimove
    tst_usimove.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/core/shogiboard.cpp
)

# ============================================================
# Unit 2c: ShogiNotation（盤の筋・段と駒の表記）
# ============================================================
add_shogi_test(tst_shoginotation
    tst_shoginotation.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/core/shogiboard.cpp
)

# ============================================================
# Unit 2d: MoveValidator (comprehensive piece movement tests)
# ============================================================
add_shogi_test(tst_movevalidator
    tst_movevalidator.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# ============================================================
# Unit 3: SfenReplay
# ============================================================
add_shogi_test(tst_sfenreplay
    tst_sfenreplay.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogiboard.cpp
)

# エンジンに探索させる局面（UsiPosition）
add_shogi_test(tst_usiposition
    tst_usiposition.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# ============================================================
# Unit 3b: PvLine（読み筋盤の読み筋）
# ============================================================
add_shogi_test(tst_pvline tst_pvline.cpp)
target_link_libraries(tst_pvline PRIVATE shogiboardq_static)
add_shogi_test(tst_pvmovestrip tst_pvmovestrip.cpp)
target_link_libraries(tst_pvmovestrip PRIVATE shogiboardq_static)

# ============================================================
# Unit 4: ShogiClock
# ============================================================
add_shogi_test(tst_shogiclock
    tst_shogiclock.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogiclock.cpp
)

# ============================================================
# Unit 4b: KifuTextDecoder
# ============================================================
add_shogi_test(tst_kifutextdecoder
    tst_kifutextdecoder.cpp
    ${SRC}/kifu/model/kifutextdecoder.cpp
    ${SRC}/kifu/model/shiftjiscodec.cpp
    ${SRC}/common/logcategories.cpp
)

add_shogi_test(tst_app_paths
    tst_app_paths.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)

add_shogi_test(tst_kifuformat
    tst_kifuformat.cpp
    ${SRC}/kifu/kifuformat.cpp
    ${SRC}/kifu/formats/parsecommon.cpp
    ${SRC}/kifu/model/kifutextdecoder.cpp
    ${SRC}/kifu/model/shiftjiscodec.cpp
    ${SRC}/kifu/formats/bodcodec.cpp
    ${SRC}/kifu/formats/bodtextgenerator.cpp
    ${SRC}/kifu/formats/terminalcodes.cpp
    ${SRC}/kifu/formats/usencodec.cpp
    ${SRC}/common/logcategories.cpp
)

# ============================================================
# Unit 5: KIF / KI2 Converters
# ============================================================
add_shogi_test(tst_kifconverter tst_kifconverter.cpp)
target_link_libraries(tst_kifconverter PRIVATE shogiboardq_static)

add_shogi_test(tst_ki2converter tst_ki2converter.cpp)
target_link_libraries(tst_ki2converter PRIVATE shogiboardq_static)

# ============================================================
# Unit 6: CSA / JKF / USI / USEN Converters
# ============================================================
add_shogi_test(tst_csaconverter tst_csaconverter.cpp)
target_link_libraries(tst_csaconverter PRIVATE shogiboardq_static)

add_shogi_test(tst_jkfconverter tst_jkfconverter.cpp)
target_link_libraries(tst_jkfconverter PRIVATE shogiboardq_static)

add_shogi_test(tst_usiconverter tst_usiconverter.cpp)
target_link_libraries(tst_usiconverter PRIVATE shogiboardq_static)

add_shogi_test(tst_usenconverter tst_usenconverter.cpp)
target_link_libraries(tst_usenconverter PRIVATE shogiboardq_static)

# ============================================================
# Unit 7: KifuBranchTree + LiveGameSession + Navigation
# ============================================================
add_shogi_test(tst_kifubranchtree
    tst_kifubranchtree.cpp
    ${SRC}/kifu/model/kifubranchtree.cpp
    ${SRC}/kifu/model/kifubranchnode.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogiboard.cpp
)

add_shogi_test(tst_livegamesession tst_livegamesession.cpp)
target_link_libraries(tst_livegamesession PRIVATE shogiboardq_static)

add_shogi_test(tst_navigation tst_navigation.cpp)
target_link_libraries(tst_navigation PRIVATE shogiboardq_static)

# ============================================================
# Unit 7c: KifuBranchListModel
# ============================================================
add_shogi_test(tst_kifubranchlistmodel tst_kifubranchlistmodel.cpp)
target_link_libraries(tst_kifubranchlistmodel PRIVATE shogiboardq_static)


# ============================================================
# Unit 8: GameRecordModel
# ============================================================
add_shogi_test(tst_kifudocument tst_kifudocument.cpp)
target_link_libraries(tst_kifudocument PRIVATE shogiboardq_static)

# JKF の書き出し（分岐ツリーの指し手と局面から作る）と読み込みの往復
add_shogi_test(tst_jkfexporter tst_jkfexporter.cpp)
target_link_libraries(tst_jkfexporter PRIVATE shogiboardq_static)

# ============================================================
# Unit 8a-2: KifuSaveFile・KifuSaveDialogs (拡張子による保存形式の判定・上書き保存・確認)
# ============================================================
add_shogi_test(tst_kifusavedialogs
    tst_kifusavedialogs.cpp
    ${SRC}/kifu/kifusavefile.cpp
    ${SRC}/kifu/kifuformat.cpp
    ${SRC}/kifu/formats/parsecommon.cpp
    ${SRC}/kifu/model/kifutextdecoder.cpp
    ${SRC}/kifu/formats/terminalcodes.cpp
    ${SRC}/kifu/formats/usencodec.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/dialogs/kifusavedialogs.cpp
    ${SRC}/widgets/unsavedchangesprompt.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/kifu/kifufilefilter.cpp
    ${SRC}/kifu/model/shiftjiscodec.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)

# ============================================================
# Unit 8b: Kifu Comment Sync (GameRecordModel ↔ liveDisp / BranchTree)
# ============================================================
add_shogi_test(tst_kifu_comment_sync tst_kifu_comment_sync.cpp)
target_link_libraries(tst_kifu_comment_sync PRIVATE shogiboardq_static)

# ============================================================
# Unit 9: JosekiWindow Settings Persistence
# ============================================================
add_shogi_test(tst_josekiwindow tst_josekiwindow.cpp)
target_link_libraries(tst_josekiwindow PRIVATE shogiboardq_static)

# ============================================================
# Unit 10: Position Edit → Game Start Flow
# ============================================================
add_shogi_test(tst_positionedit_gamestart tst_positionedit_gamestart.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_positionedit_gamestart PRIVATE shogiboardq_static)

# ============================================================
# Unit 10b: Preset Game Start → Cleanup Flow
# ============================================================
add_shogi_test(tst_preset_gamestart_cleanup tst_preset_gamestart_cleanup.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_preset_gamestart_cleanup PRIVATE shogiboardq_static)

# ============================================================
# Unit 11: Integration / Stress Tests
# ============================================================
add_shogi_test(tst_integration tst_integration.cpp)
target_link_libraries(tst_integration PRIVATE shogiboardq_static)

# ============================================================
# Unit 13: USI Protocol Handler
# ============================================================
add_shogi_test(tst_usiprotocolhandler tst_usiprotocolhandler.cpp)
target_link_libraries(tst_usiprotocolhandler PRIVATE shogiboardq_static)

add_executable(mock_usi_match mock_usi_match.cpp)
target_link_libraries(mock_usi_match PRIVATE Qt6::Core)
add_dependencies(tst_usiprotocolhandler mock_usi_match)
add_shogi_test(tst_usigotime
    tst_usigotime.cpp
    ${SRC}/engine/usigotime.cpp
)

add_shogi_test(tst_usimatchhandler tst_usimatchhandler.cpp)
target_link_libraries(tst_usimatchhandler PRIVATE shogiboardq_static)
add_dependencies(tst_usimatchhandler mock_usi_match)

# ============================================================
# Unit 12: UI Display Consistency (Board / Record / Branch Tree)
# ============================================================

add_shogi_test(tst_ui_display_consistency tst_ui_display_consistency.cpp)
target_link_libraries(tst_ui_display_consistency PRIVATE shogiboardq_static)

add_shogi_test(tst_branchtree_editing tst_branchtree_editing.cpp)
target_link_libraries(tst_branchtree_editing PRIVATE shogiboardq_static)

add_shogi_test(tst_undo_flow tst_undo_flow.cpp)
target_link_libraries(tst_undo_flow PRIVATE shogiboardq_static)
qt_add_resources(tst_undo_flow undo_test_icons
    PREFIX "/images/actions"
    BASE "${CMAKE_SOURCE_DIR}/resources/images/actions"
    FILES
        ${CMAKE_SOURCE_DIR}/resources/images/actions/actionEditBookmark.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/actionToggleTimeColumn.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/actionToggleBookmarkColumn.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/actionToggleCommentColumn.svg
)

# ============================================================
# Unit 14: AnalysisFlowController
# ============================================================
add_shogi_test(tst_analysisflow tst_analysisflow.cpp)
target_link_libraries(tst_analysisflow PRIVATE shogiboardq_static)
set_target_properties(tst_analysisflow PROPERTIES
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${SRC}/dialogs"
)

# ============================================================
# Unit 15: Game Start Flow (GameStartCoordinator)
# ============================================================
add_shogi_test(tst_game_start_flow tst_game_start_flow.cpp)
target_link_libraries(tst_game_start_flow PRIVATE shogiboardq_static)

add_shogi_test(tst_startgamedialog
    tst_startgamedialog.cpp
    ${SRC}/dialogs/startgamedialog.cpp
    ${SRC}/dialogs/startgamedialog.ui
    ${SRC}/game/timecontrolvalidator.cpp
    ${SRC}/dialogs/changeenginesettingsdialog.cpp
    ${SRC}/dialogs/josekiplayoptionsdialog.cpp
    ${SRC}/dialogs/changeenginesettingsdialog.ui
    ${SRC}/dialogs/enginesettingsoptionhandler.cpp
    ${SRC}/dialogs/enginesettingschangesbar.cpp
    ${SRC}/dialogs/engineoptionrow.cpp
    ${SRC}/dialogs/enginerecommendationpanel.cpp
    ${SRC}/dialogs/engineoptiondescriptions.cpp
    ${SRC}/engine/engineresourceadvisor.cpp
    ${SRC}/engine/engineresourcepolicy.cpp
    ${SRC}/engine/engineresourcetext.cpp
    ${SRC}/widgets/elidelabel.cpp
    ${SRC}/widgets/flowlayout.cpp
    ${SRC}/common/systemspec.cpp
    ${SRC}/widgets/engineselector.cpp
    ${SRC}/style/plaintooltip.cpp
    ${SRC}/dialogs/playersetupwidget.cpp
    ${SRC}/widgets/settingsformbinding.cpp
    ${SRC}/widgets/timecontroleditor.cpp
    ${SRC}/widgets/timecontrolpanel.cpp
    ${SRC}/widgets/collapsiblegroupbox.cpp
    ${SRC}/widgets/longlongspinbox.cpp
    ${SRC}/widgets/appdialog.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/common/executabledirectory.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/services/builtinengines.cpp
    ${SRC}/services/engineselectionsettings.cpp
    ${SRC}/services/registeredengines.cpp
    ${SRC}/services/engineprofilestore.cpp
    ${SRC}/services/gamesettings.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)
set_target_properties(tst_startgamedialog PROPERTIES
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${SRC}/dialogs"
)

add_shogi_test(tst_engineselector
    tst_engineselector.cpp
    ${SRC}/widgets/engineselector.cpp
    ${SRC}/style/plaintooltip.cpp
    ${SRC}/common/logcategories.cpp
    ${SETTINGS_SOURCES}
)

add_shogi_test(tst_engineprofilestore
    tst_engineprofilestore.cpp
    ${SRC}/dialogs/changeenginesettingsdialog.cpp
    ${SRC}/dialogs/changeenginesettingsdialog.ui
    ${SRC}/dialogs/enginesettingsoptionhandler.cpp
    ${SRC}/dialogs/enginesettingschangesbar.cpp
    ${SRC}/dialogs/engineoptionrow.cpp
    ${SRC}/dialogs/enginerecommendationpanel.cpp
    ${SRC}/dialogs/engineoptiondescriptions.cpp
    ${SRC}/engine/engineresourceadvisor.cpp
    ${SRC}/engine/engineresourcepolicy.cpp
    ${SRC}/engine/engineresourcetext.cpp
    ${SRC}/widgets/elidelabel.cpp
    ${SRC}/widgets/flowlayout.cpp
    ${SRC}/common/systemspec.cpp
    ${SRC}/widgets/collapsiblegroupbox.cpp
    ${SRC}/widgets/longlongspinbox.cpp
    ${SRC}/widgets/appdialog.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/style/plaintooltip.cpp
    ${SRC}/common/executabledirectory.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/services/builtinengines.cpp
    ${SRC}/services/engineselectionsettings.cpp
    ${SRC}/services/registeredengines.cpp
    ${SRC}/services/engineprofilestore.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)
set_target_properties(tst_engineprofilestore PROPERTIES
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${SRC}/dialogs"
)

# PC スペック検出・おすすめエンジン設定提案・上限超過警告
add_shogi_test(tst_engine_resource_advisor tst_engine_resource_advisor.cpp)
target_link_libraries(tst_engine_resource_advisor PRIVATE shogiboardq_static)

# ============================================================
# Unit 18: 終局の判定・記録・知らせ（MatchCoordinator）
# ============================================================
add_shogi_test(tst_match_end tst_match_end.cpp)
target_link_libraries(tst_match_end PRIVATE shogiboardq_static)

# 千日手・連続王手の千日手の判定（SennichiteDetector）
add_shogi_test(tst_sennichite_detector
    tst_sennichite_detector.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/game/sennichitedetector.cpp
)

# ============================================================
# Unit 19: 対局開始の設定と、選んだ手順からの開始（GameStartOptionsBuilder・MatchCoordinator）
# ============================================================
add_shogi_test(tst_game_start_options tst_game_start_options.cpp)
add_dependencies(tst_game_start_options mock_usi_match)
target_link_libraries(tst_game_start_options PRIVATE shogiboardq_static)

# ============================================================
# EngineMoveValidator テストスイート
# ============================================================

# Unit: Bitboard81
add_shogi_test(tst_fmvbitboard81
    tst_fmvbitboard81.cpp
    ${SRC}/core/fmvbitboard81.cpp
)

# Unit: Attacks (独立した盤面走査との照合)
add_shogi_test(tst_fmvattacks
    tst_fmvattacks.cpp
    ${SRC}/core/fmvattacks.cpp
    ${SRC}/core/fmvbitboard81.cpp
    ${SRC}/core/fmvposition.cpp
)

# Unit: Converter
add_shogi_test(tst_fmvconverter
    tst_fmvconverter.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/fmvbitboard81.cpp
    ${SRC}/core/fmvconverter.cpp
    ${SRC}/core/fmvposition.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/core/enginemovevalidator.cpp
    ${SRC}/core/fmvattacks.cpp
    ${SRC}/core/fmvlegalcore.cpp
    ${SRC}/core/fmvmovegeneration.cpp
)

# Unit: Position (do/undo)
add_shogi_test(tst_fmvposition
    tst_fmvposition.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/fmvbitboard81.cpp
    ${SRC}/core/fmvconverter.cpp
    ${SRC}/core/fmvposition.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/core/enginemovevalidator.cpp
    ${SRC}/core/fmvattacks.cpp
    ${SRC}/core/fmvlegalcore.cpp
    ${SRC}/core/fmvmovegeneration.cpp
)

# Unit: LegalCore
add_shogi_test(tst_fmvlegalcore
    tst_fmvlegalcore.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# Unit: EngineMoveValidator（盤を受け取る省略形）
add_shogi_test(tst_enginemovevalidator_board
    tst_enginemovevalidator_board.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# Unit: EngineMoveValidator context (Context API)
add_shogi_test(tst_enginemovevalidator_context
    tst_enginemovevalidator_context.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# Perft tests
add_shogi_test(tst_fmv_perft
    tst_fmv_perft.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# Crosscheck: EngineMoveValidator (既知値との比較)
add_shogi_test(tst_enginemovevalidator_crosscheck
    tst_enginemovevalidator_crosscheck.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)

# ============================================================
# Unit: ParseCommon (棋譜共通ユーティリティ)
# ============================================================
add_shogi_test(tst_parsecommon tst_parsecommon.cpp)
target_link_libraries(tst_parsecommon PRIVATE shogiboardq_static)

# ============================================================
# Unit 16: Layer Dependency Verification (レイヤ間依存方向の検証)
# ============================================================
add_shogi_test(tst_layer_dependencies
    tst_layer_dependencies.cpp
)
target_compile_definitions(tst_layer_dependencies PRIVATE
    SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# ============================================================
# Unit 17: Structural KPI (コード品質指標の自動検証)
# ============================================================
add_shogi_test(tst_structural_kpi
    tst_structural_kpi.cpp
)
target_compile_definitions(tst_structural_kpi PRIVATE
    SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# ============================================================
# Unit 20: CSA Protocol (CsaClient / CsaMoveConverter / SfenCsaPositionConverter)
# ============================================================
add_shogi_test(tst_csaprotocol tst_csaprotocol.cpp)
target_link_libraries(tst_csaprotocol PRIVATE shogiboardq_static)

target_compile_definitions(tst_csaprotocol PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# ============================================================
# Unit 21: Settings Roundtrip (全ドメイン設定の保存→復元)
# ============================================================
add_shogi_test(tst_settings_roundtrip
    tst_settings_roundtrip.cpp
    ${SRC}/common/logcategories.cpp
    ${SETTINGS_SOURCES}
    ${SRC}/models/uisettingsmigrator.cpp
)

add_shogi_test(tst_settings_reset
    tst_settings_reset.cpp
    ${SRC}/ui/controllers/settingsresetcontroller.cpp
    ${SRC}/ui/presenters/notificationpresenter.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)
set_tests_properties(tst_settings_reset PROPERTIES TIMEOUT 20)

# ============================================================
# Unit 23: App Game Session (実サービスによる対局操作フロー)
# ============================================================
add_shogi_test(tst_app_game_session
    tst_app_game_session.cpp
)
target_link_libraries(tst_app_game_session PRIVATE shogiboardq_static)

# ============================================================
# Unit 24: App Kifu Load (棋譜ロードフロー構造契約)
# ============================================================
add_shogi_test(tst_app_kifu_load tst_app_kifu_load.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_app_kifu_load PRIVATE shogiboardq_static)

# ============================================================
# Unit 25: App Capabilities & UI State Policy (AppCapabilities / UiStatePolicyManager)
# ============================================================
add_shogi_test(tst_app_capabilities tst_app_capabilities.cpp)
target_link_libraries(tst_app_capabilities PRIVATE shogiboardq_static)

# メニューの項目のアイコンを読むので、リソースも入れる
add_shogi_test(tst_app_ui_state_policy tst_app_ui_state_policy.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_app_ui_state_policy PRIVATE shogiboardq_static)
set_target_properties(tst_app_ui_state_policy PROPERTIES
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${SRC}/app;${SRC}/dialogs"
)

# ============================================================
# Unit 26: App Branch Navigation (BranchNavigationWiring の配線を実物の部品で確かめる)
# ============================================================
add_shogi_test(tst_app_branch_navigation tst_app_branch_navigation.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_app_branch_navigation PRIVATE shogiboardq_static)

# ============================================================
# Unit 27: Wiring Contracts (MatchCoordinatorWiring の配線契約テスト。シグナルが受け手へ届く順)
# ============================================================
add_shogi_test(tst_wiring_contracts tst_wiring_contracts.cpp)
target_link_libraries(tst_wiring_contracts PRIVATE shogiboardq_static)

# ============================================================
# Unit 28: MatchCoordinator & LiveMatchDriver (対局進行コーディネータ主要フロー)
# ============================================================
add_shogi_test(tst_livematchdriver tst_livematchdriver.cpp)
target_link_libraries(tst_livematchdriver PRIVATE shogiboardq_static)

add_shogi_test(tst_matchcoordinator tst_matchcoordinator.cpp)
target_link_libraries(tst_matchcoordinator PRIVATE shogiboardq_static)
add_dependencies(tst_matchcoordinator mock_usi_match)

# ============================================================
# Unit 29: GameStrategy (対局モード別Strategy群テスト)
# ============================================================
add_shogi_test(tst_gamestrategy tst_gamestrategy.cpp)
target_link_libraries(tst_gamestrategy PRIVATE shogiboardq_static)

# ============================================================
# Unit 30: App Error Handling (異常系・防御パターン構造契約テスト)
# ============================================================
add_shogi_test(tst_app_error_handling
    tst_app_error_handling.cpp
)
target_link_libraries(tst_app_error_handling PRIVATE sbq_network)
target_compile_definitions(tst_app_error_handling PRIVATE
    SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# ============================================================
# Unit 31: CsaGameUiController（司令塔のシグナルの届け先・動作状態の切り替え）
# ============================================================
add_shogi_test(tst_csagameuicontroller
    tst_csagameuicontroller.cpp
)
target_link_libraries(tst_csagameuicontroller PRIVATE shogiboardq_static)

# ============================================================
# Unit 31b: CsaGameCoordinator 指し手進行・棋譜行（偽 CSA サーバー）
# ============================================================
add_shogi_test(tst_csagamecoordinator
    tst_csagamecoordinator.cpp
)
target_link_libraries(tst_csagamecoordinator PRIVATE shogiboardq_static)

# ============================================================
# Unit 32: AnalysisTabWiring 配線契約テスト（ソース解析型）
# ============================================================
add_shogi_test(tst_wiring_analysistab tst_wiring_analysistab.cpp)
target_link_libraries(tst_wiring_analysistab PRIVATE shogiboardq_static)

# ============================================================
# Unit 35: Lifecycle Scenario (全フェーズ構造的シナリオテスト)
# ============================================================
add_shogi_test(tst_lifecycle_scenario
    tst_lifecycle_scenario.cpp
)
target_link_libraries(tst_lifecycle_scenario PRIVATE shogiboardq_static)
target_sources(tst_lifecycle_scenario PRIVATE ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)

# ============================================================
# Unit 37: Lifecycle Runtime (OperationPolicy の Deps 未設定時の既定値)
# ============================================================
add_shogi_test(tst_lifecycle_runtime tst_lifecycle_runtime.cpp)
target_link_libraries(tst_lifecycle_runtime PRIVATE shogiboardq_static)

# ============================================================
# Unit: JosekiRepository + JosekiPresenter テスト
# ============================================================
add_shogi_test(tst_joseki_book tst_joseki_book.cpp)
target_link_libraries(tst_joseki_book PRIVATE shogiboardq_static)
target_compile_definitions(tst_joseki_book PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_shogi_test(tst_joseki_move_picker tst_joseki_move_picker.cpp)
target_link_libraries(tst_joseki_move_picker PRIVATE shogiboardq_static)
add_shogi_test(tst_joseki_registration tst_joseki_registration.cpp)
target_link_libraries(tst_joseki_registration PRIVATE shogiboardq_static)
add_shogi_test(tst_joseki_import tst_joseki_import.cpp)
target_link_libraries(tst_joseki_import PRIVATE shogiboardq_static)
add_shogi_test(tst_joseki_lines tst_joseki_lines.cpp)
target_link_libraries(tst_joseki_lines PRIVATE shogiboardq_static)
add_shogi_test(tst_joseki_tree tst_joseki_tree.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_joseki_tree PRIVATE shogiboardq_static)

# ============================================================
# Unit: TsumeshogiPositionGenerator + MateSearchPosition テスト
# ============================================================
add_shogi_test(tst_tsumeshogi_generator
    tst_tsumeshogi_generator.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/tsume/solver/tsumepositionops.cpp
    ${SRC}/tsume/gen/tsumeshogipositiongenerator.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/common/errorbus.cpp
    ${EMV_SOURCES}
)
target_link_libraries(tst_tsumeshogi_generator PRIVATE hayanagi_tsume)

# 詰将棋局面生成のファイル保存に付けるコメントヘッダ（バージョン・生成日時・生成設定）
add_shogi_test(tst_tsumeshogi_export_header
    tst_tsumeshogi_export_header.cpp
    ${SRC}/tsume/gen/tsumecollectionwriter.cpp
    ${SRC}/tsume/gen/tsumeshogiexportheaderbuilder.cpp
)
target_link_libraries(tst_tsumeshogi_export_header PRIVATE hayanagi_tsume)

# ============================================================
# Unit: 棋譜解析の1局面の結果（PlyAnalysisCollector・KifuAnalysisRowPresenter）テスト
# ============================================================
add_shogi_test(tst_analysis_results tst_analysis_results.cpp)
target_link_libraries(tst_analysis_results PRIVATE shogiboardq_static)

# ============================================================
# Unit: 棋譜解析の結果ドック（まとめ・絞り込み・選んだ手の説明・列幅の引き継ぎ）テスト
# ============================================================
add_shogi_test(tst_kifu_analysis_panel tst_kifu_analysis_panel.cpp)
target_link_libraries(tst_kifu_analysis_panel PRIVATE shogiboardq_static)

# ============================================================
# Unit: 検討する局面（KifuNavigationState::currentUsiPosition）テスト
# ============================================================
add_shogi_test(tst_consideration_position tst_consideration_position.cpp)
target_link_libraries(tst_consideration_position PRIVATE shogiboardq_static)

# ============================================================
# Unit: 詰み探索フロー統合テスト
# ============================================================
add_shogi_test(tst_tsume_search
    tst_tsume_search.cpp
    ${SRC}/common/logcategories.cpp
)

# ============================================================
# Unit: 画像のコピー・保存（ImageExportController）テスト
# ============================================================
add_shogi_test(tst_image_export tst_image_export.cpp)
target_link_libraries(tst_image_export PRIVATE shogiboardq_static)

# ============================================================
# Unit: SfenCollectionDialog テスト
# ============================================================
add_shogi_test(tst_sfen_collection tst_sfen_collection.cpp)
target_link_libraries(tst_sfen_collection PRIVATE shogiboardq_static)
target_include_directories(tst_sfen_collection PRIVATE ${SRC}/automation)
target_link_libraries(tst_sfen_collection PRIVATE hayanagi_tsume)

# ============================================================
# Unit: DockRegistry・DockLayoutManager テスト
# ============================================================
add_shogi_test(tst_dock_layout
    tst_dock_layout.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/ui/docks/docklayoutmanager.cpp
    ${SRC}/ui/docks/dockregistry.cpp
    ${SRC}/ui/presenters/notificationpresenter.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/style/apptheme.cpp
    ${SETTINGS_SOURCES}
)

# ============================================================
# Unit: 駒画像・駒種類の切り替えと保存のテスト
# ============================================================
add_shogi_test(tst_piece_images
    tst_piece_images.cpp
    ${SRC}/style/pieceimageprovider.cpp
    ${SRC}/style/boardappearance.cpp
    ${SRC}/style/appearancesettings.cpp
    ${SRC}/style/piecestylecatalog.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../resources/shogiboardq.qrc
)

# ============================================================
# Unit: MenuWindow テスト
# ============================================================
add_shogi_test(tst_menu_window
    tst_menu_window.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/widgets/menuwindow.cpp
    ${SRC}/widgets/menubuttonwidget.cpp
    ${SRC}/style/plaintooltip.cpp
    ${SRC}/widgets/flowlayout.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/style/apptheme.cpp
    ${SETTINGS_SOURCES}
)

# ============================================================
# Unit: LanguageController テスト
# ============================================================
add_shogi_test(tst_language_controller
    tst_language_controller.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/ui/controllers/languagecontroller.cpp
    ${SRC}/ui/presenters/notificationpresenter.cpp
    ${SRC}/common/errorbus.cpp
    ${SETTINGS_SOURCES}
)

# ============================================================
# Unit: JishogiCalculator テスト
# ============================================================
add_shogi_test(tst_jishogi_calculator
    tst_jishogi_calculator.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/core/jishogicalculator.cpp
)

add_shogi_test(tst_jishogi_score_dialog
    tst_jishogi_score_dialog.cpp
    ${SRC}/dialogs/jishogiscoredialog.cpp
    ${SRC}/core/jishogicalculator.cpp
    ${SRC}/widgets/appdialog.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/style/applicationfonts.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)
# 局面から点数と王手を求める JishogiScoreDialog::showFor の依存（合法手生成）
target_link_libraries(tst_jishogi_score_dialog PRIVATE shogiboardq_static)
target_compile_definitions(tst_jishogi_score_dialog PRIVATE
    TRANSLATION_DIR="${CMAKE_BINARY_DIR}"
)
add_dependencies(tst_jishogi_score_dialog translations)

# ============================================================
# Unit: EngineRegistrationHandler テスト
# ============================================================
add_executable(engineregistration_test_engine
    engineregistration_test_engine.cpp
)
target_link_libraries(engineregistration_test_engine PRIVATE Qt6::Core)

add_shogi_test(tst_engineregistrationhandler
    tst_engineregistrationhandler.cpp
)
target_link_libraries(tst_engineregistrationhandler PRIVATE shogiboardq_static)
target_compile_definitions(tst_engineregistrationhandler PRIVATE
    SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# ============================================================
# Unit: 翻訳ファイル品質テスト
# ============================================================
add_shogi_test(tst_translation_files
    tst_translation_files.cpp
)
target_compile_definitions(tst_translation_files PRIVATE
    SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# ============================================================
# Unit: PieceSoundProcessor（駒音の音質加工）テスト
# ============================================================
add_shogi_test(tst_piece_sound_processor
    tst_piece_sound_processor.cpp
    ${SRC}/audio/piecesoundprocessor.cpp
)

add_shogi_test(tst_byoyomi_sound tst_byoyomi_sound.cpp)
target_link_libraries(tst_byoyomi_sound PRIVATE shogiboardq_static)

# 終局後の棋譜閲覧における手番ラベル・背景色の連動を実際のビューで検証する
add_shogi_test(tst_board_turn_display tst_board_turn_display.cpp)
target_link_libraries(tst_board_turn_display PRIVATE shogiboardq_static)

# Benchmark: EngineMoveValidator compat vs Context (not a ctest target)
add_executable(bench_movevalidator
    bench_movevalidator.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${EMV_SOURCES}
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
)
target_include_directories(bench_movevalidator PRIVATE ${TEST_INCLUDES})
target_link_libraries(bench_movevalidator PRIVATE ${TEST_LIBS} position_test)
# 最適化して測る。MSVC の Debug は /RTC1 と /O2 を同時に指定できないので、MSVC はビルド型の最適化に任せる
if(NOT MSVC)
    target_compile_options(bench_movevalidator PRIVATE -O2)
endif()

# Hayanagiの詰将棋探索・局面集・非同期対局フロー
add_executable(mock_tsume_engine mock_tsume_engine.cpp)
target_link_libraries(mock_tsume_engine PRIVATE hayanagi_tsume)
# 詰み探索エンジンの接続は UsiEngineSession と USI のプロトコル処理を使うので、アプリの静的ライブラリにリンクする
add_shogi_test(tst_tsume_play tst_tsume_play.cpp)
target_link_libraries(tst_tsume_play PRIVATE shogiboardq_static hayanagi_tsume Qt6::Sql)
target_compile_definitions(tst_tsume_play PRIVATE HAYANAGI_EXECUTABLE="$<TARGET_FILE:hayanagi>" MOCK_MATE_EXECUTABLE="$<TARGET_FILE:mock_tsume_engine>")
add_dependencies(tst_tsume_play hayanagi mock_tsume_engine)

# 詰将棋対局の内蔵の判定（証明数探索と、手数つきの探索との組み合わせ）
add_shogi_test(tst_tsume_defense_search tst_tsume_defense_search.cpp)
target_link_libraries(tst_tsume_defense_search PRIVATE shogiboardq_static hayanagi_tsume Qt6::Sql)

# 詰将棋の開始局面の内蔵の判定（証明数探索の最短の手数と手順、反復深化の探索との組み合わせ）
add_shogi_test(tst_tsume_solution_search tst_tsume_solution_search.cpp)
target_link_libraries(tst_tsume_solution_search PRIVATE shogiboardq_static hayanagi_tsume Qt6::Sql)

# 詰将棋対局の手順の再生と、玉方の別の応手（変化）の確認
add_shogi_test(tst_tsume_line_replay tst_tsume_line_replay.cpp)
target_link_libraries(tst_tsume_line_replay PRIVATE shogiboardq_static hayanagi_tsume Qt6::Sql)
target_compile_definitions(tst_tsume_line_replay PRIVATE MOCK_MATE_EXECUTABLE="$<TARGET_FILE:mock_tsume_engine>")
add_dependencies(tst_tsume_line_replay mock_tsume_engine)

# 詰将棋対局の「この駒の働きを調べる」（開始局面の駒1枚を除いた局面と、正解手順に沿って比べる）
add_shogi_test(tst_tsume_piece_role tst_tsume_piece_role.cpp)
target_link_libraries(tst_tsume_piece_role PRIVATE shogiboardq_static hayanagi_tsume Qt6::Sql)

# 生成時の唯一解検査と、通常・停止・エラー経路の採択条件
# MateOracle はスタブの接続でつなぐ。ソースの隣の本物のヘッダーを拾わないよう、写しを作ってから組み込む
configure_file(${SRC}/engine/mateoracle.cpp ${CMAKE_CURRENT_BINARY_DIR}/tsumeshogi_stubbed/mateoracle.cpp COPYONLY)
add_shogi_test(tst_tsumeshogi_verification
    tst_tsumeshogi_verification.cpp
    tsumeshogi_stubs/usienginesession.h
    ${SRC}/tsume/solver/tsumematecache.cpp
    ${SRC}/tsume/solver/tsumepositionops.cpp
    ${SRC}/tsume/solver/tsumeprooftable.cpp
    ${SRC}/tsume/solver/tsumeproofnumbersearch.cpp
    ${SRC}/tsume/solver/tsumeimmunefilter.cpp
    ${SRC}/tsume/solver/tsumelocalsolver.cpp
    ${SRC}/tsume/solver/tsumemateengineclient.cpp
    ${SRC}/tsume/solver/tsumeshogiverifier.cpp
    ${SRC}/tsume/solver/tsumeverificationjob.cpp
    ${SRC}/tsume/solver/tsumecertificationpipeline.cpp
    ${SRC}/tsume/solver/tsumecertificationserializer.cpp
    ${SRC}/tsume/solver/asyncmatebackend.cpp
    ${SRC}/tsume/gen/tsumeshogigenerator.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/tsumeshogi_stubbed/mateoracle.cpp
    ${SRC}/engine/mateoracle.h
    ${SRC}/engine/matequeryloop.cpp
    ${SRC}/tsume/gen/tsumeshogipositiongenerator.cpp
    ${SRC}/services/builtinengines.cpp
    ${SRC}/services/engineprofilestore.cpp
    ${SRC}/services/registeredengines.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
    ${SRC}/common/executabledirectory.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${EMV_SOURCES}
)
target_include_directories(tst_tsumeshogi_verification BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tsumeshogi_stubs)
target_link_libraries(tst_tsumeshogi_verification PRIVATE hayanagi_tsume)

# 生成時の事前選別（内蔵探索による候補の絞り込み）
add_shogi_test(tst_tsumeshogi_screener
    tst_tsumeshogi_screener.cpp
    ${SRC}/tsume/solver/tsumepositionops.cpp
    ${SRC}/tsume/solver/tsumeprooftable.cpp
    ${SRC}/tsume/solver/tsumeproofnumbersearch.cpp
    ${SRC}/tsume/solver/tsumeimmunefilter.cpp
    ${SRC}/tsume/solver/tsumelocalsolver.cpp
    ${SRC}/tsume/gen/tsumeshogipositiongenerator.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${EMV_SOURCES}
)
target_link_libraries(tst_tsumeshogi_screener PRIVATE hayanagi_tsume)

# 生成の採択率を実エンジンで測る再現ハーネス（ctest 対象外。--engine で詰将棋エンジンを指定して実行）
add_executable(tsumeshogi_generation_harness
    tsumeshogi_generation_harness.cpp
    ${SRC}/tsume/solver/tsumematecache.cpp
    ${SRC}/tsume/solver/tsumepositionops.cpp
    ${SRC}/tsume/solver/tsumeprooftable.cpp
    ${SRC}/tsume/solver/tsumeproofnumbersearch.cpp
    ${SRC}/tsume/solver/tsumeimmunefilter.cpp
    ${SRC}/tsume/solver/tsumelocalsolver.cpp
    ${SRC}/tsume/solver/tsumeshogiverifier.cpp
    ${SRC}/tsume/gen/tsumeshogipositiongenerator.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogimove.cpp
    ${SRC}/core/terminaltype.cpp
    ${EMV_SOURCES}
)
target_include_directories(tsumeshogi_generation_harness PRIVATE ${TEST_INCLUDES})
target_link_libraries(tsumeshogi_generation_harness PRIVATE ${TEST_LIBS} hayanagi_tsume position_test)
set_target_properties(tsumeshogi_generation_harness PROPERTIES AUTOMOC ON)

# 問題集の不要駒除去・全1枚除去の再検査（実エンジン指定。ctest 対象外）
add_executable(tsumeshogi_collection_auditor tsumeshogi_collection_auditor.cpp)
target_link_libraries(tsumeshogi_collection_auditor PRIVATE shogiboardq_static)

# 類似作を除外した問題集の補充候補（ctest 対象外。出力には別途監査が必要）
add_executable(tsumeshogi_diversity_sampler tsumeshogi_diversity_sampler.cpp)
target_link_libraries(tsumeshogi_diversity_sampler PRIVATE shogiboardq_static)

# 漢字・仮名の実描画フォントと、等幅表示の地域別字形
add_shogi_test(tst_applicationfonts
    tst_applicationfonts.cpp
    ${SRC}/style/applicationfonts.cpp
)

add_shogi_test(tst_fontsettingsdialog tst_fontsettingsdialog.cpp)
target_link_libraries(tst_fontsettingsdialog PRIVATE shogiboardq_static)

add_shogi_test(tst_dialog_appearance tst_dialog_appearance.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_dialog_appearance PROPERTIES AUTORCC ON)
target_link_libraries(tst_dialog_appearance PRIVATE shogiboardq_static)
target_compile_definitions(tst_dialog_appearance PRIVATE TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}")

# ============================================================
# 自動化・CLI・MCP（src/automation, src/cli, mcp/）
# 共通静的ライブラリ shogiboardq_static をリンクする
# ============================================================
add_shogi_test(tst_automation_dispatcher tst_automation_dispatcher.cpp)
target_link_libraries(tst_automation_dispatcher PRIVATE shogiboardq_static)

# 入玉宣言の判定（人間・エンジン共通の24点法・27点法）
add_shogi_test(tst_nyugyoku_judgement tst_nyugyoku_judgement.cpp)
target_link_libraries(tst_nyugyoku_judgement PRIVATE shogiboardq_static)

# info 行の解析（UsiInfoParser）と、読み筋の値と表記（PvText・KifuPresentation::pv）
add_shogi_test(tst_usilineparser tst_usilineparser.cpp)
target_link_libraries(tst_usilineparser PRIVATE shogiboardq_static)
add_shogi_test(tst_pvtext tst_pvtext.cpp)
target_link_libraries(tst_pvtext PRIVATE shogiboardq_static)

add_shogi_test(tst_sfen_validator tst_sfen_validator.cpp)
target_link_libraries(tst_sfen_validator PRIVATE shogiboardq_static)

add_shogi_test(tst_game_info_pane tst_game_info_pane.cpp)
target_link_libraries(tst_game_info_pane PRIVATE shogiboardq_static)
# 編集ボタンはアイコンだけを表示する（アイコンが無いと操作名の文字が出て幅が変わる）
qt_add_resources(tst_game_info_pane game_info_edit_icons
    PREFIX "/images/actions"
    BASE "${CMAKE_SOURCE_DIR}/resources/images/actions"
    FILES
        ${CMAKE_SOURCE_DIR}/resources/images/actions/editUndo.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/editRedo.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/editCut.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/editCopy.svg
        ${CMAKE_SOURCE_DIR}/resources/images/actions/editPaste.svg
)

add_shogi_test(tst_kifu_conversion_service tst_kifu_conversion_service.cpp)
target_link_libraries(tst_kifu_conversion_service PRIVATE shogiboardq_static)

add_shogi_test(tst_kifu_format_compliance tst_kifu_format_compliance.cpp)
target_link_libraries(tst_kifu_format_compliance PRIVATE shogiboardq_static)

add_shogi_test(tst_board_image_renderer
    tst_board_image_renderer.cpp
    ${SRC}/cli/boardimagerenderer.cpp
    ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc
)
target_link_libraries(tst_board_image_renderer PRIVATE shogiboardq_static)
target_include_directories(tst_board_image_renderer PRIVATE ${SRC}/cli)

# `go mate <ms>` に答える最小 USI エンジン（生成・余詰検査・詰み探索の結合テスト用）
add_executable(mock_mate_engine mock_mate_engine.cpp)
target_link_libraries(mock_mate_engine PRIVATE hayanagi_tsume)

# MCP サーバーの結合テスト（mcp SDK のクライアントで stdio サーバーを起動してツールを呼ぶ）。
# Python3 と mcp 2.x・pytest が使えるときだけ登録する。
if(Python3_Interpreter_FOUND)
    add_test(NAME tst_tsume_diversity_python
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_tsume_diversity.py)
    set_tests_properties(tst_tsume_diversity_python PROPERTIES TIMEOUT 60
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    # 長手数の問題集の段階生成の計画（系統の上限・次の段を始める条件・行き止まりでの種の切り替え）
    add_test(NAME tst_tsume_generation_plan_python
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_tsume_generation_plan.py)
    set_tests_properties(tst_tsume_generation_plan_python PROPERTIES TIMEOUT 120
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    add_test(NAME tst_tsume_collection_audit_python
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_audit_tsume_collections.py)
    set_tests_properties(tst_tsume_collection_audit_python PROPERTIES TIMEOUT 60
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import importlib.metadata as m, mcp, pytest; assert int(m.version('mcp').split('.')[0]) >= 2"
        RESULT_VARIABLE _mcp_python_missing
        OUTPUT_QUIET ERROR_QUIET
    )
    if(_mcp_python_missing EQUAL 0)
        add_test(NAME tst_mcp_python
            COMMAND ${Python3_EXECUTABLE} -m pytest -q -p no:cacheprovider ${CMAKE_SOURCE_DIR}/mcp/tests
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/mcp
        )
        set_tests_properties(tst_mcp_python PROPERTIES
            ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;${SHOGI_TEST_OFFSCREEN_ENV};SHOGIBOARDQ_CLI=$<TARGET_FILE:shogiboardq-cli>;SHOGIBOARDQ_EXECUTABLE=$<TARGET_FILE:ShogiBoardQ>;SHOGIBOARDQ_TEST_USI_ENGINE=$<TARGET_FILE:hayanagi>;SHOGIBOARDQ_TEST_MATE_ENGINE=$<TARGET_FILE:mock_mate_engine>"
            TIMEOUT 600
        )
    else()
        message(STATUS "mcp 2.x/pytest not found for ${Python3_EXECUTABLE}; tst_mcp_python is not registered")
    endif()
endif()

# 非同期読み込み、USIライフサイクル・対局応答、内蔵探索の並列数を実装で検証する。
add_shogi_test(tst_background_tasks tst_background_tasks.cpp)
target_link_libraries(tst_background_tasks PRIVATE shogiboardq_static)
target_compile_definitions(tst_background_tasks PRIVATE MOCK_USI_EXECUTABLE="$<TARGET_FILE:mock_usi_match>")
add_dependencies(tst_background_tasks mock_usi_match)

# 繰り返し操作中の不要オブジェクトの蓄積を、ウィンドウの破棄前に検証する。
add_shogi_test(tst_memory_lifecycle tst_memory_lifecycle.cpp)
target_link_libraries(tst_memory_lifecycle PRIVATE shogiboardq_static)

# 評価値グラフ: 自動範囲・詰み・画像表示・設定保存
add_shogi_test(tst_evaluationchart
    tst_evaluationchart.cpp
    ${SRC}/widgets/evaluationchartwidget.cpp
    ${SRC}/widgets/stepbuttons.cpp
    ${SRC}/models/evaluationseries.cpp
    ${SRC}/models/scoretext.cpp
    ${SRC}/widgets/evaluationchartview.cpp
    ${SRC}/widgets/evaluationchartrange.cpp
    ${SRC}/dialogs/evaluationchartsettingsdialog.cpp
    ${SRC}/core/usiscore.cpp
    ${SRC}/widgets/appdialog.cpp
    ${SRC}/widgets/dialogfontscale.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/widgets/dialogutils.cpp
    ${SRC}/widgets/wrappedlabel.cpp
    ${SRC}/widgets/appnotice.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/services/analysissettings.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)

# CSA通信ログの閲覧・コマンド操作
add_shogi_test(tst_csalogpanel
    tst_csalogpanel.cpp
    ${SRC}/widgets/csalogpanel.cpp
    ${SRC}/widgets/logpanel.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/style/applicationfonts.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)

# USI通信ログの閲覧・コマンド操作
add_shogi_test(tst_usilogpanel
    tst_usilogpanel.cpp
    ${SRC}/widgets/usilogpanel.cpp
    ${SRC}/widgets/logpanel.cpp
    ${SRC}/widgets/fontsizecontrol.cpp
    ${SRC}/widgets/panelbutton.cpp
    ${SRC}/widgets/fontsizehelper.cpp
    ${SRC}/style/apptheme.cpp
    ${SRC}/widgets/elidelabel.cpp
    ${SRC}/style/plaintooltip.cpp
    ${SRC}/models/enginestatusmodel.cpp
    ${SRC}/style/applicationfonts.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/services/analysissettings.cpp
    ${SRC}/services/settingscommon.cpp
    ${SRC}/services/settingsstore.cpp
    ${SRC}/services/settingsnotifier.cpp
)

add_shogi_test(tst_kifupresentation
    tst_kifupresentation.cpp
    ${SRC}/common/errorbus.cpp
    ${SRC}/common/logcategories.cpp
    ${SRC}/core/shogiboard.cpp
)
add_shogi_test(tst_legal_move_highlights
    tst_legal_move_highlights.cpp
    ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc
)
target_link_libraries(tst_legal_move_highlights PRIVATE shogiboardq_static)
add_shogi_test(tst_board_drag_repaint
    tst_board_drag_repaint.cpp
    ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc
)
target_link_libraries(tst_board_drag_repaint PRIVATE shogiboardq_static)
target_include_directories(tst_board_drag_repaint PRIVATE ${SRC}/automation)
# 通信対局・P2P対局で送って確認を待っている手の表示（駒を移動元へ戻さない）
add_shogi_test(tst_sent_move_display
    tst_sent_move_display.cpp
    ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc
)
target_link_libraries(tst_sent_move_display PRIVATE shogiboardq_static)
add_shogi_test(tst_move_record_updates tst_move_record_updates.cpp)
target_link_libraries(tst_move_record_updates PRIVATE shogiboardq_static)
add_shogi_test(tst_thinking_display_updates tst_thinking_display_updates.cpp)
target_link_libraries(tst_thinking_display_updates PRIVATE shogiboardq_static)
# 読み筋の列は文字を自分で描く。小数倍率でも Qt が描いた場合と同じ画素になることを確かめる
add_test(NAME tst_thinking_display_updates_scaled COMMAND tst_thinking_display_updates)
set_tests_properties(tst_thinking_display_updates_scaled PROPERTIES
    ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};QT_SCALE_FACTOR=1.25")
add_test(NAME tst_thinking_display_updates_scaled15 COMMAND tst_thinking_display_updates)
set_tests_properties(tst_thinking_display_updates_scaled15 PROPERTIES
    ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};QT_SCALE_FACTOR=1.5")
add_shogi_test(tst_application_style tst_application_style.cpp)
target_link_libraries(tst_application_style PRIVATE shogiboardq_static)
add_shogi_test(tst_application_rendering tst_application_rendering.cpp)
target_link_libraries(tst_application_rendering PRIVATE shogiboardq_static)
# 折り返して並べる FlowLayout（既定は推奨の幅のまま、同じ幅の列では行いっぱいに広げる。詰将棋問題一覧のカード）
add_shogi_test(tst_flow_layout tst_flow_layout.cpp)
target_link_libraries(tst_flow_layout PRIVATE shogiboardq_static)
# ドックのドラッグの知らせと、ドラッグの間の主画面の横幅（切り離したドックを盤の横へ戻せる）
add_shogi_test(tst_dock_drag tst_dock_drag.cpp)
target_link_libraries(tst_dock_drag PRIVATE shogiboardq_static)
add_shogi_test(tst_candidate_arrows tst_candidate_arrows.cpp)
target_link_libraries(tst_candidate_arrows PRIVATE shogiboardq_static)
add_shogi_test(tst_plain_tooltip tst_plain_tooltip.cpp)
target_link_libraries(tst_plain_tooltip PRIVATE shogiboardq_static)
add_shogi_test(tst_i18n_workflows tst_i18n_workflows.cpp)
target_link_libraries(tst_i18n_workflows PRIVATE shogiboardq_static)
target_compile_definitions(tst_i18n_workflows PRIVATE TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_i18n_workflows translations)

add_shogi_test(tst_applicationlogging
    tst_applicationlogging.cpp
    ${SRC}/app/applicationlogging.cpp
)
target_compile_definitions(tst_applicationlogging PRIVATE
    $<$<NOT:$<CONFIG:Debug>>:QT_NO_DEBUG_OUTPUT>
)
set_tests_properties(tst_applicationlogging PROPERTIES TIMEOUT 20)

# 実際の生成・配線経路で冪等性と依存更新を検証する。
add_shogi_test(tst_service_initialization tst_service_initialization.cpp)
target_sources(tst_service_initialization PRIVATE ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_service_initialization PRIVATE shogiboardq_static)

add_shogi_test(tst_automation_security tst_automation_security.cpp)
target_link_libraries(tst_automation_security PRIVATE shogiboardq_static)
target_compile_definitions(tst_automation_security PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# 引数の表（CLI・自動化 API・MCP で共有）
add_shogi_test(tst_position_collection_file tst_position_collection_file.cpp)
target_link_libraries(tst_position_collection_file PRIVATE shogiboardq_static)

# 入力欄と設定の宣言の対応（ダイアログの読み込み・保存・既定値に戻す）
add_shogi_test(tst_settings_form_binding tst_settings_form_binding.cpp)
target_link_libraries(tst_settings_form_binding PRIVATE shogiboardq_static)

add_shogi_test(tst_param_specs tst_param_specs.cpp ${SRC}/cli/clicommandspecs.cpp ${SRC}/cli/tsumeclifields.cpp)
target_link_libraries(tst_param_specs PRIVATE shogiboardq_static)
target_include_directories(tst_param_specs PRIVATE ${SRC}/cli)
target_compile_definitions(tst_param_specs PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# 詰み局面からの逆算・盤面編集・余詰リペア・厳密証明・チェックポイント再開・CLI grow-tsume
add_executable(mock_retro_engine mock_retro_engine.cpp)
target_link_libraries(mock_retro_engine PRIVATE hayanagi_tsume)

add_shogi_test(tst_tsumeshogi_retrograde tst_tsumeshogi_retrograde.cpp ${SRC}/cli/clicommandspecs.cpp ${SRC}/cli/tsumeclifields.cpp)
target_link_libraries(tst_tsumeshogi_retrograde PRIVATE shogiboardq_static hayanagi_tsume)
target_include_directories(tst_tsumeshogi_retrograde PRIVATE ${SRC}/cli)
target_compile_definitions(tst_tsumeshogi_retrograde PRIVATE SHOGIBOARDQ_CLI_PATH="$<TARGET_FILE:shogiboardq-cli>")
add_dependencies(tst_tsumeshogi_retrograde shogiboardq-cli mock_retro_engine)

# 実体の配線とプロセスを使う回帰テスト
foreach(test_name IN ITEMS tst_wiring_contracts tst_wiring_analysistab)
    target_sources(${test_name} PRIVATE ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
endforeach()
add_dependencies(tst_game_start_options mock_usi_match)
add_dependencies(tst_game_start_flow mock_usi_match)
add_dependencies(tst_analysisflow mock_usi_match)
add_dependencies(tst_candidate_arrows mock_usi_match)
add_dependencies(tst_match_end mock_usi_match)
add_dependencies(tst_gamestrategy mock_usi_match)

# ============================================================
# P2P対局（ENABLE_P2P_PLAY のときだけ。docs/dev/p2p-game-spec.md 13.1節）
# ============================================================
if(ENABLE_P2P_PLAY)
    # 形式と記録: 決定的CBOR・署名・表示名・規則・証跡。protocol/testvectors は Rust と共通
    add_shogi_test(tst_p2p_protocol
        tst_p2p_protocol.cpp
        ${SRC}/cli/matchverificationservice.cpp
    )
    target_include_directories(tst_p2p_protocol PRIVATE ${SRC}/cli)
    target_link_libraries(tst_p2p_protocol PRIVATE shogiboardq_static)
    target_compile_definitions(tst_p2p_protocol PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    if(MSVC)
        # libsodium の DLL を、試験の実行ファイルの隣にも置く
        add_custom_command(TARGET tst_p2p_protocol POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SODIUM_RUNTIME_DLL} $<TARGET_FILE_DIR:tst_p2p_protocol>
            VERBATIM)
    endif()
endif()
if(ENABLE_P2P_PLAY)
    # 開始までの交渉と対局の状態機械（2人分を直接つなぐ。順序・重複・欠落・再接続・時計）
    add_shogi_test(tst_p2p_match tst_p2p_match.cpp)
    target_link_libraries(tst_p2p_match PRIVATE shogiboardq_static)
    target_compile_definitions(tst_p2p_match PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
if(ENABLE_P2P_PLAY)
    # 司令塔の結合（2つの司令塔をつなぎ、盤・時計・棋譜・動作状態・証跡・ジャーナルの復旧まで）
    add_shogi_test(tst_p2p_coordinator tst_p2p_coordinator.cpp)
    target_link_libraries(tst_p2p_coordinator PRIVATE shogiboardq_static)
    # 自分の手をエンジンに指させる対局は、対局用のモックのエンジンで確かめる
    add_dependencies(tst_p2p_coordinator mock_usi_match)
endif()
if(ENABLE_P2P_PLAY)
    # 端から端まで（本物の通信プロセス2つを sbq-local-1 で起動し、招待から終局と証跡の保存まで）
    add_shogi_test(tst_p2p_endtoend tst_p2p_endtoend.cpp)
    target_link_libraries(tst_p2p_endtoend PRIVATE shogiboardq_static)
    target_compile_definitions(tst_p2p_endtoend PRIVATE
        PEER_EXECUTABLE="$<TARGET_FILE_DIR:ShogiBoardQ>/${SBQ_PEER_NAME}")
    add_dependencies(tst_p2p_endtoend shogiboardq_peer)
    # 通信プロセスはアプリと同じフォルダから起動するので、試験の実行ファイルの隣にも置く（リリースビルドは差し替えを読まない）。
    # cargo は通信プロセスをビルドのたびに作り直すので、写しもビルドのたびに合わせる（試験の実行ファイルを作り直したときだけ
    # 写すと、Rust だけを変えたときに、tst_p2p_endtoend と tst_p2p_sandbox が古い通信プロセスで試験していた）
    add_custom_target(tst_p2p_peer_copy ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE_DIR:ShogiBoardQ>/${SBQ_PEER_NAME} $<TARGET_FILE_DIR:tst_p2p_endtoend>/${SBQ_PEER_NAME}
        VERBATIM)
    add_dependencies(tst_p2p_peer_copy shogiboardq_peer tst_p2p_endtoend)
    set_tests_properties(tst_p2p_endtoend PROPERTIES TIMEOUT 180
        ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};SHOGIBOARDQ_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/tst_p2p_endtoend")
endif()
if(ENABLE_P2P_PLAY)
    # テスト専用のサンドボックス自己試験バイナリ（本番 shogiboardq-peer には自己試験プローブと専用 FFI を含めない）
    if(WIN32)
        set(SBQ_PEER_SELFTEST_NAME shogiboardq-peer-selftest.exe)
    else()
        set(SBQ_PEER_SELFTEST_NAME shogiboardq-peer-selftest)
    endif()
    add_custom_target(shogiboardq_peer_selftest ALL
        COMMAND ${CMAKE_COMMAND} -E env ${SBQ_CARGO_ENV}
            ${CARGO_EXECUTABLE} build --release --locked -p shogiboardq-peer-selftest --target-dir ${SBQ_CARGO_TARGET_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SBQ_CARGO_TARGET_DIR}/release/${SBQ_PEER_SELFTEST_NAME}
            $<TARGET_FILE_DIR:tst_p2p_endtoend>/${SBQ_PEER_SELFTEST_NAME}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Building the P2P sandbox self-test binary (shogiboardq-peer-selftest) with cargo"
        USES_TERMINAL
        VERBATIM
    )
    add_dependencies(shogiboardq_peer_selftest tst_p2p_endtoend)

    # 通信プロセスの権限の制限（アプリと同じ起動のしかたで起動し、禁止した操作が拒否される。Linux と Windows）
    add_shogi_test(tst_p2p_sandbox tst_p2p_sandbox.cpp)
    target_link_libraries(tst_p2p_sandbox PRIVATE shogiboardq_static)
    target_compile_definitions(tst_p2p_sandbox PRIVATE
        PEER_EXECUTABLE="$<TARGET_FILE_DIR:tst_p2p_endtoend>/${SBQ_PEER_NAME}"
        PEER_SELFTEST_EXECUTABLE="$<TARGET_FILE_DIR:tst_p2p_endtoend>/${SBQ_PEER_SELFTEST_NAME}")
    add_dependencies(tst_p2p_sandbox tst_p2p_peer_copy shogiboardq_peer_selftest)
    set_tests_properties(tst_p2p_sandbox PROPERTIES TIMEOUT 120)
endif()
if(ENABLE_P2P_PLAY)
    # 画面（ウィンドウ・条件確認画面・プレイヤー鍵のダイアログ）
    add_shogi_test(tst_p2p_ui tst_p2p_ui.cpp)
    target_link_libraries(tst_p2p_ui PRIVATE shogiboardq_static)
    # 条件確認画面の、エンジンの初期化の待ちは、対局用のモックのエンジンで確かめる
    add_dependencies(tst_p2p_ui mock_usi_match)
    # 条件確認画面の文のつなぎ方は、英語の訳を読み込んで確かめる
    target_compile_definitions(tst_p2p_ui PRIVATE TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
    add_dependencies(tst_p2p_ui translations)
endif()
if(ENABLE_P2P_PLAY)
    # プレイヤー鍵の保管（暗号化したファイル・誤ったパスフレーズ・書き換えたパラメータ・範囲外・権限・作り直し）
    add_shogi_test(tst_p2p_identity tst_p2p_identity.cpp)
    target_link_libraries(tst_p2p_identity PRIVATE shogiboardq_static)
endif()

# 内蔵 USI エンジン（Hayanagi）の検出・オプション整合・対局ウィンドウ・エンジン設定・実対局
# 他のテスト（build/tests/）へ内蔵 Hayanagi が見えないよう、専用出力フォルダに Hayanagi と定跡を配置して検証する
add_shogi_test(tst_builtin_engine tst_builtin_engine.cpp)
target_link_libraries(tst_builtin_engine PRIVATE shogiboardq_static)
set_target_properties(tst_builtin_engine PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/builtin_engine_env>"
)
add_dependencies(tst_builtin_engine hayanagi)
if(TARGET hayanagi_book)
    add_dependencies(tst_builtin_engine hayanagi_book)
endif()
add_custom_target(tst_builtin_engine_stage ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:tst_builtin_engine>/Hayanagi/book"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:hayanagi>
        "$<TARGET_FILE_DIR:tst_builtin_engine>/Hayanagi/$<TARGET_FILE_NAME:hayanagi>"
    VERBATIM
)
if(TARGET hayanagi_book)
    add_custom_command(TARGET tst_builtin_engine_stage POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:hayanagi>/book/hayanagi_book.db"
            "$<TARGET_FILE_DIR:tst_builtin_engine>/Hayanagi/book/hayanagi_book.db"
        VERBATIM
    )
endif()
if(ENABLE_P2P_PLAY AND MSVC)
    add_custom_command(TARGET tst_builtin_engine_stage POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SODIUM_RUNTIME_DLL} $<TARGET_FILE_DIR:tst_builtin_engine>
        VERBATIM
    )
endif()
add_dependencies(tst_builtin_engine_stage tst_builtin_engine hayanagi)
if(TARGET hayanagi_book)
    add_dependencies(tst_builtin_engine_stage hayanagi_book)
endif()
set_tests_properties(tst_builtin_engine PROPERTIES TIMEOUT 60)
