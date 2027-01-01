cmake_minimum_required(VERSION 3.22.1)
project(kirby_recomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(KIRBY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

# Build SDL2
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/jni/SDL2 SDL2_build)

# Definitions
option(KIRBY_ROM_REV1 "Build for Kirby's Adventure (USA) (Rev 1 / PRG1)" OFF)

add_definitions(
    -D_GNU_SOURCE
    -DNESRECOMP_SPLIT_PARTS_EXTERNAL
    -DNESRECOMP_ENABLE_MODS=0
    -DNESRECOMP_TRACE=0
    -DNESRECOMP_POSTMORTEM_RINGS=0
    -D__ANDROID__
)
if(KIRBY_ROM_REV1)
    add_definitions(-DKIRBY_ROM_REV1=1)
endif()

add_compile_options(
    -O2
)

# Includes
include_directories(
    ${KIRBY_ROOT}
    ${KIRBY_ROOT}/generated
    ${KIRBY_ROOT}/nesrecomp/runner/include
    ${KIRBY_ROOT}/nesrecomp/runner/src
    ${KIRBY_ROOT}/nesrecomp/recompiler/src
    ${CMAKE_CURRENT_SOURCE_DIR}/jni/SDL2/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main/jni
)

# Source files
set(RUNNER_SRCS
    ${KIRBY_ROOT}/nesrecomp/runner/src/main_runner.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/nes_video.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/runtime.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/recomp_stack.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/ppu_renderer.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/ppu_dot.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/apu.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/mod_audio.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/mapper.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/logger.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/input_script.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/savestate.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/rollback/nes_rb_state.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/rollback/nes_rb_probe.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/rollback/nes_session_config.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/save_ram.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/config.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/overlay_menu.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/launcher.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/crc32.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/coroutine.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/interp.c
    ${KIRBY_ROOT}/nesrecomp/recompiler/src/cpu6502_decoder.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/keybinds.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/controller.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/override_chr.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/chr_codec.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/hdpack.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/audio_shadow.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/apu_shadow.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/color_lut.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/voxel_renderer.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/pillarbox_border.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/voxel_screen_profile.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/foreign_controller.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/mod_function_hooks.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/mod_savestate.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/debug_server_stub.c
)

set(GAME_SRCS
    ${KIRBY_ROOT}/extras.c
    ${KIRBY_ROOT}/kirby_column_oracle.c
    ${KIRBY_ROOT}/kirby_widescreen_renderer.c
    ${KIRBY_ROOT}/kirby_sprite_interpolator.c
    ${KIRBY_ROOT}/kirby_reflections.c
    ${KIRBY_ROOT}/kirby_emissive_lights.c
    ${KIRBY_ROOT}/kirby_env_effects.c
    ${KIRBY_ROOT}/kirby_ability_colors.c
    ${KIRBY_ROOT}/kirby_animated_stars.c
    ${KIRBY_ROOT}/kirby_wide_actors.c
    ${KIRBY_ROOT}/kirby_spatial_sfx.c
    ${KIRBY_ROOT}/kirby_jump_assist.c
    ${KIRBY_ROOT}/kirby_ability_retention.c
    ${KIRBY_ROOT}/generated/kirby_dispatch.c
)

# Aggressive per-file optimization for hot CPU/APU/PPU and 240p post-processing loops (matches Makefile Stage 7 -O3)
set_source_files_properties(
    ${KIRBY_ROOT}/kirby_emissive_lights.c
    ${KIRBY_ROOT}/kirby_env_effects.c
    ${KIRBY_ROOT}/kirby_ability_colors.c
    ${KIRBY_ROOT}/kirby_animated_stars.c
    ${KIRBY_ROOT}/kirby_widescreen_renderer.c
    ${KIRBY_ROOT}/kirby_reflections.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/apu.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/runtime.c
    ${KIRBY_ROOT}/nesrecomp/runner/src/ppu_renderer.c
    PROPERTIES COMPILE_OPTIONS "-O3"
)

file(GLOB BANK_SRCS "${KIRBY_ROOT}/generated/kirby_full_bank*.c")

set(ALL_SRCS
    ${RUNNER_SRCS}
    ${GAME_SRCS}
    ${KIRBY_ROOT}/generated/kirby_full.c
    ${BANK_SRCS}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main/jni/kirby_android_bridge.c
)

# Restrict permissive flags strictly to NESRecomp-generated C translation units.
# Generated bank bodies and cold interpreter wrappers (kirby_full.c) use -O0 for
# fast builds with negligible runtime impact; hot rendering/runtime loops stay -O2/-O3.
set_source_files_properties(
    ${KIRBY_ROOT}/generated/kirby_dispatch.c
    PROPERTIES COMPILE_OPTIONS "-Wno-implicit-function-declaration;-Wno-implicit-int"
)
set_source_files_properties(
    ${KIRBY_ROOT}/generated/kirby_full.c
    ${BANK_SRCS}
    PROPERTIES COMPILE_OPTIONS "-O0;-Wno-implicit-function-declaration;-Wno-implicit-int"
)

execute_process(
    COMMAND bash ${KIRBY_ROOT}/apply_patches.sh --quiet
    WORKING_DIRECTORY ${KIRBY_ROOT}
    RESULT_VARIABLE PATCH_RES
)
if(NOT PATCH_RES EQUAL 0)
    message(FATAL_ERROR "apply_patches.sh failed with exit code ${PATCH_RES}")
endif()

add_library(main SHARED ${ALL_SRCS})

target_link_libraries(main
    SDL2
    android
    log
    m
)
