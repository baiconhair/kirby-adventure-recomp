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

static int count_free_slots(int max_slot) {
    int count = 0;
    for (int x = 0x09; x <= max_slot; x++) {
        if ((g_sram[(0x6128 + x) - 0x6000] & 0x80) != 0) {
            count++;
        }
    }
    return count;
}

static inline int is_boss_or_special_trigger(uint8_t type) {
    if (type >= 0xB0 && type < 0xE0) return 1; /* bosses, minibosses, special triggers */
    return 0;
}

static int is_actor_already_active(int wx, int wy) {
    for (int x = 0x09; x <= 0x18; x++) {
        if (g_sram[(0x614C + x) - 0x6000] == 0) continue;
        if ((g_sram[(0x6128 + x) - 0x6000] & 0x80) != 0) continue;
        int ax = (int)(int16_t)(g_sram[(0x6074 + x) - 0x6000] | (g_sram[(0x6086 + x) - 0x6000] << 8));
        int ay = (int)(int16_t)(g_sram[(0x6098 + x) - 0x6000] | (g_sram[(0x60AA + x) - 0x6000] << 8));
        if (abs(ax - wx) < 16 && abs(ay - wy) < 16) {
            return 1;
        }
    }
    return 0;
}

static uint8_t s_spawned_in_wide_view[256];
static int16_t s_spawn_wx[256];
static int16_t s_spawn_wy[256];
static uint8_t s_tracked_room_id = 0xFF;
static int s_in_wide_spawner = 0;
static uint64_t s_current_frame = 0;

static void reset_wide_spawn_locks(void) {
    memset(s_spawned_in_wide_view, 0, sizeof(s_spawned_in_wide_view));
}

/* Verifica se a entidade `e` já está viva em QUALQUER slot (incluindo 0x12)
 * ou se seu ponto de spawn já entrou e permanece dentro do viewport widescreen. */
static int is_entity_locked_or_active(uint8_t e, int wx, int wy) {
    /* 1. Verifica todos os slots 0x09..0x12 pelo índice da entidade em $0576 + x */
    for (int x = 0x09; x <= 0x12; x++) {
        if ((g_sram[(0x6128 + x) - 0x6000] & 0x80) == 0 && g_ram[0x0576 + x] == e) {
            return 1;
        }
    }
    /* 2. Verifica proximidade física nos slots ativos (0x09..0x18) */
    if (is_actor_already_active(wx, wy)) {
        return 1;
    }
    /* 3. Verifica se o ponto de spawn já foi ativado e continua dentro do viewport widescreen */
    if (s_spawned_in_wide_view[e]) {
        return 1;
    }
    return 0;
}

static void mark_entity_spawned_in_wide_view(uint8_t e, int wx, int wy) {
    s_spawned_in_wide_view[e] = 1;
    s_spawn_wx[e] = (int16_t)wx;
    s_spawn_wy[e] = (int16_t)wy;
}

int kirby_wide_actors_allow_native_spawn(void) {
    if (!g_wide_actors_enabled || s_in_wide_spawner) {
        return 1; /* Chamada vinda do próprio spawn_column_internal ou modo 4:3 */
    }
    uint8_t e = g_cpu.Y;
    uint16_t ef_ptr = (uint16_t)g_ram[0xEF] | ((uint16_t)g_ram[0xF0] << 8);
    uint8_t coord_byte = mapper_peek_prg((ef_ptr + e) & 0xFFFF);
    int wx = ((int)g_ram[0x4B] * 256) + ((int)(coord_byte >> 4) * 16) + 8;
    int wy = ((int)g_ram[0x4C] * 256) + ((int)(coord_byte & 0x0F) * 16) + 8;

    if (is_entity_locked_or_active(e, wx, wy)) {
        return 0; /* Já nasceu na margem widescreen (e seu tile não saiu da tela) ou ainda está vivo! */
    }

    /* Primeira vez que este ponto entra na tela (ex.: centro do room-init ou minichefe na borda 4:3) */
    mark_entity_spawned_in_wide_view(e, wx, wy);
    return 1;
}

static void spawn_column_internal(int wide_x, int filter_single_row, uint8_t single_y_screen, uint8_t single_y_row) {
    if (!g_wide_actors_enabled) return;
    int num_screens = SRAM_BYTE(0x67EE);
    if (num_screens <= 0 || num_screens > 32) return;
    int max_world_x = num_screens * 256;
    if (wide_x < 0 || wide_x >= max_world_x) return;

    uint8_t target_screen = (uint8_t)(wide_x / 256);
    uint8_t target_col = (uint8_t)((wide_x % 256) >> 4);

    uint8_t total_v_screens = g_sram[0x67EF - 0x6000];
    if (total_v_screens == 0) total_v_screens = 1;

    int num_rows = filter_single_row ? 1 : 12;
    uint8_t start_y_screen = filter_single_row ? single_y_screen : g_ram[0xE1];
    uint8_t start_y_sub = filter_single_row ? (uint8_t)(single_y_row << 4) : g_ram[0xE0];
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

        for (uint8_t y = start_idx; y < end_idx; y++) {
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
            if (is_entity_locked_or_active(y, expected_wx, expected_wy)) {
                continue;
            }

            int is_item = (enemy_type >= 0x35 && enemy_type <= 0x38) ||
                          (enemy_type == 0x49) ||
                          (enemy_type >= 0x91 && enemy_type <= 0x92) ||
                          (enemy_type >= 0xF0);
            int max_slot = is_item ? 0x12 : 0x10;
            if (count_free_slots(max_slot) < 1) {
                continue;
            }

            /* Call func_E9BB with CPU context, ZP ($00..$0F, $16..$17), and g_rts_target safely preserved */
            CPU6502State saved_cpu = g_cpu;
            uint8_t saved_zp[16];
            for (int i = 0; i < 16; i++) {
                saved_zp[i] = g_ram[i];
            }
            uint8_t saved_16 = g_ram[0x16];
            uint8_t saved_17 = g_ram[0x17];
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
            mark_entity_spawned_in_wide_view(y, expected_wx, expected_wy);

            printf("[WideSpawn SUCCESS] [frame %llu] spawned type=0x%02X at screen=%d, col=%d, row=%d, wide_x=%d\n",
                   (unsigned long long)s_current_frame,
                   enemy_type, target_screen, target_col, cur_y_row, wide_x);

            g_code_window_base = saved_base;
            g_rts_target = saved_rts;

            for (int i = 0; i < 16; i++) {
                nes_write(i, saved_zp[i]);
            }
            nes_write(0x16, saved_16);
            nes_write(0x17, saved_17);
            nes_write(0x4B, saved_4b);
            nes_write(0x4C, saved_4c);
            g_cpu = saved_cpu;
        }
    }
}

void kirby_wide_actors_hook_room_init(void) {
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;

    /* Current row info from func_E8DC at label_E902 */
    uint8_t cur_y_screen = g_ram[0x4C];
    uint8_t cur_y_row = g_ram[0x01] & 0x0F;
    int screen_base_x = (int)g_ram[0x4B] * 256 + (int)(g_ram[0x01] & 0xF0);

    /* Scan right margin */
    for (int x = screen_base_x + 256; x <= screen_base_x + 256 + pad_px - 16; x += 16) {
        spawn_column_internal(x, 1, cur_y_screen, cur_y_row);
    }
    /* Scan left margin */
    for (int x = screen_base_x - 16; x >= screen_base_x - pad_px; x -= 16) {
        spawn_column_internal(x, 1, cur_y_screen, cur_y_row);
    }
}

void kirby_wide_actors_stream_wide_edge(int scrolling_right) {
    if (!g_wide_actors_enabled) return;
    int pad_px = kirby_wide_actors_get_pad_px();
    if (pad_px <= 0) return;

    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
    int wide_x = scrolling_right ? (cam_x + 248 + pad_px) : (cam_x + 8 - pad_px);
    spawn_column_internal(wide_x, 0, 0, 0);
}

static uint64_t s_wa_margin_sprites_left = 0;
static uint64_t s_wa_margin_sprites_right = 0;
static uint64_t s_wa_margin_frames = 0;

void kirby_wide_actors_update(uint64_t frame_count) {
    s_current_frame = frame_count;
    if (!g_wide_actors_enabled) {
        reset_wide_spawn_locks();
        return;
    }

    uint8_t room_id = g_ram[0x055E];
    if (room_id == 0 || !(g_ppumask & 0x08) || mapper_get_mirroring() != 3) {
        /* Tela em transição de porta, morte ou fora de fase: limpa travas de spawn */
        reset_wide_spawn_locks();
        s_tracked_room_id = 0xFF;
        return;
    }
    if (room_id != s_tracked_room_id) {
        reset_wide_spawn_locks();
        s_tracked_room_id = room_id;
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
