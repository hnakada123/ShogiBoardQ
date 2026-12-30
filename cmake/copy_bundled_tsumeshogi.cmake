# 同梱の詰将棋問題集（data/tsumeshogi/tsume_<手数>ply_1000_<日付>.txt）を DEST_DIR へ同期コピーする。
# 使用方法: cmake -DSOURCE_DIR=<src> -DDEST_DIR=<dst> -P cmake/copy_bundled_tsumeshogi.cmake

cmake_minimum_required(VERSION 3.16...3.28)

if(NOT DEFINED SOURCE_DIR OR NOT DEFINED DEST_DIR OR "${SOURCE_DIR}" STREQUAL "" OR "${DEST_DIR}" STREQUAL "")
    message(FATAL_ERROR "SOURCE_DIR and DEST_DIR must be defined and non-empty")
endif()
if(EXISTS "${DEST_DIR}" AND (IS_SYMLINK "${DEST_DIR}" OR NOT IS_DIRECTORY "${DEST_DIR}"))
    message(FATAL_ERROR "DEST_DIR must not be a symlink or regular file: ${DEST_DIR}")
endif()

file(GLOB _files RELATIVE "${SOURCE_DIR}" "${SOURCE_DIR}/tsume_*ply_1000_*.txt")
if(NOT _files)
    message(FATAL_ERROR "No bundled tsume collections found in SOURCE_DIR=${SOURCE_DIR}")
endif()
file(MAKE_DIRECTORY "${DEST_DIR}")
foreach(_file IN LISTS _files)
    # 監査記録はファイル全体のハッシュで照らすので、改行も含めて同じ内容のまま写す
    configure_file("${SOURCE_DIR}/${_file}" "${DEST_DIR}/${_file}" COPYONLY)
endforeach()

# 差し替えた古い問題集を残さない（問題集の名前のものだけを消す）
file(GLOB _existing RELATIVE "${DEST_DIR}" "${DEST_DIR}/tsume_*ply_1000_*.txt")
foreach(_file IN LISTS _existing)
    if(NOT _file IN_LIST _files)
        file(REMOVE "${DEST_DIR}/${_file}")
    endif()
endforeach()
