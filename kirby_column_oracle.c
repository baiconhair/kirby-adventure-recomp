#include "kirby_column_oracle.h"
#include "nes_runtime.h"
#include "mapper.h"
#include <stdio.h>
#include <stdint.h>

int kirby_decode_world_column(int world_tile_col, uint8_t out_tiles[24], uint8_t out_palettes[24]) {
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;

    int total_tile_cols = (int)num_screens * 32;
    if (world_tile_col < 0 || world_tile_col >= total_tile_cols) {
        return 0; /* Out of level bounds */
    }

    int wm_col = world_tile_col >> 1;
    int sub_col = world_tile_col & 1;
    int screen_col = wm_col >> 4;
    if (screen_col >= num_screens) return 0;

    uint8_t screen_id = g_sram[0x67F6 - 0x6000 + screen_col];
    if (screen_id >= 22) return 0;
    int sc = wm_col & 15;

    for (int r = 0; r < 24; r++) {
        int mr = r >> 1;
        int sub_row = r & 1;

        int sram_offset = 0x68C8 - 0x6000 + screen_id * 192 + mr * 16 + sc;
        if (sram_offset < 0 || sram_offset >= (0x7A00 - 0x6000)) return 0;

        uint8_t meta_id = g_sram[sram_offset];
        uint8_t tile;
        if (sub_row == 0) {
            tile = (sub_col == 0) ?
                g_sram[0x7A00 - 0x6000 + meta_id] :
                g_sram[0x7B00 - 0x6000 + meta_id];
        } else {
            tile = (sub_col == 0) ?
                g_sram[0x7C00 - 0x6000 + meta_id] :
                g_sram[0x7D00 - 0x6000 + meta_id];
        }
        if (out_tiles) out_tiles[r] = tile;
        if (out_palettes) out_palettes[r] = g_sram[0x7E00 - 0x6000 + meta_id] & 0x03;
    }
    return 1;
}

static uint64_t s_tested_frames = 0;
static uint64_t s_tested_tiles = 0;
static uint64_t s_matched_tiles = 0;
static uint64_t s_mismatched_tiles = 0;
static uint64_t s_tested_attrs = 0;
static uint64_t s_matched_attrs = 0;
static uint64_t s_mismatched_attrs = 0;

void kirby_column_oracle_check_frame(uint64_t frame_count) {
    if (mapper_get_mirroring() != 3) return;
    if (!(g_ppumask & 0x08)) return; /* Background rendering must be enabled */
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return;
    if (g_ram[0x055E] == 0) return; /* Not in level */

    uint16_t world_x_raw = g_ram[0xDD] | (g_ram[0xDE] << 8);
    int world_x = (int)(int16_t)world_x_raw;
    if (world_x < 0) return;
    int fine_x = world_x & 7;
    int base_wt_col = world_x >> 3;

    uint8_t col_tiles[24];
    uint8_t col_palettes[24];

    /* Within the nametable, columns base_wt_col .. base_wt_col + 31 are displayed.
     * When fine_x > 0, the rightmost incoming column (base_wt_col + 32) has already
     * been streamed into the nametable slot (base_wt_col & 31). */
    int world_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8));
    int base_tr = world_y >> 3;

    for (int col = 0; col < 32; col++) {
        int wt_col = base_wt_col + col;
        if (fine_x > 0 && col == 0) {
            wt_col = base_wt_col + 32;
        }

        if (!kirby_decode_world_column(wt_col, col_tiles, col_palettes)) continue;

        uint8_t col_tiles_base[24];
        uint8_t col_palettes_base[24];
        int has_base = 0;
        if (fine_x > 0 && col == 0) {
            has_base = kirby_decode_world_column(base_wt_col, col_tiles_base, col_palettes_base);
        }

        extern int g_render_irq_scanline;
        extern int g_render_irq_fired;
        int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0) ? (g_render_irq_scanline + 1) : 184;
        int max_r = hud_split_y >> 3;

        int nt_col = wt_col & 31;
        for (int r = 0; r < 24; r++) {
            int tr = base_tr + r;
            if (tr < 0 || tr >= 24) continue;

            int nt_row = tr % 30;
            if (nt_row >= max_r) continue;

            uint8_t expected_tile = col_tiles[tr];
            uint8_t actual_tile = g_ppu_nt[nt_row * 32 + nt_col];

            int matched = (expected_tile == actual_tile);
            int matched_base = 0;
            if (!matched && has_base && col_tiles_base[tr] == actual_tile) {
                matched = 1;
                matched_base = 1;
            }
            if (!matched && actual_tile == 0xFA) {
                matched = 1;
            }

            s_tested_tiles++;
            if (matched) {
                s_matched_tiles++;
            } else {
                s_mismatched_tiles++;
                if (s_mismatched_tiles <= 10) {
                    printf("[Oracle Mismatch] F=%llu col=%d (wt=%d, nt=%d) tr=%d nt_row=%d: exp=%02X act=%02X\n",
                           (unsigned long long)frame_count, col, wt_col, nt_col, tr, nt_row, expected_tile, actual_tile);
                }
            }

            /* Validate PPU nametable attribute table palette bits */
            int attr_by = nt_row >> 2;
            int attr_bx = nt_col >> 2;
            uint8_t attr_byte = g_ppu_nt[0x3C0 + attr_by * 8 + attr_bx];
            int sub_x = (nt_col >> 1) & 1;
            int sub_y = (nt_row >> 1) & 1;
            uint8_t actual_pal = (attr_byte >> ((sub_y * 2 + sub_x) * 2)) & 0x03;
            uint8_t expected_pal = matched_base ? col_palettes_base[tr] : col_palettes[tr];

            s_tested_attrs++;
            if (actual_pal == expected_pal || (has_base && !matched_base && actual_pal == col_palettes_base[tr])) {
                s_matched_attrs++;
            } else {
                s_mismatched_attrs++;
                if (s_mismatched_attrs <= 10) {
                    printf("[Oracle Palette Mismatch] F=%llu col=%d nt_col=%d tr=%d nt_row=%d: exp=%02X act=%02X\n",
                           (unsigned long long)frame_count, col, nt_col, tr, nt_row, expected_pal, actual_pal);
                }
            }
        }
    }
    s_tested_frames++;
}

void kirby_column_oracle_summary(void) {
    if (s_tested_frames == 0) return;
    printf("\n=== KIRBY COLUMN ORACLE SUMMARY ===\n");
    printf("Tested Frames:       %llu\n", (unsigned long long)s_tested_frames);
    printf("Tested Tiles:        %llu\n", (unsigned long long)s_tested_tiles);
    printf("Matched Tiles:       %llu\n", (unsigned long long)s_matched_tiles);
    printf("Mismatched Tiles:    %llu\n", (unsigned long long)s_mismatched_tiles);
    double pct = (s_tested_tiles > 0) ? (100.0 * s_matched_tiles / s_tested_tiles) : 0.0;
    printf("Equivalence Match:   %.4f%%\n", pct);
    if (s_tested_attrs > 0) {
        double attr_pct = 100.0 * s_matched_attrs / s_tested_attrs;
        printf("Palette Match:       %.4f%% (%llu/%llu)\n", attr_pct,
               (unsigned long long)s_matched_attrs, (unsigned long long)s_tested_attrs);
    }
    printf("===================================\n\n");
}

