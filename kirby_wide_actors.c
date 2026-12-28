#include "kirby_wide_actors.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void func_E9BB(void);
extern void func_D655(void);
extern void func_D796(void);
extern uint16_t g_rts_target;

int g_wide_actors_enabled = 0;
int g_wide_actors_render_enabled = 0;
int16_t g_ws_shadow_0300_x16[64];

static int s_wide_actors_configured = 0;
static int s_suspended_for_demo = 0;

static void sync_effective_enabled(void);

#define SRAM_BYTE(addr) (g_sram[(addr) - 0x6000])

void kirby_wide_actors_set_enabled(int enabled) {
    s_wide_actors_configured = enabled ? 1 : 0;
    if (s_wide_actors_configured) {
        g_ws_oam_sidecar = 1;
    }
    sync_effective_enabled();
}

int kirby_wide_actors_is_enabled(void) {
    return s_wide_actors_configured;
}

int kirby_wide_actors_is_suspended_for_demo(void) {
    sync_effective_enabled();
    return s_suspended_for_demo;
}

static int compute_widescreen_pad_px(void) {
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

int kirby_wide_actors_get_pad_px(void) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled) {
        return 0;
    }
    return compute_widescreen_pad_px();
}

int kirby_wide_actors_get_render_pad_px(void) {
    sync_effective_enabled();
    if (!g_wide_actors_render_enabled) {
        return 0;
    }
    return compute_widescreen_pad_px();
}

static int count_free_slots(int max_slot) {
    /* Verify VM thread free list head ($6034) is non-empty (< 0x80 per func_D6EE) */
    if ((SRAM_BYTE(0x6034) & 0x80) != 0) {
        return 0;
    }
    int count = 0;
    for (int x = 0x09; x < max_slot; x++) {
        if ((g_sram[(0x6128 + x) - 0x6000] & 0x80) != 0) {
            count++;
        }
    }
    return count;
}

static inline int is_boss_or_special_trigger(uint8_t type) {
    if (type >= 0xB0 && type < 0xE0) return 1;                    /* bosses, minibosses, cls 0x0C triggers */
    if (type == 0x8F || (type >= 0xAD && type <= 0xAF)) return 1; /* cls 0x0C room/event triggers */
    if (type >= 0xFC) return 1;                                   /* 0xFC/0xFD (cls 0x0C), 0xFE/0xFF (cls 0x6F) */
    return 0;
}

static inline int is_item_entity(uint8_t type) {
    return (type >= 0x35 && type < 0x38) ||
           (type == 0x49) ||
           (type >= 0x91 && type <= 0x92) ||
           (type >= 0xF0 && type <= 0xFB); /* Warp Stars 0xF0..0xFA + Cannon 0xFB; excludes 0xFC..0xFF triggers */
}

/* Warp Star spawn types mapping to global class 0x06 in PRG bank 0x13 ($A9D2). */
static inline int is_warpstar_entity(uint8_t type) {
    return (type >= 0xF0 && type <= 0xFA);
}

/* Entities that must never be speculatively locked by viewport re-seed:
 * - Bosses, minibosses, arena triggers (0xB0..0xDF)
 * - Items / Warp Stars / special objects (is_item_entity)
 * - Permanent pickups/switches tracked by func_EA9B (0x17..0x19) */
static inline int is_protected_from_reseed(uint8_t type) {
    return is_boss_or_special_trigger(type) ||
           is_item_entity(type) ||
           (type >= 0x17 && type < 0x1A);
}

static int is_entity_active_in_slots(uint8_t e, int max_slot) {
    for (int x = 0x09; x < max_slot; x++) {
        if ((g_sram[(0x6128 + x) - 0x6000] & 0x80) == 0 && g_ram[0x0576 + x] == e) {
            return 1;
        }
    }
    return 0;
}

static uint8_t s_spawned_in_wide_view[256];
static int16_t s_spawn_wx[256];
static int16_t s_spawn_wy[256];
static uint8_t s_pending_native_valid[256];
static int16_t s_pending_native_wx[256];
static int16_t s_pending_native_wy[256];
static uint32_t s_tracked_room_key = 0xFFFFFFFFu;
static int s_in_wide_spawner = 0;
static uint64_t s_current_frame = 0;
typedef enum {
    RESEED_NONE = 0,
    RESEED_ACTIVE_ONLY = 1,
    RESEED_FULL_VIEWPORT = 2
} WideActorsReseedMode;

static uint64_t s_last_update_frame = 0;
static WideActorsReseedMode s_reseed_mode = RESEED_NONE;
static int s_reseed_cam_x = 0;
static int s_reseed_cam_y = 0;

static uint64_t s_wa_margin_sprites_left = 0;
static uint64_t s_wa_margin_sprites_right = 0;
static uint64_t s_wa_margin_frames = 0;
static uint64_t s_wa_wide_spawns = 0;
static uint64_t s_wa_native_blocked_lock = 0;
static uint64_t s_wa_native_43_allowed = 0;
static uint64_t s_wa_room_resets = 0;
static uint64_t s_wa_savestate_reseeds = 0;

static void reset_wide_spawn_locks(void) {
    memset(s_spawned_in_wide_view, 0, sizeof(s_spawned_in_wide_view));
    memset(s_pending_native_valid, 0, sizeof(s_pending_native_valid));
}

/* Reconciles the user's configured WideActors preference with attract-mode
 * demo state ($07F4 != 0). During the demo, enemy wide-spawning is paused
 * (g_wide_actors_enabled = 0) to preserve input-replay timing and avoid MMC3
 * CHR bank $0043 conflicts, while 16-bit metasprites and tight Kirby-projectile
 * culling remain active (g_wide_actors_render_enabled = 1). */
static void sync_effective_enabled(void) {
    int in_demo = kirby_is_attract_demo();
    g_wide_actors_render_enabled = s_wide_actors_configured ? 1 : 0;
    g_wide_actors_enabled = (s_wide_actors_configured && !in_demo) ? 1 : 0;

    if (s_wide_actors_configured && in_demo) {
        if (!s_suspended_for_demo) {
            s_suspended_for_demo = 1;
            reset_wide_spawn_locks();
            s_reseed_mode = RESEED_NONE;
            s_reseed_cam_x = 0;
            s_reseed_cam_y = 0;
            s_tracked_room_key = 0xFFFFFFFFu;
            printf("[WideActors] Demo safe mode: enemy wide-spawning paused (16-bit sprites & projectiles active)\n");
        }
    } else if (s_suspended_for_demo) {
        s_suspended_for_demo = 0;
        if (s_wide_actors_configured) {
            printf("[WideActors] Resumed full mode (exited attract-mode demo)\n");
        }
    }
}

void kirby_wide_actors_init(void) {
    reset_wide_spawn_locks();
    s_suspended_for_demo = 0;
    s_tracked_room_key = 0xFFFFFFFFu;
    s_in_wide_spawner = 0;
    s_current_frame = 0;
    s_last_update_frame = 0;
    s_reseed_mode = RESEED_NONE;
    s_reseed_cam_x = 0;
    s_reseed_cam_y = 0;
    s_wa_margin_sprites_left = 0;
    s_wa_margin_sprites_right = 0;
    s_wa_margin_frames = 0;
    s_wa_wide_spawns = 0;
    s_wa_native_blocked_lock = 0;
    s_wa_native_43_allowed = 0;
    s_wa_room_resets = 0;
    s_wa_savestate_reseeds = 0;
    sync_effective_enabled();
}

/* Verifica se a entidade `e` já está viva em slots válidos (0x09..0x11) pelo índice em $0576 + x
 * ou se seu ponto de spawn já entrou e permanece dentro do viewport widescreen. */
static int is_entity_locked_or_active(uint8_t e) {
    if (is_entity_active_in_slots(e, 0x12)) {
        return 1;
    }
    if (s_spawned_in_wide_view[e]) {
        return 1;
    }
    return 0;
}

static void mark_entity_spawned_in_wide_view(uint8_t e, int wx, int wy) {
    s_spawned_in_wide_view[e] = 1;
    s_spawn_wx[e] = (int16_t)wx;
    s_spawn_wy[e] = (int16_t)wy;
    s_pending_native_valid[e] = 0;
}

static int is_room_loaded_for_locks(void) {
    if (mapper_get_mirroring() != 3) return 0;
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    if (g_ram[0x055F] == 0xFF) return 0; /* No room loaded (title/menus/door transitions) */
    /* If visibly rendering a non-stage screen (title/file-select/intro after attract demo
     * with stale $055F) and NOT paused ($051E != 0x07), we are outside any gameplay room. */
    if (g_ram[0x051E] != 0x07 && (g_ppumask & 0x08) != 0 &&
        (g_ram[0x0180] == 0 || g_ram[0x0180] == 6)) {
        return 0;
    }
    return 1;
}

static void reseed_locks_from_current_viewport(void) {
    WideActorsReseedMode mode = s_reseed_mode;
    s_reseed_mode = RESEED_NONE;
    if (mode == RESEED_NONE) return;

    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;

    int num_screens = SRAM_BYTE(0x67EE);
    if (num_screens <= 0 || num_screens > 32) return;
    uint8_t total_v_screens = SRAM_BYTE(0x67EF);
    if (total_v_screens == 0) total_v_screens = 1;
    int max_screen_idx = g_ram[0x057E];

    if (mode == RESEED_FULL_VIEWPORT) {
        s_wa_savestate_reseeds++;
    }

    int base_x = (s_reseed_cam_x >= 0) ? (s_reseed_cam_x & ~15) : 0;
    int vp_min_x = base_x - pad_px + 16;  /* 16k + 16 - 16P: includes 16k+24-16P, excludes 16k+8-16P */
    int vp_max_x = base_x + 256 + pad_px; /* 16k + 256 + 16P: includes 16k+248+16P, excludes 16k+264+16P */
    int vp_min_y = s_reseed_cam_y + 16;
    int vp_max_y = s_reseed_cam_y + 184 - 16;

    uint16_t ed_ptr = (uint16_t)g_ram[0xED] | ((uint16_t)g_ram[0xEE] << 8);
    uint16_t ef_ptr = (uint16_t)g_ram[0xEF] | ((uint16_t)g_ram[0xF0] << 8);
    uint16_t f1_ptr = (uint16_t)g_ram[0xF1] | ((uint16_t)g_ram[0xF2] << 8);

    for (int cur_y_screen = 0; cur_y_screen < (int)total_v_screens; cur_y_screen++) {
        uint8_t row_off = g_sram[(0x676D + cur_y_screen - 0x6000) & 0x1FFF];
        for (int target_screen = 0; target_screen < num_screens; target_screen++) {
            int screen_idx = target_screen + (int)row_off;
            if (screen_idx < 0 || screen_idx >= max_screen_idx) continue;

            uint8_t end_idx = mapper_peek_prg((ed_ptr + screen_idx) & 0xFFFF);
            uint8_t start_idx = (screen_idx > 0) ? mapper_peek_prg((ed_ptr + screen_idx - 1) & 0xFFFF) : 0;
            if (start_idx >= end_idx) continue;

            for (int y = start_idx; y < end_idx; y++) {
                uint8_t coord_byte = mapper_peek_prg((ef_ptr + y) & 0xFFFF);
                uint8_t enemy_type = mapper_peek_prg((f1_ptr + y) & 0xFFFF);
                int wx = (target_screen * 256) + ((int)(coord_byte >> 4) * 16) + 8;
                int wy = (cur_y_screen * 256) + ((int)(coord_byte & 0x0F) * 16) + 8;

                if (is_entity_active_in_slots((uint8_t)y, 0x12)) {
                    mark_entity_spawned_in_wide_view((uint8_t)y, wx, wy);
                } else if (mode == RESEED_FULL_VIEWPORT &&
                           !is_protected_from_reseed(enemy_type) &&
                           wx >= vp_min_x && wx <= vp_max_x &&
                           wy >= vp_min_y && wy <= vp_max_y) {
                    mark_entity_spawned_in_wide_view((uint8_t)y, wx, wy);
                }
            }
        }
    }
}

void kirby_wide_actors_on_room_load(void) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled) return;
    reset_wide_spawn_locks();
    s_reseed_mode = RESEED_NONE;
    s_reseed_cam_x = 0;
    s_reseed_cam_y = 0;
    s_tracked_room_key = ((uint32_t)g_ram[0x055A] << 16) | kirby_current_room_id();
    s_wa_room_resets++;
}

void kirby_wide_actors_on_native_spawn_committed(uint8_t entity_id) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled || s_in_wide_spawner) return;
    if (s_pending_native_valid[entity_id]) {
        int wx = s_pending_native_wx[entity_id];
        int pad_px = kirby_wide_actors_get_pad_px();
        if (pad_px > 0 && kirby_is_in_active_room()) {
            int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
            if (wx >= cam_x - pad_px + 16 && wx <= cam_x + 256 + pad_px - 16) {
                s_wa_native_43_allowed++;
            }
        }
        mark_entity_spawned_in_wide_view(entity_id,
                                         wx,
                                         s_pending_native_wy[entity_id]);
    }
}

void kirby_wide_actors_on_warpstar_despawn(uint8_t slot) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled) return;
    if (slot >= 0x09 && slot < 0x12) {
        uint8_t e = g_ram[0x0576 + slot];
        s_spawned_in_wide_view[e] = 0;
        s_pending_native_valid[e] = 0;
    }
}

int kirby_wide_actors_allow_native_spawn(void) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled || s_in_wide_spawner) {
        return 1; /* Chamada vinda do próprio spawn_column_internal ou modo 4:3 */
    }
    if (s_reseed_mode != RESEED_NONE) {
        reseed_locks_from_current_viewport();
    }
    uint8_t e = g_cpu.Y;
    if (is_entity_locked_or_active(e)) {
        s_wa_native_blocked_lock++;
        return 0; /* Já nasceu na margem widescreen (e seu tile não saiu da tela) ou ainda está vivo! */
    }

    uint16_t ef_ptr = (uint16_t)g_ram[0xEF] | ((uint16_t)g_ram[0xF0] << 8);
    uint8_t coord_byte = mapper_peek_prg((ef_ptr + e) & 0xFFFF);
    int wx = ((int)g_ram[0x4B] * 256) + ((int)(coord_byte >> 4) * 16) + 8;
    int wy = ((int)g_ram[0x4C] * 256) + ((int)(coord_byte & 0x0F) * 16) + 8;

    /* Agenda promoção para trava somente se func_E9BB efetivamente alocar o slot */
    s_pending_native_valid[e] = 1;
    s_pending_native_wx[e] = (int16_t)wx;
    s_pending_native_wy[e] = (int16_t)wy;
    return 1;
}

static void spawn_column_internal(int wide_x, int filter_single_row, uint8_t single_y_screen, uint8_t single_y_row) {
    if (!g_wide_actors_enabled) return;
    /* Heavy Mole tunnel (room 0x000C) wraps $DE/$EC back by 2 screens; suppress
     * wide-edge spawning so pre-wrap coordinates are never locked. */
    if (kirby_current_room_id() == 0x000C) return;
    int num_screens = SRAM_BYTE(0x67EE);
    if (num_screens <= 0 || num_screens > 32) return;
    int max_world_x = num_screens * 256;
    if (wide_x < 0 || wide_x >= max_world_x) return;

    uint8_t target_screen = (uint8_t)(wide_x / 256);
    uint8_t target_col = (uint8_t)((wide_x % 256) >> 4);

    uint8_t total_v_screens = g_sram[0x67EF - 0x6000];
    if (total_v_screens == 0) total_v_screens = 1;

    uint8_t start_y_screen = filter_single_row ? single_y_screen : g_ram[0xE1];
    uint8_t start_y_sub = filter_single_row ? (uint8_t)(single_y_row << 4) : g_ram[0xE0];
    int num_rows = filter_single_row ? 1 : (((start_y_sub & 0x0F) > 8) ? 13 : 12);
    uint8_t start_row = (start_y_sub >> 4);

    for (int r = 0; r < num_rows; r++) {
        int r_row = start_row + r;
        uint8_t cur_y_screen = start_y_screen + (r_row >> 4);
        uint8_t cur_y_row = (uint8_t)(r_row & 0x0F);

        if (cur_y_screen >= total_v_screens) continue;

        uint8_t row_off = g_sram[(0x676D + cur_y_screen - 0x6000) & 0x1FFF];
        int screen_idx = (int)target_screen + (int)row_off;
        if (screen_idx >= g_ram[0x057E]) continue;

        uint16_t ed_ptr = (uint16_t)g_ram[0xED] | ((uint16_t)g_ram[0xEE] << 8);
        uint16_t ef_ptr = (uint16_t)g_ram[0xEF] | ((uint16_t)g_ram[0xF0] << 8);
        uint16_t f1_ptr = (uint16_t)g_ram[0xF1] | ((uint16_t)g_ram[0xF2] << 8);

        uint8_t end_idx = mapper_peek_prg((ed_ptr + screen_idx) & 0xFFFF);
        uint8_t start_idx = (screen_idx > 0) ? mapper_peek_prg((ed_ptr + screen_idx - 1) & 0xFFFF) : 0;
        if (start_idx >= end_idx) continue;

        for (int yi = start_idx; yi < end_idx; yi++) {
            uint8_t y = (uint8_t)yi;
            uint8_t coord_byte = mapper_peek_prg((ef_ptr + y) & 0xFFFF);
            uint8_t col = (coord_byte >> 4);
            uint8_t row = (coord_byte & 0x0F);
            if (col != target_col || row != cur_y_row) continue;

            uint8_t enemy_type = mapper_peek_prg((f1_ptr + y) & 0xFFFF);
            if (is_boss_or_special_trigger(enemy_type)) {
                continue;
            }

            int expected_wx = (target_screen * 256) + (target_col * 16) + 8;
            int expected_wy = (cur_y_screen * 256) + (cur_y_row * 16) + 8;
            if (is_entity_locked_or_active(y)) {
                /* Preserve NES single-pass stale-slot suppression for Warp Stars (e.g. 1-2 HAL Room):
                 * if an active slot already carries this Warp Star's spawn ID when the wide edge scans it,
                 * promote the wide-view lock so the native 4:3 seam 96 px later does not double-spawn it. */
                if (is_warpstar_entity(enemy_type) &&
                    !s_spawned_in_wide_view[y] &&
                    is_entity_active_in_slots(y, 0x12)) {
                    mark_entity_spawned_in_wide_view(y, expected_wx, expected_wy);
                }
                continue;
            }

            /* Reserve KEEP_FREE = 3 slots (0x0F..0x11) for normal enemies and
             * 2 slots (0x10..0x11) for items/Warp Stars to prevent projectile
             * overflow into player-attack slots 6..8 (func_A02E_b28). */
            int is_item = is_item_entity(enemy_type);
            int max_slot = is_item ? 0x10 : 0x0F;
            if (count_free_slots(max_slot) < 1) {
                continue;
            }

            /* Call func_E9BB with CPU context, ZP ($00..$17, $38, $49, $4B..$4C), and g_rts_target safely preserved */
            CPU6502State saved_cpu = g_cpu;
            uint8_t saved_zp[24];
            for (int i = 0; i < 24; i++) {
                saved_zp[i] = g_ram[i];
            }
            uint8_t saved_38 = g_ram[0x38];
            uint8_t saved_49 = g_ram[0x49];
            uint8_t saved_4b = g_ram[0x4B];
            uint8_t saved_4c = g_ram[0x4C];
            uint16_t saved_rts = g_rts_target;
            uint16_t saved_base = g_code_window_base;

            nes_write(0x4B, target_screen);
            nes_write(0x4C, cur_y_screen);
            nes_write(0x01, coord_byte);
            nes_write(0x10, screen_idx);

            g_cpu.Y = y;
            g_code_window_base = 0xE000;

            /* Push dummy return address so func_E9BB RTS does not corrupt stack */
            g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
            g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;

            s_in_wide_spawner = 1;
            func_E9BB();
            s_in_wide_spawner = 0;

            if (is_entity_active_in_slots(y, max_slot)) {
                s_wa_wide_spawns++;
                mark_entity_spawned_in_wide_view(y, expected_wx, expected_wy);
                printf("[WideSpawn SUCCESS] [frame %llu] spawned type=0x%02X at screen=%d, col=%d, row=%d, wide_x=%d\n",
                       (unsigned long long)s_current_frame,
                       enemy_type, target_screen, target_col, cur_y_row, wide_x);
            }

            if (g_ram[0x49] != saved_49) {
                g_cpu.A = saved_49;
                g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
                g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;
                func_D796();
            }
            if (g_ram[0x38] != saved_38) {
                nes_write(0x38, saved_38);
                nes_write(0x8000, saved_38);
            }

            g_code_window_base = saved_base;
            g_rts_target = saved_rts;

            for (int i = 0; i < 24; i++) {
                nes_write(i, saved_zp[i]);
            }
            nes_write(0x4B, saved_4b);
            nes_write(0x4C, saved_4c);
            g_cpu = saved_cpu;
        }
    }
}

void kirby_wide_actors_hook_room_init(void) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;
    if (s_reseed_mode != RESEED_NONE) {
        reseed_locks_from_current_viewport();
    }

    /* Called at label_E93F AFTER func_E8DC's 16-column 4:3 loop finishes.
     * $01 wrapped back to initial (orig_x_lo & 0xF0) | cur_y_row,
     * $4B incremented by exactly 1, $11 holds exact orig_x_lo, $4C holds cur_y_screen. */
    uint8_t cur_y_screen = g_ram[0x4C];
    uint8_t cur_y_row = g_ram[0x01] & 0x0F;
    uint8_t orig_x_screen = (uint8_t)(g_ram[0x4B] - 1);
    int screen_base_x = (int)orig_x_screen * 256 + (int)(g_ram[0x01] & 0xF0);
    int exact_cam_x = (int)orig_x_screen * 256 + (int)g_ram[0x11];

    /* Scan right margin (includes partial rightmost column when exact_cam_x % 16 > 0) */
    for (int x = screen_base_x + 256; x < exact_cam_x + 256 + pad_px; x += 16) {
        spawn_column_internal(x, 1, cur_y_screen, cur_y_row);
    }
    /* Scan left margin */
    for (int x = screen_base_x - 16; x > exact_cam_x - pad_px - 16; x -= 16) {
        spawn_column_internal(x, 1, cur_y_screen, cur_y_row);
    }
}

void kirby_wide_actors_stream_wide_edge(int scrolling_right) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;
    if (s_reseed_mode != RESEED_NONE) {
        reseed_locks_from_current_viewport();
    }

    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
    int wide_x = scrolling_right ? (cam_x + 248 + pad_px) : (cam_x + 8 - pad_px);
    spawn_column_internal(wide_x, 0, 0, 0);
}

void kirby_wide_actors_update(uint64_t frame_count) {
    int savestate_jump = (s_last_update_frame != 0 &&
                          (frame_count < s_last_update_frame ||
                           (frame_count - s_last_update_frame) > 30));
    s_last_update_frame = frame_count;
    s_current_frame = frame_count;
    sync_effective_enabled();
    if (!g_wide_actors_enabled) {
        reset_wide_spawn_locks();
        s_reseed_mode = RESEED_NONE;
        s_reseed_cam_x = 0;
        s_reseed_cam_y = 0;
        s_tracked_room_key = 0xFFFFFFFFu;
        return;
    }

    if (!is_room_loaded_for_locks()) {
        /* Tela em transição de porta, morte ou fora de fase: limpa travas de spawn */
        reset_wide_spawn_locks();
        s_reseed_mode = RESEED_NONE;
        s_reseed_cam_x = 0;
        s_reseed_cam_y = 0;
        s_tracked_room_key = 0xFFFFFFFFu;
        return;
    }
    uint32_t room_key = ((uint32_t)g_ram[0x055A] << 16) | kirby_current_room_id();
    if (savestate_jump || room_key != s_tracked_room_key) {
        int had_tracked_room = (s_tracked_room_key != 0xFFFFFFFFu);
        reset_wide_spawn_locks();
        s_tracked_room_key = room_key;
        s_reseed_cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
        s_reseed_cam_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8));
        s_reseed_mode = (had_tracked_room || savestate_jump) ? RESEED_FULL_VIEWPORT : RESEED_ACTIVE_ONLY;
    }
    /* While paused ($051E == 0x07) or blanked (!(g_ppumask & 0x08)), preserve locks
     * without running viewport unlock checks or OAM telemetry. */
    if (!kirby_is_in_active_room()) {
        return;
    }

    /* Promove spawns nativos pendentes somente se efetivamente ativos em slot 0x09..0x11 */
    for (int e = 0; e < 256; e++) {
        if (s_pending_native_valid[e]) {
            if (is_entity_active_in_slots((uint8_t)e, 0x12)) {
                mark_entity_spawned_in_wide_view((uint8_t)e, s_pending_native_wx[e], s_pending_native_wy[e]);
            } else {
                s_pending_native_valid[e] = 0;
            }
        }
    }

    int pad_px = kirby_wide_actors_get_pad_px();
    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
    int cam_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8));

    int min_wx = cam_x - pad_px - 16;
    int max_wx = cam_x + 256 + pad_px + 16;
    int min_wy = cam_y - 32;
    int max_wy = cam_y + 208;

    /* Destrava apenas entidades cujo ponto de spawn já saiu do viewport widescreen */
    for (int e = 0; e < 256; e++) {
        if (s_spawned_in_wide_view[e]) {
            int wx = s_spawn_wx[e];
            int wy = s_spawn_wy[e];
            if (wx < min_wx || wx > max_wx || wy < min_wy || wy > max_wy) {
                s_spawned_in_wide_view[e] = 0;
            }
        }
    }

    if (g_render_width <= 256) return;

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
    if (!s_wide_actors_configured) return;
    printf("WideActors Margin Telemetry: %llu margin frames | Sprites: Left=%llu, Right=%llu (Total=%llu)\n",
           (unsigned long long)s_wa_margin_frames,
           (unsigned long long)s_wa_margin_sprites_left,
           (unsigned long long)s_wa_margin_sprites_right,
           (unsigned long long)(s_wa_margin_sprites_left + s_wa_margin_sprites_right));
    printf("WideActors Spawn Telemetry: wide_spawns=%llu | native_blocked_lock=%llu | native_43_allowed=%llu | room_resets=%llu | savestate_reseeds=%llu\n",
           (unsigned long long)s_wa_wide_spawns,
           (unsigned long long)s_wa_native_blocked_lock,
           (unsigned long long)s_wa_native_43_allowed,
           (unsigned long long)s_wa_room_resets,
           (unsigned long long)s_wa_savestate_reseeds);
}

typedef struct {
    int16_t  shadow_0300_x16[64];
    uint8_t  spawned_in_wide_view[256];
    int16_t  spawn_wx[256];
    int16_t  spawn_wy[256];
    uint8_t  pending_native_valid[256];
    int16_t  pending_native_wx[256];
    int16_t  pending_native_wy[256];
    uint32_t tracked_room_key;
    int32_t  reseed_mode;
    int32_t  reseed_cam_x;
    int32_t  reseed_cam_y;
} WideActorsStateBlob;

size_t kirby_wide_actors_get_state_blob(uint8_t *buf, size_t cap) {
    if (!s_wide_actors_configured) return 0;
    if (!buf || cap < sizeof(WideActorsStateBlob)) return 0;
    WideActorsStateBlob blob;
    memset(&blob, 0, sizeof(blob));
    memcpy(blob.shadow_0300_x16, g_ws_shadow_0300_x16, sizeof(blob.shadow_0300_x16));
    memcpy(blob.spawned_in_wide_view, s_spawned_in_wide_view, sizeof(blob.spawned_in_wide_view));
    memcpy(blob.spawn_wx, s_spawn_wx, sizeof(blob.spawn_wx));
    memcpy(blob.spawn_wy, s_spawn_wy, sizeof(blob.spawn_wy));
    memcpy(blob.pending_native_valid, s_pending_native_valid, sizeof(blob.pending_native_valid));
    memcpy(blob.pending_native_wx, s_pending_native_wx, sizeof(blob.pending_native_wx));
    memcpy(blob.pending_native_wy, s_pending_native_wy, sizeof(blob.pending_native_wy));
    blob.tracked_room_key = s_tracked_room_key;
    blob.reseed_mode      = (int32_t)s_reseed_mode;
    blob.reseed_cam_x     = (int32_t)s_reseed_cam_x;
    blob.reseed_cam_y     = (int32_t)s_reseed_cam_y;
    memcpy(buf, &blob, sizeof(blob));
    return sizeof(blob);
}

int kirby_wide_actors_handle_culling(void) {
    sync_effective_enabled();
    if (!g_wide_actors_enabled) return 0;
    return 0;
}
