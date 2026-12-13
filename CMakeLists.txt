# DensityGraph — CMakeLists.txt
# 対象: Beat Saber 1.40.8_7379 / Quest (Android, arm64) / C++20
# 成果物: libdensitygraph.so
#
# LiveBoard で実証済みの組み立て方をそのまま使う:
#   - qpm restore がプロジェクト直下に作る qpm_defines.cmake と extern.cmake を読む
#   - beatsaber-hook の inline-hook ソースを自前で一緒に組み立てる
#   - ID/VERSION のマクロは include の後に固定する (qpm_defines が上書きするため)

cmake_minimum_required(VERSION 3.21)
project(densitygraph)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED MOD_ID)
    set(MOD_ID "densitygraph")
endif()
if(NOT DEFINED MOD_VERSION)
    set(MOD_VERSION "1.0.0")
endif()

add_library(densitygraph SHARED
    src/main.cpp
)

target_include_directories(densitygraph PRIVATE
    include
    ${CMAKE_CURRENT_SOURCE_DIR}/extern/includes
)

# 依存 (beatsaber-hook / bs-cordl / scotland2 / custom-types / lapiz など) の設定。
#   - qpm_defines.cmake: COMPILE_ID や EXTERN_DIR を決める (先に読む)
#   - extern.cmake: 全依存の include パスと extern/libs の .so のリンク
include(${CMAKE_CURRENT_SOURCE_DIR}/qpm_defines.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/extern.cmake)

# beatsaber-hook の土台関数 (A64HookFunction など) は libbeatsaber-hook.so に
# 入っていないので、公式テンプレートと同じく inline-hook のソースを一緒に組み立てる。
# フックは使わないが、beatsaber-hook のユーティリティ経由で
# 参照される可能性があるため LiveBoard と同じ形にしておく。
RECURSE_FILES(src_inline_hook_c ${EXTERN_DIR}/includes/beatsaber-hook/shared/inline-hook/*.c)
RECURSE_FILES(src_inline_hook_cpp ${EXTERN_DIR}/includes/beatsaber-hook/shared/inline-hook/*.cpp)
target_sources(densitygraph PRIVATE ${src_inline_hook_c} ${src_inline_hook_cpp})

# qpm_defines.cmake が MOD_ID を "DensityGraph" (名前由来) に上書きするので、
# mod の id はここで小文字に固定し直す。
# 名前は DG_ID / DG_VERSION にすること: ID というマクロ名は fmt のヘッダー内の
# テンプレート引数名と衝突する (LiveBoard で 2026-12-06 実機確認)。
target_compile_definitions(densitygraph PRIVATE
    DG_ID="densitygraph"
    DG_VERSION="1.0.0"
)

# Android 標準のログ (logcat) 用ライブラリだけリンクする。
target_link_libraries(densitygraph PRIVATE log)

# extern.cmake は extern/libs の .so を全部リンクする (debug 版も含む)。
# 実機に無い debug 版への依存が .so に残ると mod が読み込まれなくなるので、
# 実際に使っているものだけ依存に残す。
target_link_options(densitygraph PRIVATE -Wl,--as-needed)

# 出力名を libdensitygraph.so にする (mod.json の lateModFiles と一致させる)。
set_target_properties(densitygraph PROPERTIES
    OUTPUT_NAME "densitygraph"
    PREFIX "lib"
    SUFFIX ".so"
)
