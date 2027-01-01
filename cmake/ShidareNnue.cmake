# 内蔵 USI エンジン Shidare の評価関数（NNUE のモデル）を用意する。add_subdirectory(Shidare) の前に include する。
#
# モデルは1ファイル 100 MB を超えて Git に入らず、Shidare のモデル用リリースにある。Shidare は、実行ファイルの横に
# eval/shidare.nnue があればそれを評価関数に使い、無ければ黙って手作りの評価関数（HCE）で動く。配布物からモデルが
# 抜けても気づけないので、配布用のビルド（scripts/build-*・packaging/）は -DFETCH_SHIDARE_NNUE=ON で構成し、
# 採用中のモデルを取得できなければ構成を失敗にする。
#
# どのモデルを使うか・取得元・SHA-256 は、サブモジュールの Shidare/tools/nnue_models.json だけで決まる
# （tools/fetch_model.py と同じ一覧）。Shidare を更新すれば、モデルも一緒に替わる。
#
# 手元にあるモデルを使うとき（ダウンロードしない）は -DSHIDARE_EVAL_SOURCE=<.nnue のパス> も付ける。
# FETCH_SHIDARE_NNUE=ON なら、そのファイルも SHA-256 を確かめる。

option(FETCH_SHIDARE_NNUE
    "Download the NNUE model adopted by Shidare (about 105 MB, verified by SHA-256) and fail without it" OFF)

if(FETCH_SHIDARE_NNUE)
    if(CMAKE_VERSION VERSION_LESS 3.19)
        message(FATAL_ERROR "FETCH_SHIDARE_NNUE requires CMake 3.19 or later")
    endif()

    set(sbq_nnue_catalog_path "${CMAKE_CURRENT_SOURCE_DIR}/Shidare/tools/nnue_models.json")
    # モデルの一覧が変わったら（サブモジュールの更新）構成からやり直す
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sbq_nnue_catalog_path}")
    file(READ "${sbq_nnue_catalog_path}" sbq_nnue_catalog)
    string(JSON sbq_nnue_name GET "${sbq_nnue_catalog}" adopted)
    string(JSON sbq_nnue_release_url GET "${sbq_nnue_catalog}" models "${sbq_nnue_name}" release_url)
    string(JSON sbq_nnue_sha256 GET "${sbq_nnue_catalog}" models "${sbq_nnue_name}" files "${sbq_nnue_name}.nnue")
    if(NOT sbq_nnue_name MATCHES "^[A-Za-z0-9_-]+$"
            OR NOT sbq_nnue_release_url MATCHES "^https://.+/$"
            OR NOT sbq_nnue_sha256 MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "Unexpected NNUE model entry in ${sbq_nnue_catalog_path}")
    endif()

    set(sbq_nnue_path "${CMAKE_BINARY_DIR}/shidare-nnue/${sbq_nnue_name}.nnue")
    # CACHE には、前の構成で Shidare が入れた既定の場所か、ここで入れた場所も残っている。どちらも利用者の指定では
    # ないので、採用中のモデルを取得する（採用モデルが替わったときも取得し直す）
    set(sbq_nnue_given "${SHIDARE_EVAL_SOURCE}")
    string(FIND "${sbq_nnue_given}" "${CMAKE_BINARY_DIR}/shidare-nnue/" sbq_nnue_own_position)
    if(sbq_nnue_own_position EQUAL 0
            OR sbq_nnue_given STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/Shidare/eval/shidare.nnue")
        set(sbq_nnue_given "")
    endif()
    if(sbq_nnue_given)
        set(sbq_nnue_path "${sbq_nnue_given}")
        if(NOT EXISTS "${sbq_nnue_path}")
            message(FATAL_ERROR "The NNUE model does not exist: ${sbq_nnue_path}")
        endif()
    else()
        set(sbq_nnue_url "${sbq_nnue_release_url}${sbq_nnue_name}.nnue")
        set(sbq_nnue_current "")
        if(EXISTS "${sbq_nnue_path}")
            file(SHA256 "${sbq_nnue_path}" sbq_nnue_current)
        endif()
        if(NOT sbq_nnue_current STREQUAL sbq_nnue_sha256)
            message(STATUS "Downloading the Shidare NNUE model: ${sbq_nnue_url}")
            file(DOWNLOAD "${sbq_nnue_url}" "${sbq_nnue_path}.part"
                TLS_VERIFY ON INACTIVITY_TIMEOUT 60 STATUS sbq_nnue_status)
            list(GET sbq_nnue_status 0 sbq_nnue_status_code)
            if(NOT sbq_nnue_status_code EQUAL 0)
                file(REMOVE "${sbq_nnue_path}.part")
                message(FATAL_ERROR "Could not download ${sbq_nnue_url}: ${sbq_nnue_status}")
            endif()
            file(RENAME "${sbq_nnue_path}.part" "${sbq_nnue_path}")
        endif()
    endif()

    file(SHA256 "${sbq_nnue_path}" sbq_nnue_actual)
    if(NOT sbq_nnue_actual STREQUAL sbq_nnue_sha256)
        message(FATAL_ERROR
            "SHA-256 mismatch for the NNUE model ${sbq_nnue_path}\n"
            "  expected ${sbq_nnue_sha256}\n"
            "  actual   ${sbq_nnue_actual}")
    endif()
    message(STATUS "Shidare NNUE model: ${sbq_nnue_path} (SHA-256 verified)")
    set(SHIDARE_EVAL_SOURCE "${sbq_nnue_path}" CACHE FILEPATH
        "NNUE model copied to eval/shidare.nnue next to the Shidare executable" FORCE)
elseif(NOT SHIDARE_EVAL_SOURCE OR NOT EXISTS "${SHIDARE_EVAL_SOURCE}")
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Shidare/eval/shidare.nnue")
        message(STATUS "Shidare will use its handcrafted evaluation (no NNUE model; -DFETCH_SHIDARE_NNUE=ON downloads it)")
    endif()
endif()
