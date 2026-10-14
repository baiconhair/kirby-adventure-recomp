#include "kirby_wide_actors.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void func_E9BB(void);
extern void func_D655(void);

int g_wide_actors_enabled = 0;
int16_t g_ws_shadow_0300_x16[64];

#define SRAM_BYTE(addr) (g_sram[(addr) - 0x6000])

void kirby_wide_actors_init(void) {
}

void kirby_wide_actors_set_enabled(int enabled) {
    g_wide_actors_enabled = enabled ? 1 : 0;
    if (g_wide_actors_enabled) {
        g_ws_oam_sidecar = 1;
    }
}

int kirby_wide_actors_is_enabled(void) {
    return g_wide_actors_enabled;
}

int kirby_wide_actors_get_pad_px(void) {
    if (!g_wide_actors_enabled || g_render_width <= 256) {
        return 0;
    }
    int margin = (g_render_width - 256) / 2;
    /* Round up to nearest multiple of 16 for clean block/tile alignment */
    return ((margin + 15) / 16) * 16;
}

static int count_free_slots(void) {
    int count = 0;
    for (int x = 0x09; x <= 0x18; x++) {
        if (SRAM_BYTE(0x614C + x) == 0) {
            count++;
        }
    }
    return count;
}

static void cull_furthest_offscreen_actor(int world_x) {
    int worst_dist = -1;
    int worst_slot = -1;
    for (int x = 0x09; x <= 0x18; x++) {
        if (SRAM_BYTE(0x614C + x) == 0) continue;
        int actor_wx = (int)(int16_t)(SRAM_BYTE(0x6074 + x) | (SRAM_BYTE(0x6086 + x) << 8));
        int sx = actor_wx - world_x;
        if (sx < -16 || sx > 271) {
            int dist = abs(sx - 128);
            if (dist > worst_dist) {
                worst_dist = dist;
                worst_slot = x;
            }
        }
    }
    if (worst_slot != -1) {
        SRAM_BYTE(0x62FC + worst_slot) = 0xFF;
        CPU6502State saved_cpu = g_cpu;
        uint16_t saved_base = g_code_window_base;
        g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
        g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;
        g_cpu.X = worst_slot;
        g_code_window_base = 0xE000;
        func_D655();
        g_code_window_base = saved_base;
        g_cpu = saved_cpu;
    }
}

void kirby_wide_actors_hook_room_init(void) {
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;
    int cam_x = (int)(int16_t)(nes_read(0xDD) | (nes_read(0xDE) << 8));
    int start_x = cam_x - pad_px;
    if (start_x < 0) start_x = 0;
    int num_screens = SRAM_BYTE(0x67EE);
    if (num_screens == 0 || num_screens > 32) return;
    int max_x = num_screens * 256;
    int end_x = cam_x + 256 + pad_px;
    if (end_x > max_x) end_x = max_x;
    int total_cols = (end_x - start_x + 15) / 16;
    if (total_cols < 16) total_cols = 16;

    int start_screen = start_x / 256;
    int start_col = (start_x % 256) & 0xF0;
    uint8_t y_row = nes_read(0x4C);
    uint8_t row_off = nes_read((0x676D + y_row) & 0xFFFF);

    nes_write(0x4B, (uint8_t)start_screen);
    nes_write(0x10, (uint8_t)(start_screen + row_off));
    nes_write(0x01, (uint8_t)start_col);
    nes_write(0x00, (uint8_t)total_cols);
    g_cpu.A = (uint8_t)total_cols;
    g_cpu.Z = (g_cpu.A == 0);
    g_cpu.N = ((g_cpu.A & 0x80) != 0);
}

void kirby_wide_actors_update(uint64_t frame_count) {
    (void)frame_count;
}

int kirby_wide_actors_handle_culling(void) {
    if (!g_wide_actors_enabled) return 0;
    return 0;
}
