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
    uint8_t curr = g_ram[0x6032];
    int visited[64] = {0};
    while (curr < 64 && !visited[curr]) {
        visited[curr] = 1;
        count++;
        curr = g_ram[0x613A + curr];
    }
    return count;
}

static void cull_furthest_offscreen_actor(int world_x) {
    int worst_dist = -1;
    int worst_slot = -1;
    for (int x = 0x09; x <= 0x18; x++) {
        if (g_ram[0x614C + x] == 0) continue;
        int actor_wx = (int)(int16_t)(g_ram[0x6074 + x] | (g_ram[0x6086 + x] << 8));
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
        g_ram[0x62FC + worst_slot] = 0xFF;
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

void kirby_wide_actors_update(uint64_t frame_count) {
    (void)frame_count;
    if (!g_wide_actors_enabled) return;

    /* Gating conditions: strictly in-stage gameplay */
    if (mapper_get_mirroring() != 3) return;
    uint8_t room_id = g_ram[0x055E];
    if (room_id == 0) return;
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return;

    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;

    int world_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int total_world_width = (int)num_screens * 256;

    int win_left_x  = world_x - pad_px;
    int win_right_x = world_x + 256 + pad_px;
    if (win_left_x < 0) win_left_x = 0;
    if (win_right_x > total_world_width) win_right_x = total_world_width;

    uint16_t ed_ptr = nes_read16zp(0xED);
    uint16_t ef_ptr = nes_read16zp(0xEF);
    uint16_t f1_ptr = nes_read16zp(0xF1);
    uint8_t num_enemy_screens = g_ram[0x057E];
    if (ed_ptr == 0 || ef_ptr == 0 || f1_ptr == 0 || num_enemy_screens == 0) return;

    int start_screen = win_left_x / 256;
    int end_screen = (win_right_x > 0) ? ((win_right_x - 1) / 256) : 0;
    if (end_screen >= num_enemy_screens) end_screen = num_enemy_screens - 1;
    if (end_screen >= num_screens) end_screen = num_screens - 1;

    for (int s = start_screen; s <= end_screen; s++) {
        uint8_t end_idx = nes_read((ed_ptr + s) & 0xFFFF);
        uint8_t start_idx = (s == 0) ? 0 : nes_read((ed_ptr + s - 1) & 0xFFFF);
        if (end_idx > 64) end_idx = 64;
        if (start_idx > end_idx) continue;

        for (uint8_t e = start_idx; e < end_idx; e++) {
            if (g_ram[0x6320 + e] != 0) continue; /* Already spawned or defeated */

            uint8_t pos_byte = nes_read((ef_ptr + e) & 0xFFFF);
            int local_x = ((pos_byte >> 4) << 4) | 0x08;
            int enemy_world_x = s * 256 + local_x;
            int screen_x = enemy_world_x - world_x;

            int in_left_margin  = (screen_x >= -pad_px && screen_x < 0);
            int in_right_margin = (screen_x >= 256 && screen_x <= 256 + pad_px);
            if (!in_left_margin && !in_right_margin) continue;

            uint8_t enemy_type = nes_read((f1_ptr + e) & 0xFFFF);
            /* Boss and sub-boss / trigger safety filters */
            if (enemy_type >= 0xB0 && enemy_type <= 0xD0) continue;
            if (enemy_type == 0x17 || enemy_type == 0x1A || enemy_type == 0x35 || enemy_type == 0x92) continue;
            if (enemy_type >= 0xE0) continue;

            /* Slot exhaustion check and off-screen actor culling */
            if (count_free_slots() < 2) {
                cull_furthest_offscreen_actor(world_x);
            }
            if (count_free_slots() < 2) break;

            /* Context-preserving invocation of func_E9BB */
            CPU6502State saved_cpu = g_cpu;
            uint16_t saved_base = g_code_window_base;
            uint8_t saved_zp[16];
            memcpy(saved_zp, &g_ram[0], 16);
            uint8_t prev_8000 = g_ram[0x38];
            uint8_t prev_8001 = g_ram[0x49];

            /* Push dummy RTS return address */
            g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
            g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;

            g_cpu.Y = e;
            g_ram[0x4B] = (uint8_t)s;
            g_code_window_base = 0xE000;
            func_E9BB();

            /* Restore MMC3 banking */
            nes_write(0x8000, prev_8000);
            nes_write(0x8001, prev_8001);
            g_ram[0x38] = prev_8000;
            g_ram[0x49] = prev_8001;

            /* Restore zero-page scratch, base, and CPU registers */
            memcpy(&g_ram[0], saved_zp, 16);
            g_code_window_base = saved_base;
            g_cpu = saved_cpu;
        }
    }
}

int kirby_wide_actors_handle_culling(void) {
    if (!g_wide_actors_enabled) return 0;
    return 0;
}
