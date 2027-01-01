ifeq ($(OS),Windows_NT)
    TARGET_OS ?= windows
else
    TARGET_OS ?= linux
endif
MKDIR_P = mkdir -p "$(1)"

# mingw32-make sets $(SHELL) to a full path when sh.exe is found in PATH,
# and leaves it as bare "sh.exe" (or cmd.exe) when falling back to cmd.exe.
WIN_POSIX_SHELL := $(if $(filter %/sh %/sh.exe %/bash %/bash.exe,$(subst \,/,$(SHELL))),1,0)

ifeq ($(TARGET_OS),windows)
    ifeq ($(OS),Windows_NT)
        ifeq ($(origin CC),default)
            CC := gcc
        endif
    else
        ifeq ($(origin CC),default)
            CC := x86_64-w64-mingw32-gcc
        endif
    endif
    PYTHON ?= python3
    PLATFORM_CFLAGS := -DSDL_MAIN_HANDLED
    LTO_FLAGS ?=
    RECOMPILER_LDFLAGS := -static
else
    CC ?= gcc
    PYTHON ?= python3
    PLATFORM_CFLAGS :=
    LTO_FLAGS ?= -flto=auto
    RECOMPILER_LDFLAGS :=
endif

ROM_REV ?= prg0
ifeq ($(ROM_REV),rev1)
    GAME_TOML ?= game_rev1.toml
    ROM_REV_CFLAGS := -DKIRBY_ROM_REV1=1
else
    GAME_TOML ?= game.toml
    ROM_REV_CFLAGS :=
endif

CFLAGS ?= -O2 -std=c11 -D_GNU_SOURCE \
          -DNESRECOMP_ENABLE_MODS=0 \
          -DNESRECOMP_TRACE=0 \
          -DNESRECOMP_POSTMORTEM_RINGS=0

# Permissive flags restricted strictly to NESRecomp-generated C translation units
GENERATED_CFLAGS := -Wno-implicit-function-declaration -Wno-implicit-int

# Selective LTO and PGO: applied only to RUNNER_SRCS and GAME_SRCS
# to prevent linker RAM exhaustion and compilation blowup on the 102 bank object files.
# Generated bank TUs default to -O0 (~5.8x faster build and ~60% less RAM vs -O2 on GCC,
# with negligible gameplay impact since hot rendering/runtime loops remain -O2/-O3 + LTO).
# Override with e.g. GEN_OPT_FLAGS=-O1 or GEN_OPT_FLAGS=-O2 for CPU-bound headless runs.
# kirby_full.c holds only cold interpreter-fallback wrappers (plus thin func_NMI), so it
# uses FULL_OPT_FLAGS=-O0 even when GEN_OPT_FLAGS is raised.
GEN_OPT_FLAGS ?= -O0
FULL_OPT_FLAGS ?= -O0
PGO_FLAGS ?=

CFLAGS_LTO   := $(CFLAGS) $(ROM_REV_CFLAGS) $(PLATFORM_CFLAGS) $(LTO_FLAGS) $(PGO_FLAGS)
CFLAGS_NOLTO := $(CFLAGS) $(ROM_REV_CFLAGS) $(PLATFORM_CFLAGS) $(GENERATED_CFLAGS) $(GEN_OPT_FLAGS)

GEN_DIR ?= generated
OBJ_DIR ?= build/obj

INCLUDES := -I. \
            -I$(GEN_DIR) \
            -Inesrecomp/runner/include \
            -Inesrecomp/runner/src \
            -Inesrecomp/recompiler/src \
            -Inesrecomp/runner/external/SDL2/include

ifeq ($(TARGET_OS),windows)
    LIBS := -static-libgcc -Lnesrecomp/runner/external/SDL2/lib/x64 -lSDL2 -lcomdlg32 -ldbghelp -lm
else
    LIBS := -l:libSDL2-2.0.so.0 -lm -lpthread
endif

RUNNER_SRCS := \
    nesrecomp/runner/src/main_runner.c \
    nesrecomp/runner/src/nes_video.c \
    nesrecomp/runner/src/pillarbox_border.c \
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
    nesrecomp/runner/src/overlay_menu.c \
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
    kirby_emissive_lights.c \
    kirby_env_effects.c \
    kirby_ability_colors.c \
    kirby_animated_stars.c \
    kirby_wide_actors.c \
    kirby_spatial_sfx.c \
    kirby_jump_assist.c \
    kirby_ability_retention.c \
    $(GEN_DIR)/kirby_dispatch.c

# Schedule the largest bank TUs first (Longest-Processing-Time-First) so parallel
# builds avoid idle cores waiting on bank31 stragglers at the end.
BANK_SRCS_ALL   := $(wildcard $(GEN_DIR)/kirby_full_bank*.c)
BANK_SRCS_HEAVY := $(filter $(GEN_DIR)/kirby_full_bank31%,$(BANK_SRCS_ALL)) \
                   $(filter $(GEN_DIR)/kirby_full_bank09%,$(BANK_SRCS_ALL)) \
                   $(filter $(GEN_DIR)/kirby_full_bank15%,$(BANK_SRCS_ALL)) \
                   $(filter $(GEN_DIR)/kirby_full_bank16%,$(BANK_SRCS_ALL))
BANK_SRCS       := $(BANK_SRCS_HEAVY) $(sort $(filter-out $(BANK_SRCS_HEAVY),$(BANK_SRCS_ALL)))

RUNNER_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(RUNNER_SRCS))
GAME_OBJS   := $(patsubst %.c,$(OBJ_DIR)/%.o,$(filter-out $(GEN_DIR)/%,$(GAME_SRCS))) $(OBJ_DIR)/generated/kirby_dispatch.o
BANK_OBJS   := $(patsubst $(GEN_DIR)/%.c,$(OBJ_DIR)/generated/%.o,$(BANK_SRCS))
FULL_OBJ    := $(OBJ_DIR)/generated/kirby_full.o

ALL_OBJS    := $(BANK_OBJS) $(FULL_OBJ) $(RUNNER_OBJS) $(GAME_OBJS)

ifeq ($(TARGET_OS),windows)
    TARGET ?= kirby_recomp.exe
    HEADLESS_TARGET ?= kirby_recomp_headless.exe
    RECOMPILER ?= nesrecomp/NESRecomp.exe
else
    TARGET ?= kirby_recomp
    HEADLESS_TARGET ?= kirby_recomp_headless
    RECOMPILER ?= nesrecomp/NESRecomp
endif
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
HEADLESS_OBJS := $(BANK_OBJS) $(FULL_OBJ) $(patsubst %.c,$(OBJ_DIR)/headless/%.o,$(HEADLESS_SRCS)) $(OBJ_DIR)/headless/generated/kirby_dispatch.o
CFLAGS_HEADLESS := $(CFLAGS) $(ROM_REV_CFLAGS) $(PLATFORM_CFLAGS) -DNESRECOMP_HEADLESS=1 $(LTO_FLAGS) $(PGO_FLAGS)
ifeq ($(TARGET_OS),windows)
    HEADLESS_LIBS := -static-libgcc -lcomdlg32 -ldbghelp -lm
else
    HEADLESS_LIBS := -lm -lpthread
endif

.PHONY: all clean headless pgo android apply-patches ensure-patches recompiler generate package-linux package-windows ci-link-check test-wide-actors test-ability-colors test-ability-retention test-re-wide-ability-fixes test-pillarbox-border test-water-reflections test-animated-stars test-env-effects test-emissive-lights-expansion test-overlay-helpers test-rev1 test-launcher

all: ensure-patches $(TARGET)

$(RECOMPILER): $(RECOMPILER_SRCS)
	@echo "Building NESRecomp static recompiler..."
	@$(CC) -O2 -std=c11 -D_GNU_SOURCE -Inesrecomp/recompiler/src $(RECOMPILER_SRCS) $(RECOMPILER_LDFLAGS) -o $@
	@echo "Built $@"

recompiler: $(RECOMPILER)

generate: $(RECOMPILER)
	@if [ ! -f "$(ROM)" ]; then \
		echo "Error: ROM file not found: $(ROM)" >&2; \
		echo "Usage: make generate ROM=\"path/to/Kirby's Adventure (USA).nes\"" >&2; \
		exit 1; \
	fi
	@echo "Regenerating generated/ from $(ROM) (config: $(GAME_TOML))..."
	@rm -rf generated
	@"$(RECOMPILER)" "$(ROM)" --game "$(GAME_TOML)"
	@$(MAKE) TARGET_OS=$(TARGET_OS) GEN_DIR=generated PYTHON="$(PYTHON)" apply-patches

apply-patches:
ifeq ($(TARGET_OS),windows)
	@"$(PYTHON)" patches/patch_generated.py "--dir=$(GEN_DIR)"
else
	@./apply_patches.sh "--dir=$(GEN_DIR)"
endif

SKIP_PATCHES ?= 0

ensure-patches:
ifeq ($(SKIP_PATCHES),1)
else ifeq ($(TARGET_OS),windows)
	@"$(PYTHON)" patches/patch_generated.py --quiet "--dir=$(GEN_DIR)"
else
	@./apply_patches.sh --quiet "--dir=$(GEN_DIR)"
endif

android: ensure-patches
	@. ./android_env.sh && ./android/gradlew -p android assembleDebug

$(TARGET): $(ALL_OBJS)
	@echo "Linking $@ ($(if $(LTO_FLAGS),Selective LTO: $(LTO_FLAGS),no LTO))..."
ifeq ($(TARGET_OS),windows)
	$(if $(wildcard $(patsubst %/,%,$(OBJ_DIR))),$(file >$(OBJ_DIR)/link.rsp,$(ALL_OBJS)))
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) @$(OBJ_DIR)/link.rsp $(LIBS) -o $@
ifeq ($(WIN_POSIX_SHELL),1)
	@cp -f nesrecomp/runner/external/SDL2/lib/x64/SDL2.dll "$(dir $@)SDL2.dll"
else
	@"$(PYTHON)" -c "import shutil; shutil.copy2('nesrecomp/runner/external/SDL2/lib/x64/SDL2.dll', '$(dir $@)SDL2.dll')"
endif
else
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) $(ALL_OBJS) $(LIBS) -o $@
endif
	@echo "Build successful: $@"

headless: ensure-patches $(HEADLESS_TARGET)

$(HEADLESS_TARGET): $(HEADLESS_OBJS)
	@echo "Linking $@ (Headless, no libSDL2)..."
ifeq ($(TARGET_OS),windows)
	$(if $(wildcard $(patsubst %/,%,$(OBJ_DIR))),$(file >$(OBJ_DIR)/headless_link.rsp,$(HEADLESS_OBJS)))
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) @$(OBJ_DIR)/headless_link.rsp $(HEADLESS_LIBS) -o $@
else
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) $(HEADLESS_OBJS) $(HEADLESS_LIBS) -o $@
endif
	@echo "Build successful: $@"

$(FULL_OBJ) $(BANK_OBJS): | ensure-patches

$(FULL_OBJ): $(GEN_DIR)/kirby_full.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
	@echo "Compiling $< (split-parts master)..."
	@$(CC) $(CFLAGS_NOLTO) $(FULL_OPT_FLAGS) -DNESRECOMP_SPLIT_PARTS_EXTERNAL $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/generated/kirby_dispatch.o: $(GEN_DIR)/kirby_dispatch.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
	@echo "Compiling $< (with selective LTO)..."
	@$(CC) $(CFLAGS_LTO) $(GENERATED_CFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/generated/kirby_full_bank%.o: $(GEN_DIR)/kirby_full_bank%.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
	@echo "Compiling $<..."
	@$(CC) $(CFLAGS_NOLTO) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/headless/generated/kirby_dispatch.o: $(GEN_DIR)/kirby_dispatch.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
	@echo "Compiling $< (headless)..."
	@$(CC) $(CFLAGS_HEADLESS) $(GENERATED_CFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/headless/%.o: %.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
	@echo "Compiling $< (headless)..."
	@$(CC) $(CFLAGS_HEADLESS) $(INCLUDES) -c $< -o $@

# Aggressive per-file optimization for hot software rendering and runtime loops
$(OBJ_DIR)/kirby_emissive_lights.o $(OBJ_DIR)/kirby_env_effects.o $(OBJ_DIR)/kirby_widescreen_renderer.o $(OBJ_DIR)/kirby_reflections.o $(OBJ_DIR)/kirby_animated_stars.o $(OBJ_DIR)/nesrecomp/runner/src/apu.o $(OBJ_DIR)/nesrecomp/runner/src/runtime.o $(OBJ_DIR)/nesrecomp/runner/src/ppu_renderer.o: CFLAGS_LTO += -O3

$(OBJ_DIR)/%.o: %.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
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
	@cp recomplauncher.json kirby-recomp.sh apply_patches.sh Makefile game.toml game_rev1.toml keybinds.ini LICENSE README.md CHANGELOG.md "$(PACKAGE_STAGE)/"
	@chmod +x "$(PACKAGE_STAGE)/kirby-recomp.sh" "$(PACKAGE_STAGE)/apply_patches.sh"
	@cp extras.c kirby_*.c kirby_*.h "$(PACKAGE_STAGE)/"
	@cp patches/patch_generated.py "$(PACKAGE_STAGE)/patches/"
	@cp "$(RECOMPILER)" "$(PACKAGE_STAGE)/nesrecomp/NESRecomp"
	@chmod +x "$(PACKAGE_STAGE)/nesrecomp/NESRecomp"
	@cp -a nesrecomp/runner/include nesrecomp/runner/src "$(PACKAGE_STAGE)/nesrecomp/runner/"
	@if [ -d nesrecomp/common ]; then \
		cp -a nesrecomp/common "$(PACKAGE_STAGE)/nesrecomp/"; \
	fi
	@if [ -d nesrecomp/runner/external/SDL2/include ]; then \
		mkdir -p "$(PACKAGE_STAGE)/nesrecomp/runner/external/SDL2"; \
		cp -a nesrecomp/runner/external/SDL2/include "$(PACKAGE_STAGE)/nesrecomp/runner/external/SDL2/"; \
	fi
	@cp nesrecomp/recompiler/src/*.c nesrecomp/recompiler/src/*.h "$(PACKAGE_STAGE)/nesrecomp/recompiler/src/"
	@tar -C build/pkg -cJf "build/$(PACKAGE_NAME).tar.xz" "$(PACKAGE_NAME)"
	@echo "Created portable RecompLauncher package: build/$(PACKAGE_NAME).tar.xz"

WIN_PACKAGE_NAME := KirbyAdventureRecomp-$(VERSION)-Windows-x64
WIN_PACKAGE_STAGE := build/pkg/$(WIN_PACKAGE_NAME)

package-windows: $(RECOMPILER)
	@echo "Staging portable Windows RecompLauncher package: $(WIN_PACKAGE_NAME)..."
	@rm -rf "$(WIN_PACKAGE_STAGE)"
	@mkdir -p "$(WIN_PACKAGE_STAGE)/patches" "$(WIN_PACKAGE_STAGE)/nesrecomp/runner" "$(WIN_PACKAGE_STAGE)/nesrecomp/recompiler/src" "$(WIN_PACKAGE_STAGE)/nesrecomp/runner/external/SDL2/lib/x64"
	@cp kirby-recomp.cmd kirby-recomp.ps1 Makefile game.toml game_rev1.toml keybinds.ini LICENSE README.md CHANGELOG.md "$(WIN_PACKAGE_STAGE)/"
	@cp extras.c kirby_*.c kirby_*.h "$(WIN_PACKAGE_STAGE)/"
	@cp patches/patch_generated.py "$(WIN_PACKAGE_STAGE)/patches/"
	@cp "$(RECOMPILER)" "$(WIN_PACKAGE_STAGE)/nesrecomp/NESRecomp.exe"
	@cp -a nesrecomp/runner/include nesrecomp/runner/src "$(WIN_PACKAGE_STAGE)/nesrecomp/runner/"
	@if [ -d nesrecomp/common ]; then \
		cp -a nesrecomp/common "$(WIN_PACKAGE_STAGE)/nesrecomp/"; \
	fi
	@cp -a nesrecomp/runner/external/SDL2/include "$(WIN_PACKAGE_STAGE)/nesrecomp/runner/external/SDL2/"
	@cp nesrecomp/runner/external/SDL2/lib/x64/SDL2.lib nesrecomp/runner/external/SDL2/lib/x64/SDL2.dll "$(WIN_PACKAGE_STAGE)/nesrecomp/runner/external/SDL2/lib/x64/"
	@cp nesrecomp/recompiler/src/*.c nesrecomp/recompiler/src/*.h "$(WIN_PACKAGE_STAGE)/nesrecomp/recompiler/src/"
	@"$(PYTHON)" -c "import json, pathlib, zipfile; cfg = json.loads(pathlib.Path('recomplauncher.json').read_text(encoding='utf-8')); cfg['prepare']['program'] = ['kirby-recomp.cmd']; cfg['prepare']['done'] = ['{data}/build/kirby_recomp.exe']; cfg['start']['program'] = ['kirby-recomp.cmd']; cfg['exit_codes']['3'] = 'Missing required Windows build tools (MinGW-w64 gcc/clang, mingw32-make/make, or python3). Enable the portable toolchain options in Easy Setup to download them into {data}/toolchain.'; pathlib.Path('$(WIN_PACKAGE_STAGE)/recomplauncher.json').write_text(json.dumps(cfg, indent=2) + '\n', encoding='utf-8'); stage = pathlib.Path('$(WIN_PACKAGE_STAGE)'); out = pathlib.Path('build/$(WIN_PACKAGE_NAME).zip'); out.parent.mkdir(parents=True, exist_ok=True); zf = zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED); [zf.write(p, p.relative_to(stage.parent)) for p in sorted(stage.rglob('*')) if p.is_file()]; zf.close()"
	@echo "Created portable RecompLauncher package: build/$(WIN_PACKAGE_NAME).zip"

CI_STUB_OBJ := $(OBJ_DIR)/tests/ci_generated_stub.o
CI_GAME_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(filter-out $(GEN_DIR)/%,$(GAME_SRCS)))
CI_TARGET ?= $(OBJ_DIR)/kirby_recomp_ci$(if $(filter windows,$(TARGET_OS)),.exe,)

ifeq ($(TARGET_OS),windows)
OBJ_DIRS := $(sort $(dir $(ALL_OBJS) $(HEADLESS_OBJS) $(CI_STUB_OBJ)))

$(OBJ_DIR)/.dirs_ready:
ifeq ($(WIN_POSIX_SHELL),1)
	@mkdir -p $(OBJ_DIRS) && echo ok > $@
else
	@"$(PYTHON)" -c "import pathlib,sys; [pathlib.Path(d).mkdir(parents=True, exist_ok=True) for d in sys.argv[2:]]; pathlib.Path(sys.argv[1]).write_text('ok')" $@ $(OBJ_DIRS)
endif

$(ALL_OBJS) $(HEADLESS_OBJS) $(CI_STUB_OBJ): | $(OBJ_DIR)/.dirs_ready
endif

$(CI_STUB_OBJ): tests/ci_generated_stub.c
ifneq ($(TARGET_OS),windows)
	@$(call MKDIR_P,$(dir $@))
endif
	@echo "Compiling $< (CI stub)..."
	@$(CC) $(CFLAGS_LTO) $(INCLUDES) -c $< -o $@

ci-link-check: $(RUNNER_OBJS) $(CI_GAME_OBJS) $(CI_STUB_OBJ)
	@echo "Linking $(CI_TARGET) (CI stub link check)..."
ifeq ($(TARGET_OS),windows)
	$(if $(wildcard $(patsubst %/,%,$(OBJ_DIR))),$(file >$(OBJ_DIR)/ci_link.rsp,$(RUNNER_OBJS) $(CI_GAME_OBJS) $(CI_STUB_OBJ)))
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) @$(OBJ_DIR)/ci_link.rsp $(LIBS) -o $(CI_TARGET)
ifeq ($(WIN_POSIX_SHELL),1)
	@cp -f nesrecomp/runner/external/SDL2/lib/x64/SDL2.dll "$(dir $(CI_TARGET))SDL2.dll"
else
	@"$(PYTHON)" -c "import shutil; shutil.copy2('nesrecomp/runner/external/SDL2/lib/x64/SDL2.dll', '$(dir $(CI_TARGET))SDL2.dll')"
endif
else
	@$(CC) $(LTO_FLAGS) $(PGO_FLAGS) $(RUNNER_OBJS) $(CI_GAME_OBJS) $(CI_STUB_OBJ) $(LIBS) -o $(CI_TARGET)
endif
	@echo "CI link check successful: $(CI_TARGET)"

.PHONY: test-hover-button test-ability-colors test-widescreen-renderer test-jump-assist test-cli-config test-unit test-sanitizers
TEST_OPT_FLAGS ?= -O2

test-wide-actors: kirby_wide_actors.c tests/test_wide_actors_locks.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra $(ROM_REV_CFLAGS) -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_wide_actors_locks.c kirby_wide_actors.c -o build/test_wide_actors_locks
	@./build/test_wide_actors_locks

test-ability-colors: kirby_ability_colors.c tests/test_ability_colors.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra $(ROM_REV_CFLAGS) -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_ability_colors.c kirby_ability_colors.c -o build/test_ability_colors
	@./build/test_ability_colors

test-ability-retention: kirby_ability_retention.c tests/test_ability_retention.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra $(ROM_REV_CFLAGS) -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_ability_retention.c kirby_ability_retention.c -o build/test_ability_retention
	@./build/test_ability_retention

test-re-wide-ability-fixes: kirby_widescreen_renderer.c kirby_column_oracle.c tests/test_re_wide_ability_fixes.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_re_wide_ability_fixes.c kirby_widescreen_renderer.c kirby_column_oracle.c -o build/test_re_wide_ability_fixes
	@./build/test_re_wide_ability_fixes

test-rev1: patches/patch_generated.py game.toml game_rev1.toml recomplauncher.json kirby-recomp.sh tests/test_rev1_support.py
	@"$(PYTHON)" tests/test_rev1_support.py

test-launcher: kirby-recomp.sh kirby-recomp.ps1 recomplauncher.json tests/test_launcher_scripts.py
	@"$(PYTHON)" tests/test_launcher_scripts.py

test-pillarbox-border: nesrecomp/runner/src/pillarbox_border.c tests/test_pillarbox_border.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -Inesrecomp/runner/include nesrecomp/runner/src/pillarbox_border.c tests/test_pillarbox_border.c -lm -o build/test_pillarbox_border
	@./build/test_pillarbox_border

test-water-reflections: kirby_reflections.c tests/test_water_reflections.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_water_reflections.c kirby_reflections.c -lm -o build/test_water_reflections
	@./build/test_water_reflections

test-animated-stars: kirby_animated_stars.c tests/test_animated_stars.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_animated_stars.c kirby_animated_stars.c -o build/test_animated_stars
	@./build/test_animated_stars

test-env-effects: kirby_env_effects.c tests/test_env_effects.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra -Werror -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_env_effects.c kirby_env_effects.c -o build/test_env_effects
	@./build/test_env_effects

test-emissive-lights-expansion: kirby_emissive_lights.c tests/test_emissive_lights_expansion.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra -Werror -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_emissive_lights_expansion.c kirby_emissive_lights.c -o build/test_emissive_lights_expansion
	@./build/test_emissive_lights_expansion

test-overlay-helpers: nesrecomp/runner/src/overlay_menu.c nesrecomp/runner/src/config.c nesrecomp/runner/src/pillarbox_border.c tests/test_overlay_helpers.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -D_GNU_SOURCE -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src -Inesrecomp/runner/external/SDL2/include tests/test_overlay_helpers.c nesrecomp/runner/src/config.c nesrecomp/runner/src/pillarbox_border.c -lm -o build/test_overlay_helpers
	@./build/test_overlay_helpers

.PHONY: test-audit-kirby
test-audit-kirby: tests/test_audit_kirby_regressions.c extras.c kirby_ability_colors.c kirby_ability_retention.c kirby_animated_stars.c kirby_column_oracle.c kirby_emissive_lights.c kirby_env_effects.c kirby_jump_assist.c kirby_reflections.c kirby_spatial_sfx.c kirby_sprite_interpolator.c kirby_wide_actors.c kirby_widescreen_renderer.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -D_GNU_SOURCE -DNESRECOMP_HEADLESS=1 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src -Inesrecomp/runner/external/SDL2/include tests/test_audit_kirby_regressions.c extras.c kirby_ability_colors.c kirby_ability_retention.c kirby_animated_stars.c kirby_column_oracle.c kirby_emissive_lights.c kirby_env_effects.c kirby_jump_assist.c kirby_reflections.c kirby_spatial_sfx.c kirby_sprite_interpolator.c kirby_wide_actors.c kirby_widescreen_renderer.c -lm -o build/test_audit_kirby_regressions
	@./build/test_audit_kirby_regressions

.PHONY: test-audit-runner
test-audit-runner: tests/test_audit_runner_regressions.c nesrecomp/runner/src/config.c nesrecomp/runner/src/pillarbox_border.c nesrecomp/runner/src/nes_video.c nesrecomp/runner/src/save_ram.c nesrecomp/runner/src/apu.c nesrecomp/runner/src/savestate.c nesrecomp/runner/src/mod_savestate.c nesrecomp/runner/src/mapper.c nesrecomp/runner/src/keybinds.c nesrecomp/runner/src/input_script.c nesrecomp/runner/src/rollback/nes_rb_state.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -D_GNU_SOURCE -DNESRECOMP_ENABLE_MODS=0 -DNESRECOMP_TRACE=0 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src -Inesrecomp/runner/external/SDL2/include tests/test_audit_runner_regressions.c nesrecomp/runner/src/config.c nesrecomp/runner/src/pillarbox_border.c nesrecomp/runner/src/nes_video.c nesrecomp/runner/src/save_ram.c nesrecomp/runner/src/apu.c nesrecomp/runner/src/savestate.c nesrecomp/runner/src/mod_savestate.c nesrecomp/runner/src/mapper.c nesrecomp/runner/src/keybinds.c nesrecomp/runner/src/input_script.c nesrecomp/runner/src/rollback/nes_rb_state.c -lm -o build/test_audit_runner_regressions
	@./build/test_audit_runner_regressions

.PHONY: test-emissive-lights test-sprite-interpolator test-spatial-sfx test-column-oracle

test-emissive-lights: kirby_emissive_lights.c tests/test_emissive_lights.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_emissive_lights.c kirby_emissive_lights.c -o build/test_emissive_lights
	@./build/test_emissive_lights

test-sprite-interpolator: kirby_sprite_interpolator.c tests/test_sprite_interpolator.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_sprite_interpolator.c kirby_sprite_interpolator.c -lm -o build/test_sprite_interpolator
	@./build/test_sprite_interpolator

test-spatial-sfx: kirby_spatial_sfx.c tests/test_spatial_sfx.c
	@mkdir -p build
	@$(CC) -O2 -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_spatial_sfx.c kirby_spatial_sfx.c -lm -o build/test_spatial_sfx
	@./build/test_spatial_sfx

test-column-oracle: kirby_column_oracle.c tests/test_column_oracle.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_column_oracle.c kirby_column_oracle.c -o build/test_column_oracle
	@./build/test_column_oracle

test-hover-button: kirby_jump_assist.c tests/test_hover_button.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_hover_button.c kirby_jump_assist.c -o build/test_hover_button
	@./build/test_hover_button

test-widescreen-renderer: kirby_widescreen_renderer.c tests/test_widescreen_renderer.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_widescreen_renderer.c kirby_widescreen_renderer.c -o build/test_widescreen_renderer
	@./build/test_widescreen_renderer

test-jump-assist: kirby_jump_assist.c tests/test_jump_assist.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_jump_assist.c kirby_jump_assist.c -o build/test_jump_assist
	@./build/test_jump_assist

test-cli-config: extras.c nesrecomp/runner/src/config.c nesrecomp/runner/src/nes_video.c nesrecomp/runner/src/pillarbox_border.c nesrecomp/runner/src/color_lut.c nesrecomp/runner/src/crc32.c kirby_widescreen_renderer.c kirby_jump_assist.c kirby_ability_colors.c kirby_ability_retention.c kirby_env_effects.c tests/test_cli_config.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -D_GNU_SOURCE -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src -Inesrecomp/runner/external/SDL2/include tests/test_cli_config.c nesrecomp/runner/src/config.c nesrecomp/runner/src/nes_video.c nesrecomp/runner/src/pillarbox_border.c nesrecomp/runner/src/color_lut.c nesrecomp/runner/src/crc32.c kirby_widescreen_renderer.c kirby_jump_assist.c kirby_ability_colors.c kirby_ability_retention.c kirby_env_effects.c -lm -o build/test_cli_config
	@./build/test_cli_config

.PHONY: test-runner-config-keybinds test-runner-savestate-video test-input-script

test-runner-config-keybinds: nesrecomp/runner/src/config.c nesrecomp/runner/src/keybinds.c nesrecomp/runner/src/pillarbox_border.c tests/test_runner_config_keybinds.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -D_GNU_SOURCE -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src -Inesrecomp/runner/external/SDL2/include tests/test_runner_config_keybinds.c nesrecomp/runner/src/config.c nesrecomp/runner/src/keybinds.c nesrecomp/runner/src/pillarbox_border.c -lm -o build/test_runner_config_keybinds
	@./build/test_runner_config_keybinds

test-runner-savestate-video: nesrecomp/runner/src/savestate.c nesrecomp/runner/src/mod_savestate.c nesrecomp/runner/src/save_ram.c nesrecomp/runner/src/nes_video.c nesrecomp/runner/src/color_lut.c nesrecomp/runner/src/crc32.c tests/test_runner_savestate_video.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -D_GNU_SOURCE -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src tests/test_runner_savestate_video.c nesrecomp/runner/src/savestate.c nesrecomp/runner/src/mod_savestate.c nesrecomp/runner/src/save_ram.c nesrecomp/runner/src/nes_video.c nesrecomp/runner/src/color_lut.c nesrecomp/runner/src/crc32.c -lm -o build/test_runner_savestate_video
	@./build/test_runner_savestate_video

test-input-script: nesrecomp/runner/src/input_script.c tests/test_input_script.c
	@mkdir -p build
	@$(CC) $(TEST_OPT_FLAGS) -std=c11 -D_GNU_SOURCE -Wall -Wextra -I. -Inesrecomp/runner/include -Inesrecomp/runner/src -Inesrecomp/runner/external/SDL2/include tests/test_input_script.c nesrecomp/runner/src/input_script.c -o build/test_input_script
	@./build/test_input_script

.PHONY: test-manifest test-san

test-manifest: tests/test_manifest_consistency.py recomplauncher.json keybinds.ini extras.c README.md patches/patch_generated.py
	@"$(PYTHON)" tests/test_manifest_consistency.py

test-unit: test-wide-actors test-pillarbox-border test-water-reflections test-animated-stars test-overlay-helpers test-hover-button test-ability-colors test-ability-retention test-re-wide-ability-fixes test-env-effects test-emissive-lights test-emissive-lights-expansion test-sprite-interpolator test-spatial-sfx test-column-oracle test-widescreen-renderer test-jump-assist test-cli-config test-audit-kirby test-audit-runner test-runner-config-keybinds test-runner-savestate-video test-input-script test-rev1 test-launcher test-manifest

test-san test-sanitizers:
	@ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1" $(MAKE) test-unit TEST_OPT_FLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"

clean:
	rm -rf build $(TARGET) $(HEADLESS_TARGET) *.gcda
