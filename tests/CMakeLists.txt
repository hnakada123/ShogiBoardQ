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

# Copy fixtures to build directory
file(COPY fixtures DESTINATION ${CMAKE_CURRENT_BINARY_DIR})

# 画面を出さずに試験する（offscreen）ときの環境変数。Windows の offscreen は書体を Qt の lib/fonts からしか
# 探さず、書体が1つも無いまま文字の幅を測るので、Windows の書体のフォルダを渡す（既定の書体は offscreen_test_font.cpp）
# offscreen の既定の画面は 800x800 と小さく、主画面が低い画面向けの配置になるので、ふつうの大きさの画面にする
# （引数は ":" で区切られ、Windows の絶対パスを渡せない。試験の作業フォルダからの名前で渡す）
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/offscreen-screen.json
    "{\"screens\": [{\"name\": \"test\", \"x\": 0, \"y\": 0, \"width\": 1920, \"height\": 1200, \"logicalDpi\": 96, \"logicalBaseDpi\": 96, \"dpr\": 1}]}\n")
set(SHOGI_TEST_OFFSCREEN_ENV "QT_QPA_PLATFORM=offscreen:configfile=offscreen-screen.json")
if(WIN32)
    if(DEFINED ENV{WINDIR})
        file(TO_CMAKE_PATH "$ENV{WINDIR}/Fonts" _shogi_windows_font_dir)
    else()
        set(_shogi_windows_font_dir "C:/Windows/Fonts")
    endif()
    string(APPEND SHOGI_TEST_OFFSCREEN_ENV ";QT_QPA_FONTDIR=${_shogi_windows_font_dir}")
    # コンソールの無い ctest では、Qt Test は結果をデバッガーにだけ書き、失敗の理由が ctest のログに残らない。標準出力に書かせる
    string(APPEND SHOGI_TEST_OFFSCREEN_ENV ";QT_FORCE_STDERR_LOGGING=1")
endif()

# ---- Helper function to add a test ----
# 既定で sbq_style（sbq_core + Qt6::Widgets + offscreen 書体初期化）をリンクする。
# 各テストの include パスはリンクした層別静的ライブラリ（sbq_*）の PUBLIC include のみを継承するため、
# テスト側でも未リンク上位層への誤った #include をコンパイル時に検出できる。
function(add_shogi_test NAME)
    add_executable(${NAME} ${ARGN} ${CMAKE_CURRENT_SOURCE_DIR}/offscreen_test_font.cpp)
    target_include_directories(${NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(${NAME} PRIVATE
        SHOGIBOARDQ_TESTING=1
        SHOGIBOARDQ_TEST_PIECES_DIR="${CMAKE_BINARY_DIR}/pieces"
    )
    target_link_libraries(${NAME} PRIVATE Qt6::Test sbq_style)
    add_dependencies(${NAME} bundled_pieces)
    set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
    add_test(NAME ${NAME} COMMAND ${NAME})
    # ヘッドレスCI環境でもWidgetsテストを実行できるようにする。
    # 設定・データ・キャッシュは3つとも試験ごとのフォルダに向ける（1つでも欠けると、その試験が利用者のホームに書く。
    # キャッシュを向けていなかった間、tst_tsume_play が ~/.cache/tst_tsume_play に詰将棋のキャッシュを書いていた。
    # tst_app_paths の ctestIsolatesEveryLocation が確かめる）
    set_tests_properties(${NAME} PROPERTIES
        ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};SHOGIBOARDQ_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/${NAME};XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/${NAME};SHOGIBOARDQ_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/data/${NAME};SHOGIBOARDQ_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/cache/${NAME}"
    )
endfunction()

# ---- Shidare の詰み探索だけを使う mock エンジン ----
# Qt をリンクしないので、Qt が付ける MSVC の -utf-8 を受け取らない。Shidare の公開ヘッダー（parallel.h など）は
# 日本語のコメントを含み、/utf-8 が無いと CP932 として読まれて壊れる（Shidare は自分のターゲットにだけ付ける）。
function(add_shidare_mock_engine NAME SOURCE)
    add_executable(${NAME} ${SOURCE})
    target_link_libraries(${NAME} PRIVATE shidare_tsume)
    if(MSVC)
        target_compile_options(${NAME} PRIVATE /utf-8)
    endif()
endfunction()

# ============================================================
# Unit 1: Core Data Structures / Common
# ============================================================
add_shogi_test(tst_coredatastructures tst_coredatastructures.cpp)
target_link_libraries(tst_coredatastructures PRIVATE sbq_gui)

add_shogi_test(tst_errorbus tst_errorbus.cpp)
add_shogi_test(tst_executabledirectory tst_executabledirectory.cpp)

# ============================================================
# Unit 2: ShogiBoard / Move / Notation / MoveValidator
# ============================================================
add_shogi_test(tst_shogiboard tst_shogiboard.cpp)
add_shogi_test(tst_shogimove tst_shogimove.cpp)
add_shogi_test(tst_usimove tst_usimove.cpp)
add_shogi_test(tst_shoginotation tst_shoginotation.cpp)
add_shogi_test(tst_movevalidator tst_movevalidator.cpp)

# ============================================================
# Unit 3: SfenReplay / UsiPosition / PvLine
# ============================================================
add_shogi_test(tst_sfenreplay tst_sfenreplay.cpp)
add_shogi_test(tst_usiposition tst_usiposition.cpp)

add_shogi_test(tst_pvline tst_pvline.cpp)
target_link_libraries(tst_pvline PRIVATE sbq_gui)
add_shogi_test(tst_pvmovestrip tst_pvmovestrip.cpp)
target_link_libraries(tst_pvmovestrip PRIVATE sbq_gui)

# ============================================================
# Unit 4: ShogiClock / KifuTextDecoder / AppPaths / KifuFormat
# ============================================================
add_shogi_test(tst_shogiclock tst_shogiclock.cpp)
add_shogi_test(tst_kifutextdecoder tst_kifutextdecoder.cpp)
add_shogi_test(tst_app_paths tst_app_paths.cpp)
add_shogi_test(tst_kifuformat tst_kifuformat.cpp)

# ============================================================
# Unit 5–6: KIF / KI2 / CSA / JKF / USI / USEN Converters
# ============================================================
add_shogi_test(tst_kifconverter tst_kifconverter.cpp)
add_shogi_test(tst_ki2converter tst_ki2converter.cpp)
add_shogi_test(tst_csaconverter tst_csaconverter.cpp)
add_shogi_test(tst_jkfconverter tst_jkfconverter.cpp)
add_shogi_test(tst_usiconverter tst_usiconverter.cpp)
add_shogi_test(tst_usenconverter tst_usenconverter.cpp)

# ============================================================
# Unit 7: KifuBranchTree + LiveGameSession + Navigation + BranchListModel
# ============================================================
add_shogi_test(tst_kifubranchtree tst_kifubranchtree.cpp)
add_shogi_test(tst_livegamesession tst_livegamesession.cpp)

add_shogi_test(tst_navigation tst_navigation.cpp)
target_link_libraries(tst_navigation PRIVATE sbq_gui)

add_shogi_test(tst_kifubranchlistmodel tst_kifubranchlistmodel.cpp)
target_link_libraries(tst_kifubranchlistmodel PRIVATE sbq_widgets)

# ============================================================
# Unit 8: GameRecordModel / KifuDocument / JKF Exporter / Save Dialogs / Comment Sync
# ============================================================
add_shogi_test(tst_kifudocument tst_kifudocument.cpp)
target_link_libraries(tst_kifudocument PRIVATE sbq_gui)

add_shogi_test(tst_jkfexporter tst_jkfexporter.cpp)

add_shogi_test(tst_kifusavedialogs tst_kifusavedialogs.cpp)
target_link_libraries(tst_kifusavedialogs PRIVATE sbq_gui)

add_shogi_test(tst_kifu_comment_sync tst_kifu_comment_sync.cpp)

# ============================================================
# Unit 9: JosekiWindow Settings Persistence
# ============================================================
add_shogi_test(tst_josekiwindow tst_josekiwindow.cpp)
target_link_libraries(tst_josekiwindow PRIVATE sbq_gui)

# ============================================================
# Unit 10: Position Edit / Preset Game Start → Cleanup Flow
# ============================================================
add_shogi_test(tst_positionedit_gamestart tst_positionedit_gamestart.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_positionedit_gamestart PRIVATE sbq_gui)

add_shogi_test(tst_preset_gamestart_cleanup tst_preset_gamestart_cleanup.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_preset_gamestart_cleanup PRIVATE sbq_gui)

# ============================================================
# Unit 11: Integration / Stress Tests
# ============================================================
add_shogi_test(tst_integration tst_integration.cpp)
target_link_libraries(tst_integration PRIVATE sbq_gui)

# ============================================================
# Unit 13: USI Protocol Handler
# ============================================================
add_executable(mock_usi_match mock_usi_match.cpp)
target_link_libraries(mock_usi_match PRIVATE Qt6::Core)

add_shogi_test(tst_usiprotocolhandler tst_usiprotocolhandler.cpp)
add_dependencies(tst_usiprotocolhandler mock_usi_match)

add_shogi_test(tst_usigotime tst_usigotime.cpp)

add_shogi_test(tst_usimatchhandler tst_usimatchhandler.cpp)
add_dependencies(tst_usimatchhandler mock_usi_match)

# ============================================================
# Unit 12: UI Display Consistency (Board / Record / Branch Tree)
# ============================================================
add_shogi_test(tst_ui_display_consistency tst_ui_display_consistency.cpp)
target_link_libraries(tst_ui_display_consistency PRIVATE sbq_gui)

add_shogi_test(tst_branchtree_editing tst_branchtree_editing.cpp)
target_link_libraries(tst_branchtree_editing PRIVATE sbq_gui)

add_shogi_test(tst_undo_flow tst_undo_flow.cpp)
target_link_libraries(tst_undo_flow PRIVATE sbq_gui)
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
target_link_libraries(tst_analysisflow PRIVATE sbq_gui)

# ============================================================
# Unit 15: Game Start Flow / Dialogs / Engine Selector & Profiles
# ============================================================
add_shogi_test(tst_game_start_flow tst_game_start_flow.cpp)

add_shogi_test(tst_startgamedialog tst_startgamedialog.cpp)
target_link_libraries(tst_startgamedialog PRIVATE sbq_gui)

add_shogi_test(tst_engineselector tst_engineselector.cpp)
target_link_libraries(tst_engineselector PRIVATE sbq_widgets)

add_shogi_test(tst_engineprofilestore tst_engineprofilestore.cpp)
target_link_libraries(tst_engineprofilestore PRIVATE sbq_gui)

# PC スペック検出・おすすめエンジン設定提案・上限超過警告
add_shogi_test(tst_engine_resource_advisor tst_engine_resource_advisor.cpp)
target_link_libraries(tst_engine_resource_advisor PRIVATE sbq_gui)

# ============================================================
# Unit 18–19: 終局判定・千日手・対局開始設定
# ============================================================
add_shogi_test(tst_match_end tst_match_end.cpp)
add_shogi_test(tst_sennichite_detector tst_sennichite_detector.cpp)

add_shogi_test(tst_game_start_options tst_game_start_options.cpp)
add_dependencies(tst_game_start_options mock_usi_match)

# ============================================================
# EngineMoveValidator テストスイート（sbq_core 直接リンク）
# ============================================================
add_shogi_test(tst_fmvbitboard81 tst_fmvbitboard81.cpp)
add_shogi_test(tst_fmvattacks tst_fmvattacks.cpp)
add_shogi_test(tst_fmvconverter tst_fmvconverter.cpp)
add_shogi_test(tst_fmvposition tst_fmvposition.cpp)
add_shogi_test(tst_fmvlegalcore tst_fmvlegalcore.cpp)
add_shogi_test(tst_enginemovevalidator_board tst_enginemovevalidator_board.cpp)
add_shogi_test(tst_enginemovevalidator_context tst_enginemovevalidator_context.cpp)
add_shogi_test(tst_fmv_perft tst_fmv_perft.cpp)
add_shogi_test(tst_enginemovevalidator_crosscheck tst_enginemovevalidator_crosscheck.cpp)

# ============================================================
# Unit: ParseCommon (棋譜共通ユーティリティ)
# ============================================================
add_shogi_test(tst_parsecommon tst_parsecommon.cpp)

# ============================================================
# Unit 16–17: Layer Dependency Verification & Structural KPI
# ============================================================
add_shogi_test(tst_layer_dependencies tst_layer_dependencies.cpp)
target_compile_definitions(tst_layer_dependencies PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_structural_kpi tst_structural_kpi.cpp)
target_compile_definitions(tst_structural_kpi PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# ============================================================
# Unit 20: CSA Protocol (CsaClient / CsaMoveConverter / SfenCsaPositionConverter)
# ============================================================
add_shogi_test(tst_csaprotocol tst_csaprotocol.cpp)
target_link_libraries(tst_csaprotocol PRIVATE sbq_network)
target_compile_definitions(tst_csaprotocol PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# ============================================================
# Unit 21: Settings Roundtrip & Reset
# ============================================================
add_shogi_test(tst_settings_roundtrip tst_settings_roundtrip.cpp)
target_link_libraries(tst_settings_roundtrip PRIVATE sbq_gui)

add_shogi_test(tst_settings_reset tst_settings_reset.cpp)
target_link_libraries(tst_settings_reset PRIVATE sbq_gui)
set_tests_properties(tst_settings_reset PROPERTIES TIMEOUT 20)

# ============================================================
# Unit 23–27: App Game Session / Kifu Load / Capabilities / UI Policy / Wiring
# ============================================================
add_shogi_test(tst_app_game_session tst_app_game_session.cpp)
target_link_libraries(tst_app_game_session PRIVATE sbq_gui)

add_shogi_test(tst_app_kifu_load tst_app_kifu_load.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_app_kifu_load PRIVATE sbq_gui)

add_shogi_test(tst_app_capabilities tst_app_capabilities.cpp)
target_link_libraries(tst_app_capabilities PRIVATE sbq_gui)

# メニューの項目のアイコンを読むので、リソースも入れる（ui_mainwindow.h を直接参照するため AUTOUIC 必須）
add_shogi_test(tst_app_ui_state_policy tst_app_ui_state_policy.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_app_ui_state_policy PRIVATE sbq_gui)
set_target_properties(tst_app_ui_state_policy PROPERTIES
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${SRC}/app"
)

add_shogi_test(tst_app_branch_navigation tst_app_branch_navigation.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_app_branch_navigation PRIVATE sbq_gui)

add_shogi_test(tst_wiring_contracts tst_wiring_contracts.cpp)
target_link_libraries(tst_wiring_contracts PRIVATE sbq_gui)

# ============================================================
# Unit 28–29: MatchCoordinator / LiveMatchDriver / GameStrategy
# ============================================================
add_shogi_test(tst_livematchdriver tst_livematchdriver.cpp)

add_shogi_test(tst_matchcoordinator tst_matchcoordinator.cpp)
add_dependencies(tst_matchcoordinator mock_usi_match)

add_shogi_test(tst_gamestrategy tst_gamestrategy.cpp)

# ============================================================
# Unit 30–31b: App Error Handling / CSA UI & Coordinator
# ============================================================
add_shogi_test(tst_app_error_handling tst_app_error_handling.cpp)
target_link_libraries(tst_app_error_handling PRIVATE sbq_network)
target_compile_definitions(tst_app_error_handling PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_csagameuicontroller tst_csagameuicontroller.cpp)
target_link_libraries(tst_csagameuicontroller PRIVATE sbq_gui)

add_shogi_test(tst_csagamecoordinator tst_csagamecoordinator.cpp)
target_link_libraries(tst_csagamecoordinator PRIVATE sbq_gui)

# ============================================================
# Unit 32–37: Wiring AnalysisTab / Lifecycle Scenario & Runtime
# ============================================================
add_shogi_test(tst_wiring_analysistab tst_wiring_analysistab.cpp)
target_link_libraries(tst_wiring_analysistab PRIVATE sbq_gui)

add_shogi_test(tst_lifecycle_scenario tst_lifecycle_scenario.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_lifecycle_scenario PRIVATE sbq_gui)

add_shogi_test(tst_lifecycle_runtime tst_lifecycle_runtime.cpp)
target_link_libraries(tst_lifecycle_runtime PRIVATE sbq_gui)

# ============================================================
# Unit: JosekiRepository + JosekiPresenter テスト
# ============================================================
add_shogi_test(tst_joseki_book tst_joseki_book.cpp)
target_link_libraries(tst_joseki_book PRIVATE sbq_widgets)
target_compile_definitions(tst_joseki_book PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_joseki_move_picker tst_joseki_move_picker.cpp)

add_shogi_test(tst_joseki_registration tst_joseki_registration.cpp)
target_link_libraries(tst_joseki_registration PRIVATE sbq_gui)

add_shogi_test(tst_pv_variation tst_pv_variation.cpp)
target_link_libraries(tst_pv_variation PRIVATE sbq_gui)

add_shogi_test(tst_joseki_import tst_joseki_import.cpp)
target_link_libraries(tst_joseki_import PRIVATE sbq_gui)

add_shogi_test(tst_joseki_lines tst_joseki_lines.cpp)

add_shogi_test(tst_joseki_tree tst_joseki_tree.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_joseki_tree PRIVATE sbq_gui)

# ============================================================
# Unit: TsumeshogiPositionGenerator + ExportHeader
# ============================================================
add_shogi_test(tst_tsumeshogi_generator tst_tsumeshogi_generator.cpp)
target_link_libraries(tst_tsumeshogi_generator PRIVATE sbq_analysis sbq_tsume_gen)

add_shogi_test(tst_tsumeshogi_export_header tst_tsumeshogi_export_header.cpp)
target_link_libraries(tst_tsumeshogi_export_header PRIVATE sbq_tsume_gen)

# ============================================================
# Unit: 棋譜解析・検討・詰み探索・画像書き出し・局面集
# ============================================================
add_shogi_test(tst_analysis_results tst_analysis_results.cpp)
target_link_libraries(tst_analysis_results PRIVATE sbq_gui)

add_shogi_test(tst_kifu_analysis_panel tst_kifu_analysis_panel.cpp)
target_link_libraries(tst_kifu_analysis_panel PRIVATE sbq_gui)

add_shogi_test(tst_analysis_comment tst_analysis_comment.cpp)
target_link_libraries(tst_analysis_comment PRIVATE sbq_gui)

add_shogi_test(tst_consideration_position tst_consideration_position.cpp)

add_shogi_test(tst_tsume_search tst_tsume_search.cpp)
target_link_libraries(tst_tsume_search PRIVATE sbq_analysis)

add_shogi_test(tst_image_export tst_image_export.cpp)
target_link_libraries(tst_image_export PRIVATE sbq_gui)

add_shogi_test(tst_sfen_collection tst_sfen_collection.cpp)
target_link_libraries(tst_sfen_collection PRIVATE sbq_gui)

# ============================================================
# Unit: DockLayout / PieceImages / MenuWindow / LanguageController / Jishogi
# ============================================================
add_shogi_test(tst_dock_layout tst_dock_layout.cpp)
target_link_libraries(tst_dock_layout PRIVATE sbq_gui)

add_shogi_test(tst_piece_images tst_piece_images.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_compile_definitions(tst_piece_images PRIVATE SHOGIBOARDQ_CLI_PATH="$<TARGET_FILE:shogiboardq-cli>")
add_dependencies(tst_piece_images shogiboardq-cli)

# 駒字の配置・同梱の楷書体・肉付け（標準の駒の外形を qrc から読む）
add_shogi_test(tst_piece_lettering tst_piece_lettering.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)

# 画像の駒（1つの画像から駒の1種類を作る）: 元画像の読み込み・描画・保存と読み戻し
add_shogi_test(tst_piece_image_face tst_piece_image_face.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)

# 同梱の2文字駒（resources/images/pieces/twochar_*）を、駒の制作と同じ生成器で書き出す道具（ctest 対象外）
add_executable(generate_two_char_pieces generate_two_char_pieces.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(generate_two_char_pieces PRIVATE sbq_style)

# 同梱の中国語の字の駒（resources/images/pieces/simplified_*・traditional_twochar_*）を、駒の制作と同じ生成器で
# 書き出す道具（ctest 対象外。書体 Noto Serif CJK SC・LXGW WenKai Medium・LXGW WenKai TC Medium が要る。
# resources/images/pieces/README.md）
add_executable(generate_chinese_pieces generate_chinese_pieces.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(generate_chinese_pieces PRIVATE sbq_style)

# 同梱の絵の駒（resources/images/pieces/picture_*）を、画像の駒と同じ描き方で書き出す道具（ctest 対象外。
# 絵と駒セットの指定は scripts/generate_picture_pieces.py が作って渡す）
add_executable(generate_picture_pieces generate_picture_pieces.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(generate_picture_pieces PRIVATE sbq_style)

add_shogi_test(tst_menu_window tst_menu_window.cpp)
target_link_libraries(tst_menu_window PRIVATE sbq_widgets)

add_shogi_test(tst_language_controller tst_language_controller.cpp)
target_link_libraries(tst_language_controller PRIVATE sbq_gui)

add_shogi_test(tst_jishogi_calculator tst_jishogi_calculator.cpp)

add_shogi_test(tst_jishogi_score_dialog tst_jishogi_score_dialog.cpp)
target_link_libraries(tst_jishogi_score_dialog PRIVATE sbq_gui)
target_compile_definitions(tst_jishogi_score_dialog PRIVATE TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_jishogi_score_dialog translations)

# ============================================================
# Unit: EngineRegistrationHandler / Translation / Sound / BoardTurn
# ============================================================
add_executable(engineregistration_test_engine engineregistration_test_engine.cpp)
target_link_libraries(engineregistration_test_engine PRIVATE Qt6::Core)

add_shogi_test(tst_engineregistrationhandler tst_engineregistrationhandler.cpp)
target_link_libraries(tst_engineregistrationhandler PRIVATE sbq_gui)
target_compile_definitions(tst_engineregistrationhandler PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_translation_files tst_translation_files.cpp)
target_compile_definitions(tst_translation_files PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_piece_sound_processor tst_piece_sound_processor.cpp)
target_link_libraries(tst_piece_sound_processor PRIVATE sbq_audio)

add_shogi_test(tst_byoyomi_sound tst_byoyomi_sound.cpp)
target_link_libraries(tst_byoyomi_sound PRIVATE sbq_gui)

# 終局後の棋譜閲覧における手番ラベル・背景色の連動を実際のビューで検証する
add_shogi_test(tst_board_turn_display tst_board_turn_display.cpp)
target_link_libraries(tst_board_turn_display PRIVATE sbq_gui)

# Benchmark: EngineMoveValidator compat vs Context (not a ctest target)
add_executable(bench_movevalidator bench_movevalidator.cpp)
target_link_libraries(bench_movevalidator PRIVATE sbq_core)
# 最適化して測る。MSVC の Debug は /RTC1 と /O2 を同時に指定できないので、MSVC はビルド型の最適化に任せる
if(NOT MSVC)
    target_compile_options(bench_movevalidator PRIVATE -O2)
endif()

# ============================================================
# Shidare の詰将棋探索・局面集・非同期対局・生成・検証
# ============================================================
add_shidare_mock_engine(mock_tsume_engine mock_tsume_engine.cpp)

add_shogi_test(tst_tsume_play tst_tsume_play.cpp)
target_link_libraries(tst_tsume_play PRIVATE sbq_tsume_play sbq_tsume_gen)
target_compile_definitions(tst_tsume_play PRIVATE SHIDARE_EXECUTABLE="$<TARGET_FILE:shidare>" MOCK_MATE_EXECUTABLE="$<TARGET_FILE:mock_tsume_engine>")
add_dependencies(tst_tsume_play shidare mock_tsume_engine)

# 付属の詰将棋問題集と、問題一覧の上段（続きから解く・手数の選択）
add_shogi_test(tst_tsume_collection_home tst_tsume_collection_home.cpp)
target_link_libraries(tst_tsume_collection_home PRIVATE sbq_gui)
target_compile_definitions(tst_tsume_collection_home PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# 詰将棋対局の内蔵の判定（証明数探索と、手数つきの探索との組み合わせ）
add_shogi_test(tst_tsume_defense_search tst_tsume_defense_search.cpp)
target_link_libraries(tst_tsume_defense_search PRIVATE sbq_tsume_play)

# 詰将棋の開始局面の内蔵の判定（証明数探索の最短の手数と手順、反復深化の探索との組み合わせ）
add_shogi_test(tst_tsume_solution_search tst_tsume_solution_search.cpp)
target_link_libraries(tst_tsume_solution_search PRIVATE sbq_tsume_play)

# 詰将棋対局の手順の再生と、玉方の別の応手（変化）の確認
add_shogi_test(tst_tsume_line_replay tst_tsume_line_replay.cpp)
target_link_libraries(tst_tsume_line_replay PRIVATE sbq_tsume_play)
target_compile_definitions(tst_tsume_line_replay PRIVATE MOCK_MATE_EXECUTABLE="$<TARGET_FILE:mock_tsume_engine>")
add_dependencies(tst_tsume_line_replay mock_tsume_engine)

# 詰将棋対局の「この駒の働きを調べる」（開始局面の駒1枚を除いた局面と、正解手順に沿って比べる）
add_shogi_test(tst_tsume_piece_role tst_tsume_piece_role.cpp)
target_link_libraries(tst_tsume_piece_role PRIVATE sbq_gui)

# 生成時の唯一解検査と、通常・停止・エラー経路の採択条件
# MateOracle はスタブ版 UsiEngineSession（tsumeshogi_stubs/usienginesession.h）に差し替えて検証するため、
# 本物の UsiEngineSession を含む sbq_core とは ODR 衝突を避けて独立コンパイルする唯一の例外テスト。
configure_file(${SRC}/engine/mateoracle.cpp ${CMAKE_CURRENT_BINARY_DIR}/tsumeshogi_stubbed/mateoracle.cpp COPYONLY)
add_executable(tst_tsumeshogi_verification
    tst_tsumeshogi_verification.cpp
    offscreen_test_font.cpp
    tsumeshogi_stubs/usienginesession.h
    ${SRC}/style/applicationfonts.cpp
    ${SRC}/tsume/solver/tsumecomputescheduler.cpp
    ${SRC}/tsume/solver/tsumematecache.cpp
    ${SRC}/tsume/solver/tsumepositionops.cpp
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
    ${SRC}/common/privatefileio.cpp
    ${SRC}/common/privatefileio_atomic.cpp
    ${SRC}/core/shogiboard.cpp
    ${SRC}/core/shogiposition.cpp
    ${SRC}/core/usiposition.cpp
    ${SRC}/core/terminaltype.cpp
    ${SRC}/core/enginemovevalidator.cpp
    ${SRC}/core/fmvattacks.cpp
    ${SRC}/core/fmvconverter.cpp
    ${SRC}/core/fmvlegalcore.cpp
    ${SRC}/core/fmvmovegeneration.cpp
    ${SRC}/core/fmvposition.cpp
)
target_include_directories(tst_tsumeshogi_verification BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tsumeshogi_stubs)
target_include_directories(tst_tsumeshogi_verification PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${SRC}/common
    ${SRC}/core
    ${SRC}/services
    ${SRC}/engine
    ${SRC}/tsume/common
    ${SRC}/tsume/solver
    ${SRC}/tsume/gen
    ${SRC}/style
)
target_compile_definitions(tst_tsumeshogi_verification PRIVATE
    SHOGIBOARDQ_TESTING=1
    SBQ_SHIDARE_VERSION="${SHIDARE_VERSION}"
)
target_link_libraries(tst_tsumeshogi_verification PRIVATE Qt6::Test Qt6::Widgets Qt6::Concurrent shidare_tsume)
if(WIN32)
    target_link_libraries(tst_tsumeshogi_verification PRIVATE advapi32)
endif()
set_target_properties(tst_tsumeshogi_verification PROPERTIES AUTOMOC ON)
add_test(NAME tst_tsumeshogi_verification COMMAND tst_tsumeshogi_verification)
set_tests_properties(tst_tsumeshogi_verification PROPERTIES
    ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};SHOGIBOARDQ_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/tst_tsumeshogi_verification;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/config/tst_tsumeshogi_verification"
)

# 生成時の事前選別（内蔵探索による候補の絞り込み）
add_shogi_test(tst_tsumeshogi_screener tst_tsumeshogi_screener.cpp)
target_link_libraries(tst_tsumeshogi_screener PRIVATE sbq_tsume_gen)

# 生成の採択率を実エンジンで測る再現ハーネス（ctest 対象外。--engine で詰将棋エンジンを指定して実行）
add_executable(tsumeshogi_generation_harness tsumeshogi_generation_harness.cpp)
target_link_libraries(tsumeshogi_generation_harness PRIVATE sbq_tsume_gen)
set_target_properties(tsumeshogi_generation_harness PROPERTIES AUTOMOC ON)

# 問題集の不要駒除去・全1枚除去の再検査（実エンジン指定。ctest 対象外）
add_executable(tsumeshogi_collection_auditor tsumeshogi_collection_auditor.cpp)
target_link_libraries(tsumeshogi_collection_auditor PRIVATE sbq_tsume_play sbq_tsume_gen)

# 類似作を除外した問題集の補充候補（ctest 対象外。出力には別途監査が必要）
add_executable(tsumeshogi_diversity_sampler tsumeshogi_diversity_sampler.cpp)
target_link_libraries(tsumeshogi_diversity_sampler PRIVATE sbq_tsume_gen)

# ============================================================
# Unit: 書体・外観・自動化・ヘッドレス・描画・パネル
# ============================================================
add_shogi_test(tst_applicationfonts tst_applicationfonts.cpp)

add_shogi_test(tst_fontsettingsdialog tst_fontsettingsdialog.cpp)
target_link_libraries(tst_fontsettingsdialog PRIVATE sbq_gui)

add_shogi_test(tst_dialog_appearance tst_dialog_appearance.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_dialog_appearance PROPERTIES AUTORCC ON)
target_link_libraries(tst_dialog_appearance PRIVATE sbq_gui)
target_compile_definitions(tst_dialog_appearance PRIVATE TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}" SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_automation_dispatcher tst_automation_dispatcher.cpp)
target_link_libraries(tst_automation_dispatcher PRIVATE sbq_gui)

# 入玉宣言の判定（人間・エンジン共通の24点法・27点法）
add_shogi_test(tst_nyugyoku_judgement tst_nyugyoku_judgement.cpp)

# info 行の解析（UsiInfoParser）と、読み筋の値と表記（PvText・KifuPresentation::pv）
add_shogi_test(tst_usilineparser tst_usilineparser.cpp)
add_shogi_test(tst_pvtext tst_pvtext.cpp)

add_shogi_test(tst_sfen_validator tst_sfen_validator.cpp)

add_shogi_test(tst_game_info_pane tst_game_info_pane.cpp)
target_link_libraries(tst_game_info_pane PRIVATE sbq_gui)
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
target_link_libraries(tst_kifu_conversion_service PRIVATE sbq_headless)

add_shogi_test(tst_kifu_format_compliance tst_kifu_format_compliance.cpp)
target_link_libraries(tst_kifu_format_compliance PRIVATE sbq_headless)

add_shogi_test(tst_board_image_renderer
    tst_board_image_renderer.cpp
    ${SRC}/cli/boardimagerenderer.cpp
    ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc
)
target_link_libraries(tst_board_image_renderer PRIVATE sbq_gui)
target_include_directories(tst_board_image_renderer PRIVATE ${SRC}/cli)

# `go mate <ms>` に答える最小 USI エンジン（生成・余詰検査・詰み探索の結合テスト用）
add_shidare_mock_engine(mock_mate_engine mock_mate_engine.cpp)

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
        COMMAND ${Python3_EXECUTABLE} -c "import importlib.metadata as m, re, mcp, pytest; mo = re.match('([0-9]+)[.]([0-9]+)', m.version('mcp')); assert mo and (2, 2) <= (int(mo.group(1)), int(mo.group(2))) < (3, 0)"
        RESULT_VARIABLE _mcp_python_missing
        OUTPUT_QUIET ERROR_QUIET
    )
    if(_mcp_python_missing EQUAL 0)
        add_test(NAME tst_mcp_python
            COMMAND ${Python3_EXECUTABLE} -m pytest -q -p no:cacheprovider ${CMAKE_SOURCE_DIR}/mcp/tests
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/mcp
        )
        set_tests_properties(tst_mcp_python PROPERTIES
            ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;${SHOGI_TEST_OFFSCREEN_ENV};SHOGIBOARDQ_CLI=$<TARGET_FILE:shogiboardq-cli>;SHOGIBOARDQ_EXECUTABLE=$<TARGET_FILE:ShogiBoardQ>;SHOGIBOARDQ_TEST_USI_ENGINE=$<TARGET_FILE:shidare>;SHOGIBOARDQ_TEST_MATE_ENGINE=$<TARGET_FILE:mock_mate_engine>"
            TIMEOUT 600
        )
    else()
        message(STATUS "mcp 2.x/pytest not found for ${Python3_EXECUTABLE}; tst_mcp_python is not registered")
    endif()
endif()

# 非同期読み込み、USIライフサイクル・対局応答、内蔵探索の並列数を実装で検証する。
add_shogi_test(tst_background_tasks tst_background_tasks.cpp)
target_link_libraries(tst_background_tasks PRIVATE sbq_tsume_play)
target_compile_definitions(tst_background_tasks PRIVATE MOCK_USI_EXECUTABLE="$<TARGET_FILE:mock_usi_match>")
add_dependencies(tst_background_tasks mock_usi_match)

# 繰り返し操作中の不要オブジェクトの蓄積を、ウィンドウの破棄前に検証する。
add_shogi_test(tst_memory_lifecycle tst_memory_lifecycle.cpp)
target_link_libraries(tst_memory_lifecycle PRIVATE sbq_widgets)

# 評価値グラフ: 自動範囲・詰み・画像表示・設定保存
add_shogi_test(tst_evaluationchart tst_evaluationchart.cpp)
target_link_libraries(tst_evaluationchart PRIVATE sbq_gui)

# CSA通信ログの閲覧・コマンド操作
add_shogi_test(tst_csalogpanel tst_csalogpanel.cpp)
target_link_libraries(tst_csalogpanel PRIVATE sbq_widgets sbq_network)

# USI通信ログの閲覧・コマンド操作
add_shogi_test(tst_usilogpanel tst_usilogpanel.cpp)
target_link_libraries(tst_usilogpanel PRIVATE sbq_gui)
add_dependencies(tst_usilogpanel mock_usi_match)

add_shogi_test(tst_kifupresentation tst_kifupresentation.cpp)

add_shogi_test(tst_legal_move_highlights tst_legal_move_highlights.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_legal_move_highlights PRIVATE sbq_gui)

add_shogi_test(tst_board_drag_repaint tst_board_drag_repaint.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_board_drag_repaint PRIVATE sbq_gui)

# 通信対局・P2P対局で送って確認を待っている手の表示（駒を移動元へ戻さない）
add_shogi_test(tst_sent_move_display tst_sent_move_display.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_sent_move_display PRIVATE sbq_gui)

add_shogi_test(tst_move_record_updates tst_move_record_updates.cpp)
target_link_libraries(tst_move_record_updates PRIVATE sbq_gui)

add_shogi_test(tst_thinking_display_updates tst_thinking_display_updates.cpp)
target_link_libraries(tst_thinking_display_updates PRIVATE sbq_widgets)
# 読み筋の列は文字を自分で描く。小数倍率でも Qt が描いた場合と同じ画素になることを確かめる
add_test(NAME tst_thinking_display_updates_scaled COMMAND tst_thinking_display_updates)
set_tests_properties(tst_thinking_display_updates_scaled PROPERTIES
    ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};QT_SCALE_FACTOR=1.25")
add_test(NAME tst_thinking_display_updates_scaled15 COMMAND tst_thinking_display_updates)
set_tests_properties(tst_thinking_display_updates_scaled15 PROPERTIES
    ENVIRONMENT "${SHOGI_TEST_OFFSCREEN_ENV};QT_SCALE_FACTOR=1.5")

add_shogi_test(tst_theme_colors tst_theme_colors.cpp)
target_link_libraries(tst_theme_colors PRIVATE sbq_style)

add_shogi_test(tst_application_style tst_application_style.cpp)
add_shogi_test(tst_application_rendering tst_application_rendering.cpp)

# 折り返して並べる FlowLayout（既定は推奨の幅のまま、同じ幅の列では行いっぱいに広げる。詰将棋問題一覧のカード）
add_shogi_test(tst_flow_layout tst_flow_layout.cpp)
target_link_libraries(tst_flow_layout PRIVATE sbq_widgets)

# ドックのドラッグの知らせと、ドラッグの間の主画面の横幅（切り離したドックを盤の横へ戻せる）
add_shogi_test(tst_dock_drag tst_dock_drag.cpp)
target_link_libraries(tst_dock_drag PRIVATE sbq_gui)

# 終局の結果の帯・強さの提案・対局中に形勢を隠す表示
add_shogi_test(tst_game_result tst_game_result.cpp)
target_link_libraries(tst_game_result PRIVATE sbq_gui)

add_shogi_test(tst_candidate_arrows tst_candidate_arrows.cpp)
target_link_libraries(tst_candidate_arrows PRIVATE sbq_gui)

add_shogi_test(tst_plain_tooltip tst_plain_tooltip.cpp)
target_link_libraries(tst_plain_tooltip PRIVATE sbq_gui)

add_shogi_test(tst_i18n_workflows tst_i18n_workflows.cpp)
target_link_libraries(tst_i18n_workflows PRIVATE sbq_gui)
target_compile_definitions(tst_i18n_workflows PRIVATE TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_i18n_workflows translations)

add_shogi_test(tst_applicationlogging tst_applicationlogging.cpp)
target_link_libraries(tst_applicationlogging PRIVATE sbq_gui)
set_tests_properties(tst_applicationlogging PROPERTIES TIMEOUT 20)

# 実際の生成・配線経路で冪等性と依存更新を検証する。
add_shogi_test(tst_service_initialization tst_service_initialization.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
target_link_libraries(tst_service_initialization PRIVATE sbq_gui)

add_shogi_test(tst_automation_security tst_automation_security.cpp)
target_link_libraries(tst_automation_security PRIVATE sbq_gui)
target_compile_definitions(tst_automation_security PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(tst_automation_security PROPERTIES
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${SRC}/app"
)

# 局面集ファイル
add_shogi_test(tst_position_collection_file tst_position_collection_file.cpp)
target_link_libraries(tst_position_collection_file PRIVATE sbq_tsume_play)

# 入力欄と設定の宣言の対応（ダイアログの読み込み・保存・既定値に戻す）
add_shogi_test(tst_settings_form_binding tst_settings_form_binding.cpp)
target_link_libraries(tst_settings_form_binding PRIVATE sbq_widgets)

# 引数の表（CLI・自動化 API・MCP で共有）
add_shogi_test(tst_param_specs tst_param_specs.cpp ${SRC}/cli/clicommandspecs.cpp ${SRC}/cli/clicommandspecs_parse.cpp ${SRC}/cli/tsumeclifields.cpp)
target_link_libraries(tst_param_specs PRIVATE sbq_gui)
target_include_directories(tst_param_specs PRIVATE ${SRC}/cli)
target_compile_definitions(tst_param_specs PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# 詰み局面からの逆算・盤面編集・余詰リペア・厳密証明・チェックポイント再開・CLI grow-tsume
add_shidare_mock_engine(mock_retro_engine mock_retro_engine.cpp)

add_shogi_test(tst_tsumeshogi_retrograde tst_tsumeshogi_retrograde.cpp ${SRC}/cli/clicommandspecs.cpp ${SRC}/cli/clicommandspecs_parse.cpp ${SRC}/cli/tsumeclifields.cpp)
target_link_libraries(tst_tsumeshogi_retrograde PRIVATE sbq_tsume_gen sbq_tsume_play sbq_headless)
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
    target_link_libraries(tst_p2p_protocol PRIVATE sbq_network sbq_headless)
    target_compile_definitions(tst_p2p_protocol PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    if(MSVC)
        # libsodium の DLL を、試験の実行ファイルの隣にも置く
        add_custom_command(TARGET tst_p2p_protocol POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SODIUM_RUNTIME_DLL} $<TARGET_FILE_DIR:tst_p2p_protocol>
            VERBATIM)
    endif()

    # 開始までの交渉と対局の状態機械（2人分を直接つなぐ。順序・重複・欠落・再接続・時計）
    add_shogi_test(tst_p2p_match tst_p2p_match.cpp)
    target_link_libraries(tst_p2p_match PRIVATE sbq_p2p_protocol)
    target_compile_definitions(tst_p2p_match PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

    # 司令塔の結合（2つの司令塔をつなぎ、盤・時計・棋譜・動作状態・証跡・ジャーナルの復旧まで）
    add_shogi_test(tst_p2p_coordinator tst_p2p_coordinator.cpp)
    target_link_libraries(tst_p2p_coordinator PRIVATE sbq_network)
    # 自分の手をエンジンに指させる対局は、対局用のモックのエンジンで確かめる
    add_dependencies(tst_p2p_coordinator mock_usi_match)

    # 端から端まで（本物の通信プロセス2つを sbq-local-1 で起動し、招待から終局と証跡の保存まで）
    add_shogi_test(tst_p2p_endtoend tst_p2p_endtoend.cpp)
    target_link_libraries(tst_p2p_endtoend PRIVATE sbq_gui)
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
    target_link_libraries(tst_p2p_sandbox PRIVATE sbq_network)
    target_compile_definitions(tst_p2p_sandbox PRIVATE
        PEER_EXECUTABLE="$<TARGET_FILE_DIR:tst_p2p_endtoend>/${SBQ_PEER_NAME}"
        PEER_SELFTEST_EXECUTABLE="$<TARGET_FILE_DIR:tst_p2p_endtoend>/${SBQ_PEER_SELFTEST_NAME}")
    add_dependencies(tst_p2p_sandbox tst_p2p_peer_copy shogiboardq_peer_selftest)
    if(MSVC)
        # この試験だけをビルドしたときも動くように、libsodium の DLL を隣に置く（ほかは tst_p2p_protocol が置く）
        add_custom_command(TARGET tst_p2p_sandbox POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SODIUM_RUNTIME_DLL} $<TARGET_FILE_DIR:tst_p2p_sandbox>
            VERBATIM)
    endif()
    set_tests_properties(tst_p2p_sandbox PROPERTIES TIMEOUT 120)

    # 画面（ウィンドウ・条件確認画面・プレイヤー鍵のダイアログ）
    add_shogi_test(tst_p2p_ui tst_p2p_ui.cpp)
    target_link_libraries(tst_p2p_ui PRIVATE sbq_gui)
    # 条件確認画面の、エンジンの初期化の待ちは、対局用のモックのエンジンで確かめる
    add_dependencies(tst_p2p_ui mock_usi_match)
    # 条件確認画面の文のつなぎ方は、英語の訳を読み込んで確かめる
    target_compile_definitions(tst_p2p_ui PRIVATE TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
    add_dependencies(tst_p2p_ui translations)

    # プレイヤー鍵の保管（暗号化したファイル・誤ったパスフレーズ・書き換えたパラメータ・範囲外・権限・作り直し）
    add_shogi_test(tst_p2p_identity tst_p2p_identity.cpp)
    target_link_libraries(tst_p2p_identity PRIVATE sbq_network)
endif()

# 内蔵 USI エンジン（Shidare）の検出・オプション整合・対局ウィンドウ・エンジン設定・実対局
# 他のテスト（build/tests/）へ内蔵 Shidare が見えないよう、専用出力フォルダに Shidare と定跡を配置して検証する
add_shogi_test(tst_builtin_engine tst_builtin_engine.cpp)
target_link_libraries(tst_builtin_engine PRIVATE sbq_gui)
set_target_properties(tst_builtin_engine PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/builtin_engine_env>"
)
add_dependencies(tst_builtin_engine shidare)
if(TARGET shidare_book)
    add_dependencies(tst_builtin_engine shidare_book)
endif()
if(TARGET shidare_eval)
    add_dependencies(tst_builtin_engine shidare_eval)
endif()
add_custom_target(tst_builtin_engine_stage ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare/book"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:shidare>
        "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare/$<TARGET_FILE_NAME:shidare>"
    VERBATIM
)
if(NOT WIN32)
    add_custom_command(TARGET tst_builtin_engine_stage POST_BUILD
        COMMAND chmod 755
            "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare"
            "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare/$<TARGET_FILE_NAME:shidare>"
        VERBATIM
    )
endif()
if(TARGET shidare_book)
    add_custom_command(TARGET tst_builtin_engine_stage POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:shidare>/book/shidare_book.db"
            "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare/book/shidare_book.db"
        VERBATIM
    )
endif()
if(TARGET shidare_eval)
    add_custom_command(TARGET tst_builtin_engine_stage POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare/eval"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:shidare>/eval/shidare.nnue"
            "$<TARGET_FILE_DIR:tst_builtin_engine>/Shidare/eval/shidare.nnue"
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
add_dependencies(tst_builtin_engine_stage tst_builtin_engine shidare)
if(TARGET shidare_book)
    add_dependencies(tst_builtin_engine_stage shidare_book)
endif()
if(TARGET shidare_eval)
    add_dependencies(tst_builtin_engine_stage shidare_eval)
endif()
set_tests_properties(tst_builtin_engine PROPERTIES TIMEOUT 60)

# ============================================================
# Unit: 定跡学習（コースパックパーサー・セッション・SQLite 進捗・同梱教材検証）
# ============================================================
add_shogi_test(tst_joseki_course_parser tst_joseki_course_parser.cpp)
target_link_libraries(tst_joseki_course_parser PRIVATE sbq_joseki_study)

add_shogi_test(tst_joseki_study_session tst_joseki_study_session.cpp)
target_link_libraries(tst_joseki_study_session PRIVATE sbq_joseki_study)

add_shogi_test(tst_joseki_study_progress tst_joseki_study_progress.cpp)
target_link_libraries(tst_joseki_study_progress PRIVATE sbq_joseki_study)

add_shogi_test(tst_joseki_course_library tst_joseki_course_library.cpp)
target_link_libraries(tst_joseki_course_library PRIVATE sbq_joseki_study)
target_compile_definitions(tst_joseki_course_library PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_joseki_courses tst_joseki_courses.cpp)
target_link_libraries(tst_joseki_courses PRIVATE sbq_joseki_study)
target_compile_definitions(tst_joseki_courses PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}" SHOGIBOARDQ_CLI_PATH="$<TARGET_FILE:shogiboardq-cli>")
add_dependencies(tst_joseki_courses bundled_courses shogiboardq-cli)

add_shogi_test(tst_joseki_study_coordinator tst_joseki_study_coordinator.cpp)
target_link_libraries(tst_joseki_study_coordinator PRIVATE sbq_analysis)
target_compile_definitions(tst_joseki_study_coordinator PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_shogi_test(tst_joseki_study_dialog tst_joseki_study_dialog.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_joseki_study_dialog PROPERTIES AUTORCC ON)
target_link_libraries(tst_joseki_study_dialog PRIVATE sbq_gui)
target_compile_definitions(tst_joseki_study_dialog PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}" SHIDARE_EXECUTABLE="$<TARGET_FILE:shidare>" TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_joseki_study_dialog bundled_courses shidare translations)

add_shogi_test(tst_joseki_study_variations tst_joseki_study_variations.cpp)
target_link_libraries(tst_joseki_study_variations PRIVATE sbq_gui)
target_compile_definitions(tst_joseki_study_variations PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_dependencies(tst_joseki_study_variations bundled_courses)

add_shogi_test(tst_coach tst_coach.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_coach PROPERTIES AUTORCC ON)
target_link_libraries(tst_coach PRIVATE sbq_gui)
target_compile_definitions(tst_coach PRIVATE SHIDARE_EXECUTABLE="$<TARGET_FILE:shidare>")
add_dependencies(tst_coach shidare)

add_shogi_test(tst_coach_session tst_coach_session.cpp)
target_link_libraries(tst_coach_session PRIVATE sbq_analysis)
add_dependencies(tst_coach_session mock_usi_match)

add_shogi_test(tst_joseki_deviation_analyzer tst_joseki_deviation_analyzer.cpp)
target_link_libraries(tst_joseki_deviation_analyzer PRIVATE sbq_analysis)
target_compile_definitions(tst_joseki_deviation_analyzer PRIVATE SHIDARE_EXECUTABLE="$<TARGET_FILE:shidare>")
add_dependencies(tst_joseki_deviation_analyzer shidare mock_usi_match)
if(TARGET shidare_eval)
    add_dependencies(tst_joseki_deviation_analyzer shidare_eval)
endif()
set_tests_properties(tst_joseki_deviation_analyzer PROPERTIES TIMEOUT 30)

# ============================================================
# Unit: 段級位プリセット / 実戦やり直しドリル / SQLite 棋譜ライブラリ・個人戦績
# ============================================================
add_shogi_test(tst_engine_strength_preset tst_engine_strength_preset.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_engine_strength_preset PROPERTIES AUTORCC ON)
target_link_libraries(tst_engine_strength_preset PRIVATE sbq_gui)
target_compile_definitions(tst_engine_strength_preset PRIVATE TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_engine_strength_preset translations)

add_shogi_test(tst_kifu_mistake_drill tst_kifu_mistake_drill.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_kifu_mistake_drill PROPERTIES AUTORCC ON)
target_link_libraries(tst_kifu_mistake_drill PRIVATE sbq_gui)
target_compile_definitions(tst_kifu_mistake_drill PRIVATE TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_kifu_mistake_drill translations)

add_shogi_test(tst_kifu_library tst_kifu_library.cpp ${CMAKE_SOURCE_DIR}/resources/shogiboardq.qrc)
set_target_properties(tst_kifu_library PROPERTIES AUTORCC ON)
target_link_libraries(tst_kifu_library PRIVATE sbq_kifu_library sbq_gui)
target_compile_definitions(tst_kifu_library PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}" TRANSLATION_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(tst_kifu_library bundled_courses translations)
