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

add_executable(bfbc2_guest_memory_test EXCLUDE_FROM_ALL tests/bfbc2_guest_memory_test.cpp)
target_include_directories(bfbc2_guest_memory_test PRIVATE src)

add_executable(bfbc2_synthetic_input_test EXCLUDE_FROM_ALL tests/bfbc2_synthetic_input_test.cpp)
target_link_libraries(bfbc2_synthetic_input_test PRIVATE rex::runtime)

add_executable(bfbc2_ppc_fpscr_test EXCLUDE_FROM_ALL tests/bfbc2_ppc_fpscr_test.cpp)
target_link_libraries(bfbc2_ppc_fpscr_test PRIVATE rex::runtime)

add_executable(bfbc2_thread_fpscr_test EXCLUDE_FROM_ALL tests/bfbc2_thread_fpscr_test.cpp)
target_link_libraries(bfbc2_thread_fpscr_test PRIVATE rex::runtime)

add_executable(bfbc2_shared_memory_test EXCLUDE_FROM_ALL tests/bfbc2_shared_memory_test.cpp)
target_link_libraries(bfbc2_shared_memory_test PRIVATE rex::runtime)
if(WIN32)
    set_property(TARGET bfbc2_shared_memory_test APPEND PROPERTY
        LINK_DEPENDS "$<TARGET_FILE:rex::runtime>"
    )
    add_custom_command(TARGET bfbc2_shared_memory_test POST_BUILD
        COMMAND "$<$<BOOL:$<TARGET_RUNTIME_DLLS:bfbc2_shared_memory_test>>:${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:bfbc2_shared_memory_test>;$<TARGET_FILE_DIR:bfbc2_shared_memory_test>>"
        COMMAND_EXPAND_LISTS
    )
endif()

add_executable(bfbc2_readback_policy_test EXCLUDE_FROM_ALL tests/bfbc2_readback_policy_test.cpp)
target_link_libraries(bfbc2_readback_policy_test PRIVATE rex::runtime)

add_executable(bfbc2_texture_override_test EXCLUDE_FROM_ALL tests/bfbc2_texture_override_test.cpp)
target_link_libraries(bfbc2_texture_override_test PRIVATE rex::runtime)
if(WIN32)
    set_property(TARGET bfbc2_texture_override_test APPEND PROPERTY
        LINK_DEPENDS "$<TARGET_FILE:rex::runtime>"
    )
    add_custom_command(TARGET bfbc2_texture_override_test POST_BUILD
        COMMAND "$<$<BOOL:$<TARGET_RUNTIME_DLLS:bfbc2_texture_override_test>>:${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:bfbc2_texture_override_test>;$<TARGET_FILE_DIR:bfbc2_texture_override_test>>"
        COMMAND_EXPAND_LISTS
    )
endif()

add_executable(bfbc2_texture_invalidation_test EXCLUDE_FROM_ALL tests/bfbc2_texture_invalidation_test.cpp)
target_link_libraries(bfbc2_texture_invalidation_test PRIVATE rex::runtime)
if(TARGET xxHash::xxhash)
    target_link_libraries(bfbc2_texture_invalidation_test PRIVATE xxHash::xxhash)
endif()
if(WIN32)
    set_property(TARGET bfbc2_texture_invalidation_test APPEND PROPERTY
        LINK_DEPENDS "$<TARGET_FILE:rex::runtime>"
    )
    add_custom_command(TARGET bfbc2_texture_invalidation_test POST_BUILD
        COMMAND "$<$<BOOL:$<TARGET_RUNTIME_DLLS:bfbc2_texture_invalidation_test>>:${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:bfbc2_texture_invalidation_test>;$<TARGET_FILE_DIR:bfbc2_texture_invalidation_test>>"
        COMMAND_EXPAND_LISTS
    )
endif()

if(WIN32)
    add_executable(bfbc2_d3d12_fence_test EXCLUDE_FROM_ALL tests/bfbc2_d3d12_fence_test.cpp)
    target_link_libraries(bfbc2_d3d12_fence_test PRIVATE rex::runtime d3d12 dxgi)

    add_executable(bfbc2_d3d12_texture_override_test EXCLUDE_FROM_ALL tests/bfbc2_d3d12_texture_override_test.cpp)
    target_link_libraries(bfbc2_d3d12_texture_override_test PRIVATE rex::runtime d3d12 dxgi d3dcompiler)
    set_property(TARGET bfbc2_d3d12_texture_override_test APPEND PROPERTY
        LINK_DEPENDS "$<TARGET_FILE:rex::runtime>"
    )
    add_custom_command(TARGET bfbc2_d3d12_texture_override_test POST_BUILD
        COMMAND "$<$<BOOL:$<TARGET_RUNTIME_DLLS:bfbc2_d3d12_texture_override_test>>:${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:bfbc2_d3d12_texture_override_test>;$<TARGET_FILE_DIR:bfbc2_d3d12_texture_override_test>>"
        COMMAND_EXPAND_LISTS
    )
endif()
