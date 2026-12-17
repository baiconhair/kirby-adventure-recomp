CC ?= gcc
CFLAGS ?= -O2 -std=c11 -D_GNU_SOURCE \
          -DNESRECOMP_ENABLE_MODS=0 \
          -DNESRECOMP_TRACE=0 \
          -DNESRECOMP_POSTMORTEM_RINGS=0

# Permissive flags restricted strictly to NESRecomp-generated C translation units
GENERATED_CFLAGS := -Wno-implicit-function-declaration -Wno-implicit-int

# Selective LTO and PGO: applied only to RUNNER_SRCS and GAME_SRCS
# to prevent linker RAM exhaustion and compilation blowup on the 102 bank object files.
LTO_FLAGS ?= -flto=auto
PGO_FLAGS ?=

CFLAGS_LTO   := $(CFLAGS) $(LTO_FLAGS) $(PGO_FLAGS)
CFLAGS_NOLTO := $(CFLAGS) $(GENERATED_CFLAGS)

GEN_DIR ?= generated
OBJ_DIR ?= build/obj

INCLUDES := -I. \
            -I$(GEN_DIR) \
            -Inesrecomp/runner/include \
            -Inesrecomp/runner/src \
            -Inesrecomp/recompiler/src \
            -Inesrecomp/runner/external/SDL2/include

LIBS := -l:libSDL2-2.0.so.0 -lm -lpthread

RUNNER_SRCS := \
    nesrecomp/runner/src/main_runner.c \
    nesrecomp/runner/src/nes_video.c \
    nesrecomp/runner/src/runtime.c \
    nesrecomp/runner/src/recomp_stack.c \
    nesrecomp/runner/src/ppu_renderer.c \
    nesrecomp/runner/src/ppu_dot.c \
    nesrecomp/runner/src/apu.c \
    nesrecomp/runner/src/mod_audio.c \
    nesrecomp/runner/src/mapper.c \
    nesrecomp/runner/src/logger.c \
    nesrecomp/runner/src/input_script.c \
    nesrecomp/runner/src/savestate.c \
    nesrecomp/runner/src/rollback/nes_rb_state.c \
    nesrecomp/runner/src/rollback/nes_rb_probe.c \
    nesrecomp/runner/src/rollback/nes_session_config.c \
    nesrecomp/runner/src/save_ram.c \
    nesrecomp/runner/src/config.c \
    nesrecomp/runner/src/launcher.c \
    nesrecomp/runner/src/crc32.c \
    nesrecomp/runner/src/coroutine.c \
    nesrecomp/runner/src/interp.c \
    nesrecomp/recompiler/src/cpu6502_decoder.c \
    nesrecomp/runner/src/keybinds.c \
    nesrecomp/runner/src/controller.c \
    nesrecomp/runner/src/override_chr.c \
    nesrecomp/runner/src/chr_codec.c \
    nesrecomp/runner/src/hdpack.c \
    nesrecomp/runner/src/audio_shadow.c \
    nesrecomp/runner/src/apu_shadow.c \
    nesrecomp/runner/src/color_lut.c \
    nesrecomp/runner/src/voxel_renderer.c \
    nesrecomp/runner/src/voxel_screen_profile.c \
    nesrecomp/runner/src/foreign_controller.c \
    nesrecomp/runner/src/mod_function_hooks.c \
    nesrecomp/runner/src/mod_savestate.c \
    nesrecomp/runner/src/debug_server_stub.c

GAME_SRCS := \
    extras.c \
    kirby_column_oracle.c \
    kirby_widescreen_renderer.c \
    kirby_sprite_interpolator.c \
    kirby_reflections.c \
    kirby_wide_actors.c \
    kirby_spatial_sfx.c \
    kirby_jump_assist.c \
    $(GEN_DIR)/kirby_dispatch.c

BANK_SRCS := $(wildcard $(GEN_DIR)/kirby_full_bank*.c)

RUNNER_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(RUNNER_SRCS))
GAME_OBJS   := $(patsubst %.c,$(OBJ_DIR)/%.o,$(filter-out $(GEN_DIR)/%,$(GAME_SRCS))) $(OBJ_DIR)/generated/kirby_dispatch.o
BANK_OBJS   := $(patsubst $(GEN_DIR)/%.c,$(OBJ_DIR)/generated/%.o,$(BANK_SRCS))
FULL_OBJ    := $(OBJ_DIR)/generated/kirby_full.o

ALL_OBJS    := $(RUNNER_OBJS) $(GAME_OBJS) $(FULL_OBJ) $(BANK_OBJS)

TARGET ?= kirby_recomp
HEADLESS_TARGET ?= kirby_recomp_headless
RECOMPILER ?= nesrecomp/NESRecomp
ROM ?= Kirby's Adventure (USA).nes

RECOMPILER_SRCS := \
    nesrecomp/recompiler/src/main_nes.c \
    nesrecomp/recompiler/src/rom_parser.c \
    nesrecomp/recompiler/src/cpu6502_decoder.c \
    nesrecomp/recompiler/src/function_finder.c \
    nesrecomp/recompiler/src/code_generator.c \
    nesrecomp/recompiler/src/cyc_codegen.c \
    nesrecomp/recompiler/src/function_dedup.c \
    nesrecomp/recompiler/src/annotations.c \
    nesrecomp/recompiler/src/symbol_table.c \
    nesrecomp/recompiler/src/game_config.c \
    nesrecomp/recompiler/src/coverage.c \
    nesrecomp/recompiler/src/toml.c

# Headless build definitions (stubs only, no libSDL2 dependency)
HEADLESS_SRCS := $(RUNNER_SRCS) $(filter-out $(GEN_DIR)/%,$(GAME_SRCS)) kirby_headless_stubs.c
HEADLESS_OBJS := $(patsubst %.c,$(OBJ_DIR)/headless/%.o,$(HEADLESS_SRCS)) $(OBJ_DIR)/headless/generated/kirby_dispatch.o $(FULL_OBJ) $(BANK_OBJS)
CFLAGS_HEADLESS := $(CFLAGS) -DNESRECOMP_HEADLESS=1 $(LTO_FLAGS) $(PGO_FLAGS)
HEADLESS_LIBS := -lm -lpthread

.PHONY: all clean headless pgo android apply-patches ensure-patches recompiler generate package-linux

all: ensure-patches $(TARGET)

$(RECOMPILER): $(RECOMPILER_SRCS)
	@echo "Building NESRecomp static recompiler..."
	@$(CC) -O2 -std=c11 -D_GNU_SOURCE -Inesrecomp/recompiler/src $(RECOMPILER_SRCS) -o $@
	@echo "Built $@"

recompiler: $(RECOMPILER)

generate: $(RECOMPILER)
	@if [ ! -f "$(ROM)" ]; then \
		echo "Error: ROM file not found: $(ROM)" >&2; \
		echo "Usage: make generate ROM=\"path/to/Kirby's Adventure (USA).nes\"" >&2; \
		exit 1; \
	fi
	@echo "Regenerating generated/ from $(ROM)..."
	@rm -rf generated
	@./$(RECOMPILER) "$(ROM)" --game game.toml
	@./apply_patches.sh

apply-patches:
	@./apply_patches.sh --dir=$(GEN_DIR)

ensure-patches:
	@./apply_patches.sh --quiet --dir=$(GEN_DIR)

android: ensure-patches
	@. ./android_env.sh && ./android/gradlew -p android assembleDebug

$(TARGET): $(ALL_OBJS)
	@echo "Linking $@ (Selective LTO: $(LTO_FLAGS))..."
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) $(ALL_OBJS) $(LIBS) -o $@
	@echo "Build successful: $@"

headless: ensure-patches $(HEADLESS_TARGET)

$(HEADLESS_TARGET): $(HEADLESS_OBJS)
	@echo "Linking $@ (Headless, no libSDL2)..."
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) $(HEADLESS_OBJS) $(HEADLESS_LIBS) -o $@
	@echo "Build successful: $@"

$(FULL_OBJ) $(BANK_OBJS): | ensure-patches

$(FULL_OBJ): $(GEN_DIR)/kirby_full.c
	@mkdir -p $(dir $@)
	@echo "Compiling $< (split-parts master)..."
	@$(CC) $(CFLAGS_NOLTO) -DNESRECOMP_SPLIT_PARTS_EXTERNAL $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/generated/kirby_dispatch.o: $(GEN_DIR)/kirby_dispatch.c
	@mkdir -p $(dir $@)
	@echo "Compiling $< (with selective LTO)..."
	@$(CC) $(CFLAGS_LTO) $(GENERATED_CFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/generated/kirby_full_bank%.o: $(GEN_DIR)/kirby_full_bank%.c
	@mkdir -p $(dir $@)
	@echo "Compiling $<..."
	@$(CC) $(CFLAGS_NOLTO) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/headless/generated/kirby_dispatch.o: $(GEN_DIR)/kirby_dispatch.c
	@mkdir -p $(dir $@)
	@echo "Compiling $< (headless)..."
	@$(CC) $(CFLAGS_HEADLESS) $(GENERATED_CFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/headless/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "Compiling $< (headless)..."
	@$(CC) $(CFLAGS_HEADLESS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "Compiling $< (with selective LTO)..."
	@$(CC) $(CFLAGS_LTO) $(INCLUDES) -c $< -o $@

pgo:
	@echo "=== PGO Stage 1: Compiling with profile generation ==="
	@rm -f $(RUNNER_OBJS) $(GAME_OBJS) $(TARGET)
	@find $(OBJ_DIR) -name "*.gcda" -delete 2>/dev/null || true
	@rm -f *.gcda
	@$(MAKE) $(TARGET) PGO_FLAGS="-fprofile-generate"
	@echo "=== PGO Stage 1: Running profile training (5,950 frames) ==="
	./$(TARGET) --smoke 5950 --input tests/inputs/vv_gameplay.inp
	@echo "=== PGO Stage 2: Recompiling with profile data ==="
	@rm -f $(RUNNER_OBJS) $(GAME_OBJS) $(TARGET)
	@$(MAKE) $(TARGET) PGO_FLAGS="-fprofile-use -fprofile-correction"
	@echo "=== PGO build complete: $(TARGET) ==="

VERSION ?= v0.1.0
PACKAGE_NAME := KirbyAdventureRecomp-$(VERSION)-Linux-x64
PACKAGE_STAGE := build/pkg/$(PACKAGE_NAME)

package-linux: $(RECOMPILER)
	@echo "Staging portable RecompLauncher package: $(PACKAGE_NAME)..."
	@rm -rf "$(PACKAGE_STAGE)"
	@mkdir -p "$(PACKAGE_STAGE)/patches" "$(PACKAGE_STAGE)/nesrecomp/runner" "$(PACKAGE_STAGE)/nesrecomp/recompiler/src"
	@cp recomplauncher.json kirby-recomp.sh apply_patches.sh Makefile game.toml keybinds.ini LICENSE README.md CHANGELOG.md "$(PACKAGE_STAGE)/"
	@chmod +x "$(PACKAGE_STAGE)/kirby-recomp.sh" "$(PACKAGE_STAGE)/apply_patches.sh"
	@cp extras.c kirby_*.c kirby_*.h "$(PACKAGE_STAGE)/"
	@cp patches/patch_generated.py "$(PACKAGE_STAGE)/patches/"
	@cp "$(RECOMPILER)" "$(PACKAGE_STAGE)/nesrecomp/NESRecomp"
	@chmod +x "$(PACKAGE_STAGE)/nesrecomp/NESRecomp"
	@cp -a nesrecomp/runner/include nesrecomp/runner/src "$(PACKAGE_STAGE)/nesrecomp/runner/"
	@if [ -d nesrecomp/runner/external/SDL2/include ]; then \
		mkdir -p "$(PACKAGE_STAGE)/nesrecomp/runner/external/SDL2"; \
		cp -a nesrecomp/runner/external/SDL2/include "$(PACKAGE_STAGE)/nesrecomp/runner/external/SDL2/"; \
	fi
	@cp nesrecomp/recompiler/src/*.c nesrecomp/recompiler/src/*.h "$(PACKAGE_STAGE)/nesrecomp/recompiler/src/"
	@tar -C build/pkg -cJf "build/$(PACKAGE_NAME).tar.xz" "$(PACKAGE_NAME)"
	@echo "Created portable RecompLauncher package: build/$(PACKAGE_NAME).tar.xz"

clean:
	rm -rf build $(TARGET) $(HEADLESS_TARGET) *.gcda
