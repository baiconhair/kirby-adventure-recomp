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
extern uint16_t g_rts_target;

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
        if ((nes_read(0x6128 + x) & 0x80) != 0) {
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

static inline int is_boss_or_special_trigger(uint8_t type) {
    if (type >= 0xB0) return 1; /* bosses, minibosses, special triggers */
    if (type == 0x17 || type == 0x1A) return 1;
    if (type >= 0x35 && type <= 0x38) return 1;
    if (type == 0x49) return 1;
    if (type >= 0x90 && type <= 0x95) return 1;
    return 0;
}

void kirby_wide_actors_hook_room_init(void) {
    /* No-op: keep native room-init ($E8D8..$E96E) unmolested so room cursors ($4B, $10, $01, $00),
     * camera locks, and minibosses initialize cleanly in lockstep.
     * Margin spawning is handled smoothly by continuous wide edge streaming. */
}

static void spawn_column(int wide_x) {
    if (!g_wide_actors_enabled) return;
    int num_screens = SRAM_BYTE(0x67EE);
    if (num_screens <= 0 || num_screens > 32) return;
    int max_world_x = num_screens * 256;
    if (wide_x < 0 || wide_x >= max_world_x) return;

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

    /* Whole-screen boss/miniboss/trigger protection:
     * If target_screen contains ANY boss, miniboss, or camera lock/trigger,
     * abort wide margin spawning for the ENTIRE screen so that the miniboss
     * and arena camera locks are handled in lockstep by native 4:3 streaming. */
    for (uint8_t k = start_idx; k < end_idx; k++) {
        uint8_t enemy_type = nes_read((f1_ptr + k) & 0xFFFF);
        if (is_boss_or_special_trigger(enemy_type)) {
            return;
        }
    }

    for (uint8_t y = start_idx; y < end_idx; y++) {
        uint8_t col_byte = nes_read((ef_ptr + y) & 0xFFFF);
        uint8_t col = (col_byte >> 4);
        if (col != target_col) continue;

        uint8_t enemy_type = nes_read((f1_ptr + y) & 0xFFFF);
        if (is_boss_or_special_trigger(enemy_type)) {
            continue;
        }

        if (count_free_slots() < 1) {
            continue;
        }

        /* Call func_E9BB with CPU context, ZP ($00..$0F, $16..$17), and g_rts_target safely preserved */
        CPU6502State saved_cpu = g_cpu;
        uint8_t saved_zp[16];
        for (int i = 0; i < 16; i++) {
            saved_zp[i] = nes_read(i);
        }
        uint8_t saved_16 = nes_read(0x16);
        uint8_t saved_17 = nes_read(0x17);
        uint8_t saved_4b = nes_read(0x4B);
        uint16_t saved_rts = g_rts_target;
        uint16_t saved_base = g_code_window_base;

        nes_write(0x4B, target_screen);
        nes_write(0x01, (uint8_t)(target_col << 4));
        nes_write(0x10, screen_idx);

        g_cpu.Y = y;
        g_code_window_base = 0xE000;

        /* Push dummy return address so func_E9BB RTS does not corrupt stack */
        g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
        g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;

        func_E9BB();
        printf("[WideSpawn SUCCESS] spawned type=0x%02X at screen=%d, col=%d, wide_x=%d\n",
               enemy_type, target_screen, target_col, wide_x);

        g_code_window_base = saved_base;
        g_rts_target = saved_rts;

        for (int i = 0; i < 16; i++) {
            nes_write(i, saved_zp[i]);
        }
        nes_write(0x16, saved_16);
        nes_write(0x17, saved_17);
        nes_write(0x4B, saved_4b);
        g_cpu = saved_cpu;
    }
}

void kirby_wide_actors_stream_wide_edge(int scrolling_right) {
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;

    int cam_x = (int)(int16_t)(nes_read(0xDD) | (nes_read(0xDE) << 8));
    int wide_x = scrolling_right ? (cam_x + 256 + pad_px) : (cam_x - pad_px);
    spawn_column(wide_x);
}

static uint64_t s_wa_margin_sprites_left = 0;
static uint64_t s_wa_margin_sprites_right = 0;
static uint64_t s_wa_margin_frames = 0;

void kirby_wide_actors_update(uint64_t frame_count) {
    (void)frame_count;
    if (!g_wide_actors_enabled || g_render_width <= 256) return;

    int pad_px = kirby_wide_actors_get_pad_px();
    uint8_t room_id = nes_read(0x055E);
    int cam_x = (int)(int16_t)(nes_read(0xDD) | (nes_read(0xDE) << 8));
    if (pad_px > 0 && room_id != 0) {
        static uint8_t s_last_room = 0xFF;
        if (room_id != s_last_room) {
            s_last_room = room_id;
            for (int x = cam_x + 256; x <= cam_x + 256 + pad_px; x += 16) {
                spawn_column(x);
            }
            for (int x = cam_x - 16; x >= cam_x - pad_px; x -= 16) {
                spawn_column(x);
            }
        }
    }

    int has_margin_actor = 0;
    for (int slot = 4; slot < 64; slot++) {
        uint8_t spr_y = g_ppu_oam[slot * 4 + 0];
        if (spr_y >= 184 || spr_y == 0) continue;
        int16_t x16 = g_oam_x16[slot];
        if (x16 < -8 && x16 >= -128) {
            s_wa_margin_sprites_left++;
            has_margin_actor = 1;
        } else if (x16 >= 256 && x16 <= 384) {
            s_wa_margin_sprites_right++;
            has_margin_actor = 1;
        }
    }
    if (has_margin_actor) {
        s_wa_margin_frames++;
    }
}

void kirby_wide_actors_report_telemetry(void) {
    if (!g_wide_actors_enabled) return;
    printf("WideActors Margin Telemetry: %llu margin frames | Sprites: Left=%llu, Right=%llu (Total=%llu)\n",
           (unsigned long long)s_wa_margin_frames,
           (unsigned long long)s_wa_margin_sprites_left,
           (unsigned long long)s_wa_margin_sprites_right,
           (unsigned long long)(s_wa_margin_sprites_left + s_wa_margin_sprites_right));
}

int kirby_wide_actors_handle_culling(void) {
    if (!g_wide_actors_enabled) return 0;
    return 0;
}
