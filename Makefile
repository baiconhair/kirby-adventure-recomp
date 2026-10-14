CC ?= gcc
CFLAGS ?= -O2 -std=c11 -D_GNU_SOURCE \
          -DNESRECOMP_ENABLE_MODS=0 \
          -DNESRECOMP_TRACE=0 \
          -DNESRECOMP_POSTMORTEM_RINGS=0 \
          -Wno-implicit-function-declaration \
          -Wno-implicit-int

INCLUDES := -I. \
            -Igenerated \
            -Inesrecomp/runner/include \
            -Inesrecomp/runner/src \
            -Inesrecomp/recompiler/src \
            -Inesrecomp/runner/external/SDL2/include

LIBS := -l:libSDL2-2.0.so.0 -lm -lpthread

OBJ_DIR := build/obj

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
    kirby_wide_actors.c \
    generated/kirby_dispatch.c

BANK_SRCS := $(wildcard generated/kirby_full_bank*.c)

RUNNER_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(RUNNER_SRCS))
GAME_OBJS   := $(patsubst %.c,$(OBJ_DIR)/%.o,$(GAME_SRCS))
BANK_OBJS   := $(patsubst generated/%.c,$(OBJ_DIR)/generated/%.o,$(BANK_SRCS))
FULL_OBJ    := $(OBJ_DIR)/generated/kirby_full.o

ALL_OBJS    := $(RUNNER_OBJS) $(GAME_OBJS) $(FULL_OBJ) $(BANK_OBJS)

TARGET := kirby_recomp

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(ALL_OBJS)
	@echo "Linking $@..."
	@$(CC) $(ALL_OBJS) $(LIBS) -o $@
	@echo "Build successful: $@"

$(FULL_OBJ): generated/kirby_full.c
	@mkdir -p $(dir $@)
	@echo "Compiling $< (split-parts master)..."
	@$(CC) $(CFLAGS) -DNESRECOMP_SPLIT_PARTS_EXTERNAL $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/generated/%.o: generated/%.c
	@mkdir -p $(dir $@)
	@echo "Compiling $<..."
	@$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "Compiling $<..."
	@$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

clean:
	rm -rf build $(TARGET)
