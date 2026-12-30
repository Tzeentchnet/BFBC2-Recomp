# BFBC2 Recomp on the official ReXGlue SDK.
#
# The build that players use is still the one in the folder above. This one
# replaces it once it does everything that one does; see
# docs/Implementation/OfficialSdk.md.

cmake_minimum_required(VERSION 3.25)
project(bfbc2_recomp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(rexglue 0.16.1 REQUIRED CONFIG)
rexglue_project(bfbc2_recomp OUTPUT_DIR generated/default)

# Code without any SDK in it, shared by both builds.
set(BFBC2_SHARED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src")
add_library(bfbc2_shared STATIC
    "${BFBC2_SHARED_DIR}/bfbc2_fbrb.cpp"
    "${BFBC2_SHARED_DIR}/bfbc2_game_settings.cpp"
    "${BFBC2_SHARED_DIR}/bfbc2_gzip.cpp"
    "${BFBC2_SHARED_DIR}/bfbc2_merged_package.cpp"
    "${BFBC2_SHARED_DIR}/bfbc2_package_plan.cpp"
    "${BFBC2_SHARED_DIR}/bfbc2_save_import.cpp"
)
target_include_directories(bfbc2_shared PUBLIC "${BFBC2_SHARED_DIR}")

set(BFBC2_HOST_SOURCES
    src/game_files.cpp
    src/main.cpp
    src/settings.cpp
)
if(WIN32)
    add_executable(bfbc2_recomp WIN32
        ${BFBC2_HOST_SOURCES}
        "${BFBC2_SHARED_DIR}/bfbc2_utf8.manifest"
    )
else()
    add_executable(bfbc2_recomp ${BFBC2_HOST_SOURCES})
endif()
rexglue_setup_target(bfbc2_recomp)
target_link_libraries(bfbc2_recomp PRIVATE bfbc2_shared)

# These hooks replace functions of Game.xex, so they are part of its module.
# Code generation defines the module. A first build does that and then
# configures again.
if(TARGET bfbc2_recomp_Game)
    target_sources(bfbc2_recomp_Game PRIVATE src/game_hooks.cpp)
    target_include_directories(bfbc2_recomp_Game PRIVATE "${BFBC2_SHARED_DIR}")
endif()
