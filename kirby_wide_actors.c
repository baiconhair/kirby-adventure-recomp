#include "kirby_wide_actors.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include "config.h"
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
    if (!g_wide_actors_enabled) {
        return 0;
    }
    if (g_render_width > 256) {
        int margin = (g_render_width - 256) / 2;
        /* Round up to nearest multiple of 16 for clean block/tile alignment */
        return ((margin + 15) / 16) * 16;
    }
    if (g_nes_config.widescreen) {
        return 96;
    }
    return 0;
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
    int start_col = (start_x % 256) >> 4;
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

void kirby_wide_actors_stream_wide_edge(int scrolling_right) {
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;

    int num_screens = SRAM_BYTE(0x67EE);
    if (num_screens <= 0 || num_screens > 32) return;
    int max_world_x = num_screens * 256;

    int cam_x = (int)(int16_t)(nes_read(0xDD) | (nes_read(0xDE) << 8));
    int wide_x;
    if (scrolling_right) {
        wide_x = cam_x + 256 + pad_px;
        if (wide_x >= max_world_x) return;
    } else {
        wide_x = cam_x - pad_px;
        if (wide_x < 0) return;
    }

    uint8_t target_screen = (uint8_t)(wide_x / 256);
    uint8_t target_col = (uint8_t)((wide_x % 256) >> 4);

    uint8_t y_row = nes_read(0x4C);
    uint8_t row_off = nes_read((0x676D + y_row) & 0xFFFF);
    uint8_t screen_idx = target_screen + row_off;

    if (screen_idx >= nes_read(0x057E)) return;

    uint16_t ed_ptr = nes_read16zp(0xED);
    uint16_t ef_ptr = nes_read16zp(0xEF);
    uint16_t f1_ptr = nes_read16zp(0xF1);

    uint8_t end_idx = nes_read((ed_ptr + screen_idx) & 0xFFFF);
    uint8_t start_idx = 0;
    if (screen_idx > 0) {
        start_idx = nes_read((ed_ptr + screen_idx - 1) & 0xFFFF);
    }
    if (start_idx >= end_idx) return;

    for (uint8_t y = start_idx; y < end_idx; y++) {
        uint8_t col = nes_read((ef_ptr + y) & 0xFFFF);
        if (col != target_col) continue;

        uint8_t enemy_type = nes_read((f1_ptr + y) & 0xFFFF);
        /* Boss / trigger filter: skip bosses, sub-bosses, camera locks */
        if (enemy_type >= 0xB0 || enemy_type == 0x17 || enemy_type == 0x1A ||
            enemy_type == 0x35 || enemy_type == 0x92) {
            continue;
        }

        /* Free slots safety guard: ensure at least 2 slots free */
        if (count_free_slots() < 2) continue;

        /* Call func_E9BB with CPU context safely preserved */
        CPU6502State saved_cpu = g_cpu;
        uint8_t saved_4b = nes_read(0x4B);
        uint8_t saved_01 = nes_read(0x01);
        uint8_t saved_10 = nes_read(0x10);

        nes_write(0x4B, target_screen);
        nes_write(0x01, target_col);
        nes_write(0x10, screen_idx);

        g_cpu.Y = y;
        uint16_t saved_base = g_code_window_base;
        g_code_window_base = 0xE000;

        /* Push dummy return address so func_E9BB RTS does not corrupt stack */
        g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
        g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;

        func_E9BB();

        g_code_window_base = saved_base;

        nes_write(0x4B, saved_4b);
        nes_write(0x01, saved_01);
        nes_write(0x10, saved_10);
        g_cpu = saved_cpu;
    }
}

void kirby_wide_actors_update(uint64_t frame_count) {
    (void)frame_count;
}

int kirby_wide_actors_handle_culling(void) {
    if (!g_wide_actors_enabled) return 0;
    return 0;
}
