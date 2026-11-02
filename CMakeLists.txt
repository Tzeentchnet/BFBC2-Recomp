# bfbc2_recomp - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(bfbc2_recomp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    add_compile_options(-msse4.1)
endif()

include(generated/rexglue.cmake)

set(BFBC2_RECOMP_SOURCES
    src/bfbc2_gzip.cpp
    src/bfbc2_gameplay_test.cpp
    src/bfbc2_package_manifest.cpp
    src/main.cpp
)

if(WIN32)
    add_executable(bfbc2_recomp WIN32 ${BFBC2_RECOMP_SOURCES})
else()
    add_executable(bfbc2_recomp ${BFBC2_RECOMP_SOURCES})
endif()

rexglue_setup_target(bfbc2_recomp)

if(WIN32 AND TARGET xxHash::xxhash)
    target_link_libraries(bfbc2_recomp PRIVATE xxHash::xxhash)
endif()

if(WIN32 AND TARGET rexruntime)
    set_property(TARGET bfbc2_recomp APPEND PROPERTY
        LINK_DEPENDS "$<TARGET_FILE:rexruntime>"
    )
endif()

add_executable(bfbc2_intro_skip_test EXCLUDE_FROM_ALL tests/bfbc2_intro_skip_test.cpp)
target_include_directories(bfbc2_intro_skip_test PRIVATE src)

add_executable(bfbc2_synthetic_input_test EXCLUDE_FROM_ALL tests/bfbc2_synthetic_input_test.cpp)
target_link_libraries(bfbc2_synthetic_input_test PRIVATE rex::runtime)

add_executable(bfbc2_ppc_fpscr_test EXCLUDE_FROM_ALL tests/bfbc2_ppc_fpscr_test.cpp)
target_link_libraries(bfbc2_ppc_fpscr_test PRIVATE rex::runtime)

add_executable(bfbc2_thread_fpscr_test EXCLUDE_FROM_ALL tests/bfbc2_thread_fpscr_test.cpp)
target_link_libraries(bfbc2_thread_fpscr_test PRIVATE rex::runtime)
