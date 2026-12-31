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

# FSR 1 in the presenter (docs/Implementation/Upscaling.md).
set(REXGLUE_ENABLE_SPATIAL_FSR ON)
include(generated/rexglue.cmake)

option(BFBC2_ENABLE_REGPU "Build the experimental ReGPU graphics system (Windows AMD64, D3D12)" OFF)
if(BFBC2_ENABLE_REGPU)
    include(cmake/bfbc2_regpu.cmake)
endif()

option(BFBC2_ENABLE_FSR "Fetch AMD's FSR SDK for upscaling with FSR 3.1 and FSR 4 (Windows x64)" ON)
if(BFBC2_ENABLE_FSR)
    include(cmake/bfbc2_fidelityfx.cmake)
endif()

add_library(bfbc2_formats STATIC
    src/bfbc2_dbx.cpp
    src/bfbc2_fbrb.cpp
    src/bfbc2_gzip.cpp
    src/bfbc2_mesh_data.cpp
    src/bfbc2_shader_database.cpp
    src/bfbc2_xenon_texture.cpp
)
target_include_directories(bfbc2_formats PUBLIC src)

set(BFBC2_RECOMP_SOURCES
    src/bfbc2_draw_coverage.cpp
    src/bfbc2_frame_capture.cpp
    src/bfbc2_frontend_settings.cpp
    src/bfbc2_game_settings.cpp
    src/bfbc2_gameplay_test.cpp
    src/bfbc2_live_settings.cpp
    src/bfbc2_measurement_digest.cpp
    src/bfbc2_measurement_report.cpp
    src/bfbc2_merged_package.cpp
    src/bfbc2_native_content.cpp
    src/bfbc2_native_renderer.cpp
    src/bfbc2_package_manifest.cpp
    src/bfbc2_package_plan.cpp
    src/bfbc2_pass_census.cpp
    src/bfbc2_read_only_device.cpp
    src/bfbc2_regpu_settings.cpp
    src/bfbc2_scene_frame.cpp
    src/bfbc2_scene_snapshot.cpp
    src/bfbc2_session_report.cpp
    src/bfbc2_settings_dialog.cpp
    src/bfbc2_shader_loading_screen.cpp
    src/bfbc2_shader_precompile.cpp
    src/bfbc2_static_scene.cpp
    src/bfbc2_survey.cpp
    src/bfbc2_undergrowth.cpp
    src/bfbc2_upscaler.cpp
    src/bfbc2_view_settings.cpp
    src/bfbc2_xenos_camera.cpp
    src/main.cpp
)
if(WIN32)
    list(APPEND BFBC2_RECOMP_SOURCES
        src/bfbc2_host_diagnostics.cpp
        src/bfbc2_dpi.manifest
        src/bfbc2_utf8.manifest
    )
endif()

if(WIN32)
    add_executable(bfbc2_recomp WIN32 ${BFBC2_RECOMP_SOURCES})
else()
    add_executable(bfbc2_recomp ${BFBC2_RECOMP_SOURCES})
endif()

rexglue_setup_target(bfbc2_recomp)
target_link_libraries(bfbc2_recomp PRIVATE bfbc2_formats)

# Named in the runtime log, so a player's report identifies the build. Read
# when CMake configures, so tag a release before configuring its build. The SDK
# always has its patches applied, so only another SDK commit counts as dirty.
set(BFBC2_VERSION "unknown")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}"
            -c submodule.third_party/rexglue-sdk.ignore=dirty
            describe --tags --always --dirty
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE BFBC2_GIT_DESCRIBE
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(BFBC2_GIT_DESCRIBE)
        set(BFBC2_VERSION "${BFBC2_GIT_DESCRIBE}")
    endif()
endif()
set_source_files_properties(src/bfbc2_session_report.cpp PROPERTIES
    COMPILE_DEFINITIONS "BFBC2_VERSION=\"${BFBC2_VERSION}\""
)

# RecompLauncher reads recomplauncher.json from beside the executable, so every
# build folder (and any release packaged from it) carries the current copy.
add_custom_target(bfbc2_recomplauncher_manifest ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/recomplauncher.json"
        "$<TARGET_FILE_DIR:bfbc2_recomp>/recomplauncher.json"
    COMMENT "Copying recomplauncher.json beside bfbc2_recomp"
    VERBATIM
)
if(WIN32)
    target_link_libraries(bfbc2_recomp PRIVATE dxgi)
endif()

if(BFBC2_HAS_FSR)
    target_sources(bfbc2_recomp PRIVATE
        src/bfbc2_upscaler_d3d12.cpp
        src/bfbc2_upscaler_fsr.cpp
        src/bfbc2_upscaler_vulkan.cpp
    )
    target_include_directories(bfbc2_recomp PRIVATE
        "${BFBC2_FSR_INCLUDE_DIR}/api/include"
        "${BFBC2_FSR_INCLUDE_DIR}/upscalers/include"
    )
    target_compile_definitions(bfbc2_recomp PRIVATE BFBC2_HAS_FSR=1)
    # The SDK's Vulkan headers need the header of RenderDoc.
    target_link_libraries(bfbc2_recomp PRIVATE d3d12 d3dcompiler renderdoc)
    add_custom_command(TARGET bfbc2_recomp POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            ${BFBC2_FSR_DLLS} "$<TARGET_FILE_DIR:bfbc2_recomp>"
        VERBATIM
    )
endif()

if(BFBC2_ENABLE_REGPU)
    target_sources(bfbc2_recomp PRIVATE src/bfbc2_regpu_graphics_system.cpp)
    target_link_libraries(bfbc2_recomp PRIVATE regpu)
    target_compile_definitions(bfbc2_recomp PRIVATE
        BFBC2_HAS_REGPU=1
        BFBC2_REGPU_REVISION="${BFBC2_REGPU_REVISION}"
        BFBC2_REGPU_CACHE_REVISION="${BFBC2_REGPU_CACHE_REVISION}"
        BFBC2_REGPU_STOP_LIFECYCLE=$<BOOL:${BFBC2_REGPU_STOP_LIFECYCLE}>
    )
    # ReGPU loads d3dcompiler_47.dll from beside the executable first (its
    # REGPU_D3DCOMPILER cache path). Packaging is decided in R10.
    if(BFBC2_REGPU_D3DCOMPILER)
        add_custom_command(TARGET bfbc2_recomp POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${BFBC2_REGPU_D3DCOMPILER}" "$<TARGET_FILE_DIR:bfbc2_recomp>"
        )
    endif()
endif()

if(WIN32)
    add_executable(bfbc2_launcher WIN32
        src/bfbc2_launcher.cpp
        src/bfbc2_launcher_config.cpp
        src/bfbc2_utf8.manifest
    )
    target_include_directories(bfbc2_launcher PRIVATE src)
    target_link_libraries(bfbc2_launcher PRIVATE
        tomlplusplus
        comctl32
        ole32
        shell32
    )
    target_compile_definitions(bfbc2_launcher PRIVATE UNICODE _UNICODE)
endif()

if(WIN32 AND TARGET xxHash::xxhash)
    target_link_libraries(bfbc2_recomp PRIVATE xxHash::xxhash)
endif()

if(WIN32 AND TARGET rexruntime)
    set_property(TARGET bfbc2_recomp APPEND PROPERTY
        LINK_DEPENDS "$<TARGET_FILE:rexruntime>"
    )
endif()

add_executable(bfbc2_survey_test EXCLUDE_FROM_ALL tests/bfbc2_survey_test.cpp)
target_include_directories(bfbc2_survey_test PRIVATE src)

add_executable(bfbc2_view_options_test EXCLUDE_FROM_ALL tests/bfbc2_view_options_test.cpp)
target_include_directories(bfbc2_view_options_test PRIVATE src)

add_executable(bfbc2_regpu_settings_test EXCLUDE_FROM_ALL
    tests/bfbc2_regpu_settings_test.cpp
    src/bfbc2_regpu_settings.cpp
)
target_include_directories(bfbc2_regpu_settings_test PRIVATE src)

add_executable(bfbc2_measurement_digest_test EXCLUDE_FROM_ALL
    tests/bfbc2_measurement_digest_test.cpp
    src/bfbc2_measurement_digest.cpp
    src/bfbc2_measurement_report.cpp
)
target_include_directories(bfbc2_measurement_digest_test PRIVATE src)
target_link_libraries(bfbc2_measurement_digest_test PRIVATE rex::runtime)
if(WIN32)
    target_sources(bfbc2_measurement_digest_test PRIVATE src/bfbc2_host_diagnostics.cpp)
    target_link_libraries(bfbc2_measurement_digest_test PRIVATE dxgi)
endif()

add_executable(bfbc2_intro_skip_test EXCLUDE_FROM_ALL tests/bfbc2_intro_skip_test.cpp)
target_include_directories(bfbc2_intro_skip_test PRIVATE src)

add_executable(bfbc2_checkpoint_save_gate_test EXCLUDE_FROM_ALL
    tests/bfbc2_checkpoint_save_gate_test.cpp
)
target_include_directories(bfbc2_checkpoint_save_gate_test PRIVATE src)

add_executable(bfbc2_normal_menu_gate_test EXCLUDE_FROM_ALL
    tests/bfbc2_normal_menu_gate_test.cpp
)
target_include_directories(bfbc2_normal_menu_gate_test PRIVATE src)

add_executable(bfbc2_frontend_settings_test EXCLUDE_FROM_ALL
    tests/bfbc2_frontend_settings_test.cpp
    src/bfbc2_frontend_settings.cpp
    src/bfbc2_game_settings.cpp
    src/bfbc2_read_only_device.cpp
)
target_include_directories(bfbc2_frontend_settings_test PRIVATE src)
target_link_libraries(bfbc2_frontend_settings_test PRIVATE rex::runtime)

add_executable(bfbc2_package_plan_test EXCLUDE_FROM_ALL
    tests/bfbc2_package_plan_test.cpp
    src/bfbc2_merged_package.cpp
    src/bfbc2_package_plan.cpp
)
target_link_libraries(bfbc2_package_plan_test PRIVATE bfbc2_formats)

add_executable(bfbc2_save_import_test EXCLUDE_FROM_ALL
    tests/bfbc2_save_import_test.cpp
    src/bfbc2_save_import.cpp
)
target_include_directories(bfbc2_save_import_test PRIVATE src)

add_executable(bfbc2_native_renderer_test EXCLUDE_FROM_ALL tests/bfbc2_native_renderer_test.cpp)
target_include_directories(bfbc2_native_renderer_test PRIVATE src)

add_executable(bfbc2_scene_snapshot_test EXCLUDE_FROM_ALL
    tests/bfbc2_scene_snapshot_test.cpp
    src/bfbc2_scene_snapshot.cpp
)
target_include_directories(bfbc2_scene_snapshot_test PRIVATE src)

add_executable(bfbc2_xenos_camera_test EXCLUDE_FROM_ALL
    tests/bfbc2_xenos_camera_test.cpp
    src/bfbc2_xenos_camera.cpp
)
target_include_directories(bfbc2_xenos_camera_test PRIVATE src)

add_executable(bfbc2_scene_frame_test EXCLUDE_FROM_ALL
    tests/bfbc2_scene_frame_test.cpp
    src/bfbc2_scene_frame.cpp
)
target_include_directories(bfbc2_scene_frame_test PRIVATE src
    third_party/rexglue-sdk/include)

add_executable(bfbc2_scene_draw_matcher_test EXCLUDE_FROM_ALL
    tests/bfbc2_scene_draw_matcher_test.cpp
    src/bfbc2_scene_frame.cpp
)
target_include_directories(bfbc2_scene_draw_matcher_test PRIVATE src
    third_party/rexglue-sdk/include)

add_executable(bfbc2_pass_census_test EXCLUDE_FROM_ALL
    tests/bfbc2_pass_census_test.cpp
    src/bfbc2_pass_census.cpp
)
target_include_directories(bfbc2_pass_census_test PRIVATE src)

add_executable(bfbc2_draw_coverage_test EXCLUDE_FROM_ALL
    tests/bfbc2_draw_coverage_test.cpp
    src/bfbc2_draw_coverage.cpp
)
target_include_directories(bfbc2_draw_coverage_test PRIVATE src)

add_executable(bfbc2_native_content_test EXCLUDE_FROM_ALL
    tests/bfbc2_native_content_test.cpp
    src/bfbc2_native_content.cpp
)
target_link_libraries(bfbc2_native_content_test PRIVATE bfbc2_formats)
target_include_directories(bfbc2_native_content_test PRIVATE src)

add_executable(bfbc2_static_scene_test EXCLUDE_FROM_ALL
    tests/bfbc2_static_scene_test.cpp
    src/bfbc2_static_scene.cpp
)
target_link_libraries(bfbc2_static_scene_test PRIVATE bfbc2_formats)
target_include_directories(bfbc2_static_scene_test PRIVATE src)

add_executable(bfbc2_fbrb_test EXCLUDE_FROM_ALL tests/bfbc2_fbrb_test.cpp)
target_link_libraries(bfbc2_fbrb_test PRIVATE bfbc2_formats)

add_executable(bfbc2_dbx_test EXCLUDE_FROM_ALL tests/bfbc2_dbx_test.cpp)
target_link_libraries(bfbc2_dbx_test PRIVATE bfbc2_formats)

add_executable(bfbc2_mesh_data_test EXCLUDE_FROM_ALL tests/bfbc2_mesh_data_test.cpp)
target_link_libraries(bfbc2_mesh_data_test PRIVATE bfbc2_formats)

add_executable(bfbc2_shader_database_test EXCLUDE_FROM_ALL
    tests/bfbc2_shader_database_test.cpp
)
target_link_libraries(bfbc2_shader_database_test PRIVATE bfbc2_formats)

add_executable(bfbc2_shader_precompile_test EXCLUDE_FROM_ALL
    tests/bfbc2_shader_precompile_test.cpp
    src/bfbc2_shader_precompile.cpp
)
target_link_libraries(bfbc2_shader_precompile_test PRIVATE bfbc2_formats rex::runtime)

# Builds the pipeline list that Package-Release.ps1 adds to a release.
add_executable(bfbc2_pipeline_list_tool EXCLUDE_FROM_ALL
    src/bfbc2_pipeline_list_tool.cpp
    src/bfbc2_shader_precompile.cpp
)
target_link_libraries(bfbc2_pipeline_list_tool PRIVATE bfbc2_formats rex::runtime)
if(TARGET xxHash::xxhash)
    target_link_libraries(bfbc2_shader_precompile_test PRIVATE xxHash::xxhash)
    target_link_libraries(bfbc2_pipeline_list_tool PRIVATE xxHash::xxhash)
endif()

add_executable(bfbc2_xenon_texture_test EXCLUDE_FROM_ALL tests/bfbc2_xenon_texture_test.cpp)
target_link_libraries(bfbc2_xenon_texture_test PRIVATE bfbc2_formats)

add_executable(bfbc2_guest_memory_test EXCLUDE_FROM_ALL tests/bfbc2_guest_memory_test.cpp)
target_include_directories(bfbc2_guest_memory_test PRIVATE src)

add_executable(bfbc2_synthetic_input_test EXCLUDE_FROM_ALL tests/bfbc2_synthetic_input_test.cpp)
target_link_libraries(bfbc2_synthetic_input_test PRIVATE rex::runtime)
target_include_directories(bfbc2_synthetic_input_test PRIVATE src)

add_executable(bfbc2_mnk_input_test EXCLUDE_FROM_ALL tests/bfbc2_mnk_input_test.cpp)
target_link_libraries(bfbc2_mnk_input_test PRIVATE rex::runtime)

add_executable(bfbc2_gamepad_menu_test EXCLUDE_FROM_ALL tests/bfbc2_gamepad_menu_test.cpp)
target_include_directories(bfbc2_gamepad_menu_test PRIVATE src)
target_link_libraries(bfbc2_gamepad_menu_test PRIVATE rex::runtime)

add_executable(bfbc2_launcher_config_test EXCLUDE_FROM_ALL
    tests/bfbc2_launcher_config_test.cpp
    src/bfbc2_launcher_config.cpp
)
if(WIN32)
    target_sources(bfbc2_launcher_config_test PRIVATE src/bfbc2_utf8.manifest)
endif()
target_include_directories(bfbc2_launcher_config_test PRIVATE src)
target_link_libraries(bfbc2_launcher_config_test PRIVATE tomlplusplus)

add_executable(bfbc2_live_settings_test EXCLUDE_FROM_ALL
    tests/bfbc2_live_settings_test.cpp
    src/bfbc2_live_settings.cpp
)
target_include_directories(bfbc2_live_settings_test PRIVATE src)
target_link_libraries(bfbc2_live_settings_test PRIVATE rex::runtime)

add_executable(bfbc2_session_report_test EXCLUDE_FROM_ALL
    tests/bfbc2_session_report_test.cpp
    src/bfbc2_session_report.cpp
)
target_include_directories(bfbc2_session_report_test PRIVATE src)
target_link_libraries(bfbc2_session_report_test PRIVATE rex::runtime)
if(WIN32)
    target_link_libraries(bfbc2_session_report_test PRIVATE dxgi)
endif()

add_executable(bfbc2_storage_result_lookup_test EXCLUDE_FROM_ALL
    tests/bfbc2_storage_result_lookup_test.cpp
)
target_include_directories(bfbc2_storage_result_lookup_test PRIVATE src)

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
